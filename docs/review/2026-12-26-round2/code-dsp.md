# Code read from zero - part "dsp" (2026-12-26, round 2)
Read: plug-in files and maxdsp from /home/claude/wt/plugins (branch fix-plugins, its state of this afternoon, uncommitted changes included); the other src files from /home/claude/wt/read.
Line numbers are those of that state. CONFIRMED = the way was followed line by line (or run, where said); PLAUSIBLE = not proved. Nothing was built or heard in the app.

## Findings (first part: the plug-in shells)

### dsp-1 [HIGH] [CONFIRMED by reading] src/ChannelEQ.h:534-545, 841-844 - Max EQ, Linear Phase with a Mid or Side band: the track plays late by one whole filter delay
- Steps: Max EQ, Linear, one static band on Mid or Side (at 48 kHz).
- Why: `LinearStage::process` runs `lr` and then, when `msOn`, `ms` after it. Each FIR delays N/2 + 512 samples (4608 at 48 kHz, 96 ms). `latencyNow()` / `latencyFor()` report one of them only.
  The track is therefore 96 ms behind the song, live and in every render; switching that band off or to Stereo moves it back.
- Fix: one constant latency for Linear Phase is not enough here; report the second FIR: in `latencyNow()` add `latencyFor (sampleRate)` once more when any used + on + static band has stereo Mid / Side, and add
  `s.endsWith ("stereo")` to `LatencyWatch`. (Or fold the M/S pair into one 2 x 2 convolution: LL, LR, RL, RR made from the four curves - no extra delay.)

### dsp-2 [HIGH] [CONFIRMED by reading] src/MaxRack.h:95-100, 240-254, 452 with src/MaxLook.h:393, 434 - a rack chain saved after a slot was moved loses a module when it is loaded
- Steps: rack with modules in A and B; drag A onto B; chain menu, Save preset; load that preset.
- Why: `moveSlotTo` writes the slots' `index` one after another. After the first write no child has the old index; the listener (line 452) calls `rebuild (k)` for all eight, `moduleOf (k)` -> `slotTree (k)` finds none
  and APPENDS an empty SLOT with that index (no undo). It stays in the state for good, behind the real one. `MaxPresets::snapshot` copies every SLOT child; `load` walks them all and `getChildWithProperty ("index")`
  gives the real slot for the empty twin too, so `copyPropertiesFrom` empties it.
- Fix: `slotTree` must not create outside the constructor / restore: give the readers a const lookup that returns an invalid tree; in `slotChanged` for "index" only set `moving` and trigger the async update, and do the
  eight rebuilds there (once, not 8 per index written: a move across the rack builds up to 64 modules now). In the constructor and `restorePluginStateFromValueTree` remove SLOT children whose index is a repeat of an earlier one.

### dsp-3 [MEDIUM] [CONFIRMED by reading] src/ChannelEQ.h:1008-1012 - Max EQ: Undo after an A / B switch puts bands of the other setting back
- Why: `MaxAB::switchTo` writes without undo on purpose, but the `before` function sets `values[b].used = false` through the CachedValue, which has the undo manager. That makes an undo step of its own; Cmd-Z then sets
  `used = true` for every band slot A had while B's values are in. 
- Fix: drop the `before` argument (a missing property is already taken back to its default by `switchTo`), or write `state.setProperty ("b" + String (b) + "used", false, nullptr)`.

### dsp-4 [MEDIUM] [CONFIRMED by reading] src/MaxRemix.h:297-332, src/MaxSampler.h:329-341, 143-166 - in x/8 songs Remix FX's gate and wobble and the Sampler's motion run at the wrong rate and jump at every block
- Why: the engine's beat follows the time signature's denominator (`lengthOfOneBeatDependsOnTimeSignature` is true and is not overridden), the BPM counts quarters. Both take `toBeats()` (eighths in 6/8) as the start of
  the block and move on by `bpm / 60` (quarters) inside it: the phase is thrown back at each block, and "1/16" is a 1/32. Max Verb was put right on 2026-12-24 (MaxVerb.h:553), these two were not.
- Fix: as in MaxVerb: `beat * 4.0 / jmax (1, edit.tempoSequence.getTimeSigAt (t0).denominator.get())` in both applyToBuffer functions and in MaxRemixEditor::timerCallback (line 678).

### dsp-5 [MEDIUM] [CONFIRMED by reading] src/MaxVerb.h:456-461, src/MaxComp.h:230-235, src/MaxRemix.h:254-260 - a typed value means something else in Max Verb, Max Comp and Remix FX
- Steps: automation lane of Max Verb Mix, type "50 %" (Automation.h:551 uses `stringToValue`): it becomes 100 %. High Cut "8 kHz" becomes 1 kHz, Echo Time "1.5 s" 10 ms, Ducking "40 %" off; Comp Amount and Mix "50 %" 100 %;
  Remix Cutoff "1.2 kHz" fully open.
- Why: they still use the bare number (`retainCharacters`); A-Type, G-Bus, Breath, Glow and Tape got `MaxType::percent / hertz / millis` today (plugins-14).
- Fix: percent parameters `MaxType::percent`, Hz `MaxType::hertz`, ms `MaxType::millis`, Ducking `-0.3 * number`, Remix Cutoff `log (hertz (s) / 20) / log (1000)`.

### dsp-6 [MEDIUM] [CONFIRMED by reading] src/MaxVerb.h:696-707, src/MaxComp.h:319-331 - Verb and Comp presets are not the whole sound
- Why: a Verb preset sets 15 values. Freeze, Clean, Echo (level, time, sync), Gate, Output, Duck Release stay from before; with Pre-delay on a note value (`predelaySync` > 0) the preset's own pre-delay is not heard at all.
  Comp presets leave Knee and Make-up. Glow and Tape were changed today so that "a preset is the whole sound" (plugins-21).
- Fix: in MaxVerbPlugin::loadPreset also `predelaySyncV = 0; echoLevel 0; freeze 0; cleanTailV = false; gateOnV = false; output 0; duckRelease 300`; in MaxCompPlugin::loadPreset `softKneeV = true; autoMakeupV = true`. Both: `MaxPresets::mark (*this)`.

### dsp-7 [MEDIUM] [CONFIRMED by reading] src/MaxComp.h:756 with src/MaxFresh.h:192 - Max Comp: your own preset is loaded but its name is never shown
- Why: the preset menu of the shared bar saves and loads the user's presets for Comp too, but the window paints `presetName` instead of `MaxPresets::shown (...)`, and loadPreset does not `mark`: after a factory preset the menu
  still ticks the user's one. The undo arrows are not greyed either (`undoOf` is not given).
- Fix: line 756: `MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Vocal Magic").toString())` and `, &plugin` as the last argument; `MaxPresets::mark (*this)` at the end of loadPreset.

### dsp-8 [MEDIUM] [CONFIRMED by reading] src/MaxRemix.h:615-663 - Remix FX: the window's Undo does nothing after most of its controls
- Why: filter mode, Hold, XY, gate steps, gate rate, Sync, Shift-click pads and Mix change the state without `MaxUndo::begin`. The step gets no name, so `MaxUndo::isMine` (MaxLook.h:228) refuses it: the arrow is dead until
  something named is on top, and in the Undo history the steps have no name. Changes within 350 ms of an earlier step are merged into it. The same for the arrow keys in Max EQ (ChannelEQ.h:1749-1760).
- Fix: `MaxUndo::begin (plugin, "Max Remix FX: <control>")` before each of them (XY and Mix: in mouseDown; EQ keys: `MaxWheel::step (plugin, prm, "Max EQ Nudge")`, so a run of key presses is one step).

### dsp-9 [MEDIUM] [CONFIRMED by reading] src/ChannelEQ.h:1639-1650, 1709-1714 - Max EQ: a click on a switched-off band switches it on; a double-click cannot switch it on
- Why: mouseDown sets `on` to 1 for any band point it hits, only to pick it. The double-click handler then toggles a band the first click has already switched on: it ends off. `drag.qMode` (Option-drag = Q, promised in the
  header, line 1147) is never reached: line 1639 returns for every Option-click (solo).
- Fix: switch the band on in mouseDrag on the first real movement, not in mouseDown; solo on Option-click in mouseUp when nothing was dragged, so that Option-drag is Q again (or drop the words).

### dsp-10 [MEDIUM] [PLAUSIBLE] src/ChannelEQ.h:841-854, 606 - Max EQ: automating a Spectral band's On moves the track in time
- Why: the latency reported follows the stored values (`v.on.get()`), the FFT stage runs only while a Spectral band is on by automation (`spectral.isActive()`). Automation off = 2560 samples (53 ms) early, back on = a jump.
- Fix: keep the stage running whenever `usesSpectral()` ignoring `on` (latency counted for a used Spectral band, on or off): `spectral.process` also with no active band; and `latencyNow()` without the `on` test.

### dsp-11 [LOW] [CONFIRMED by reading] src/ChannelEQ.h:579, 242-263 - Max EQ asks for memory on the audio thread while a Spectral band is moved or automated
- `spectral.setBands` (vectors made anew, 1025 curve points per band) runs in `process`. Fix: fixed arrays `std::array<Band, numBands>` with `std::array<float, N/2+1>`, and only threshold / range copied when nothing else changed.

### dsp-12 [LOW] [CONFIRMED by reading] src/ChannelEQ.h:590-605 - Max EQ Solo in Linear Phase is heard through the whole EQ curve
- The solo is made before `lin.process`, which then puts all static bands on it. Fix: make the solo after the FIR (keep a dry copy delayed by the FIR), or while solo is on load a flat FIR.

### dsp-13 [LOW] [CONFIRMED by reading] C3 / C4: src/ChannelEQ.h:1787, src/MaxVoiceHeard.h:26, src/MaxVoicePlugin.h:1054, 1511 (also MasterTap.h:110, MatchReference.h:1458) - these write note 60 as C4 always
- The piano roll, Sampler, Chord Pad follow the setting "Middle C is called" (default C3): the same sung note reads C3 there and C4 in Max EQ and Max Voice. MaxSampler.h:793 (root menu) is fixed to C3 and differs from its own chip when the setting is C4.
- Fix: `n / 12 - 5 + Prefs::middleC()` in all of them; root menu labels likewise.

### dsp-14 [LOW] [CONFIRMED by reading] src/MaxVerb.h:822, 670-677 - Max Verb: a click on the character that is already lit changes the sound
- `setMode` always rewrites Size, Diffusion, Early, Bass, High cut, Damping and Treble; values set on the More page or by a preset are gone. Fix: `if (m == modeV.get()) return;`.

### dsp-15 [LOW] [CONFIRMED by reading] src/MaxVoicePlugin.h:1114 - Max Voice, Auto key from the menu: the own scale is not in the undo step
- `removeProperty ("tuneMask", nullptr)`: Undo brings the manual mode back without the scale. Fix: `MaxUndo::begin` first, then both changes with the undo manager (as line 1078-1081).

### dsp-16 [LOW] [CONFIRMED by reading] src/MaxAType.h:381-388, src/MaxGBus.h:369-375 - A-Type and G-Bus knobs do not move with automation
- Their timers repaint only the meter (and the bar after Undo). IN and AUTO FADE became automatable today: the lamps stay as they were. Fix: a signature of the parameters' values in the timer, as in Glow / Tape / Breath.

### dsp-17 [LOW] [CONFIRMED by reading] src/MaxModule.h:236-242 (Verb), src/MaxComp.h:522, 824 - Shift during a drag still jumps
- The other windows restart the drag when Shift changes ("no jump when Shift changes"); these two do not. Fix: the same line.

### dsp-18 [LOW] [CONFIRMED by reading] src/MaxSampler.h:455-465, 649-653 - a sound that is missing on disk looks like an empty layer
- `loadLayer` puts a null sound and the window says "Drop a sound here": no name, no hint why the song is silent. Fix: when `file` is set and the sound is null write "Missing: <name>" and offer Load.

### dsp-19 [GAP] Max EQ, Max Verb, classic Max Comp, Sampler and Remix FX have no own presets (`MaxPresets::addTo`) and no typed values (Cmd-click), Sampler and Remix FX no mouse wheel and no A / B - the other windows of ours do.
