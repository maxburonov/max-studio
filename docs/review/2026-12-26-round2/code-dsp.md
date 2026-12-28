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

## Findings (second part: the windows around plug-ins, the tools of the part, the DSP)

### dsp-20 [HIGH] [CONFIRMED by reading] src/PluginWindow.h:39-71, 1204-1230 with src/MaxRack.h:186-204 - "Generic controls" of a rack left open: the app reads freed parameters
- Steps: Max rack, open "Generic controls"; change or remove a module in the rack window; move a slider of that module in the controls window, or close it. The same after "Reload plugin" (969) of an outside plug-in.
- Why: `Row` keeps `te::AutomatableParameter&`. The rack takes a module's parameters away with `deleteParameter`, a reload makes new ones; nobody else holds the old ones. `~Row` then calls `removeListener` on freed memory.
- Fix: `te::AutomatableParameter::Ptr param` in Row, and the panel makes its rows again when `plugin.getAutomatableParameters()` is not the list they were made from (a slow timer is enough).

### dsp-21 [MEDIUM] [CONFIRMED, run] maxdsp/src/RackModule.cpp:270, 473-489, maxdsp/src/RackDyn.cpp:42-52 - rack compressors: Mix is not a dry / wet blend; at Mix 0 the other knobs are still heard
- Why: for the dynamics modules the Mix steps are only one more set of fitted parameters, added to the differences of the other knobs. `CompModel::Params::mix` is never set.
- Run (1 kHz at -12 dBFS, the module's own ranges, level against the input at Mix 0): FG-116 -0.13 dB with the rest at default (right), but Input at its top +17.62 dB, Output at its top +11.72 dB;
  FG-2A Gain at top +38.8 dB, Peak Reduction at top -26.3 dB; FG-401 Threshold at bottom -24.4 dB, Make-Up at top +25.2 dB; FG-Stress Input at top +15.7 dB; The Monster and Custom Opto alike.
  So parallel compression with a rack compressor (Mix 30-60 %) has the wrong level and too much of the compressor as soon as another knob is moved.
- Fix: leave "Mix" out of the list given to `rackdyn::params` and set `want.comp.mix = clamp (Mix / 100, 0, 1)` (CompModel blends against its own input already). New sound version only (`sound >= 1` as in plugins-6), so saved projects stay.
  Then a null test against the measured Mix 12 / 25 / 50 / 75 steps.

### dsp-22 [MEDIUM] [CONFIRMED by reading] src/PluginWindow.h:568-609, 215-226, 625-633 - the Mix knob in the header of outside plug-ins shows an old value and scrolls the wrong way
- The value is read in the constructor and after a preset only: after Undo, or while Mix is automated, the ring stays where it was; the next drag starts from that wrong value and jumps the sound.
- `mouseWheelMove` moves 5 % per event whatever the size (a trackpad swipe = 0 or 100 %), `deltaY == 0` (Shift + wheel on macOS comes as deltaX) always goes down although the tip says "Shift = fine", and there is no undo step of its own.
- Fix: in timerCallback, when the mouse is not down on it, `mix.value = ext->wetGain->getCurrentValue()` and repaint on a change; wheel: `MaxWheel::step` as our own windows use.

### dsp-23 [MEDIUM] [CONFIRMED by reading] src/PluginWindow.h:785-790, 939-952 - Undo after a factory preset from the menu, or after "Randomize settings", does not bring the sound back
- stepPreset (854), reset (865) and own presets (817) go through `PluginStateUndo::run`; these two only begin a transaction. ExternalPlugin does not load its state again when the state text is undone, so Cmd-Z changes the text (or nothing) and the plug-in sounds on as it was.
- Fix: `PluginStateUndo::run (*ext, "preset", [&] { ext->setCurrentProgram (i, true); })` and the same around the randomize loop.

### dsp-24 [MEDIUM] [CONFIRMED by reading] src/Warp.h:166-184, 505 - a plain number from 60 to 200 in a file's name is taken for its tempo and the recording is stretched
- Steps: drop "Lead Vox 102.wav" or "Take 90.wav" (up to 45 s) into a project of another tempo.
- Why: line 172 takes any whole number 60-200 without "bpm" next to it and sets `bpmFromName`; line 505 then follows the tempo without the loop-length test that line 497-500 says is needed - also on voice tracks (only key / chords look at `voice`). Groove.h:166-173 reads names the same way.
- Fix: a number without "bpm" beside it counts only when the length is a whole number of bars at that tempo (`loopLike`); and never on a voice track.

### dsp-25 [MEDIUM] [CONFIRMED by reading] src/PluginWindow.h:827-835 - "Save preset as" writes over an own preset of the same name without asking
- The old sound is lost for good. Our own plug-ins (`MaxPresets::save`) make "name 2". Fix: `getNonexistentSibling`, or ask.

### dsp-26 [LOW] [CONFIRMED, run] maxdsp/src/VoiceSpace.cpp:108-166, maxdsp/src/MaxVoice.cpp:511 - Max Voice: SPACE switched on again plays the echo and reverb of the moment it was switched off
- While SPACE is off its stage does not run and nothing clears it. Run: 0.1 s of tone, off, on again with silence coming in: a -19.9 dBFS burst (echo at -6 dB). The doubler's 40 ms and TAME's listen line do the same, shorter.
- Fix: in MaxVoice::process remember the last `spaceOn && alone`; on a change to on call `space.reset()`.

### dsp-27 [LOW] [CONFIRMED, run] maxdsp/include/maxdsp/MaxVoice.h:198 - Max Voice: the learnt resonance cuts are drawn by the wrong switch
- `tameCutDb` adds `res.curveDb` when TONE is on; the cuts run when TAME is on (MaxVoice.cpp:447). Run with a learnt -6 dB cut at 3 kHz: TAME off shows -6.0 dB (nothing is cut), TAME on with TONE off shows 0.0 dB (it is cut).
- Fix: `(tameOn ? res.curveDb (hz) : 0.0) + (toneOn ? mud.curveDb (hz) : 0.0)`.

### dsp-28 [LOW] [CONFIRMED, run] maxdsp/include/maxdsp/NoteClean.h:128-147 - audio to MIDI with a key set can leave two equal notes on top of each other
- Notes are joined first and moved into the key afterwards: C and C# found together become C and C (run: two notes 60, both 0.00-1.00). The first note-off then cuts the second. Fix: after the key and grid steps join equal pitches that overlap (the join block once more with a gap of 0).

### dsp-29 [LOW] [CONFIRMED by reading] src/Bridge.h:375-380 - a crashed Intel plug-in lets the track play early
- The audio passes through at once while the latency reported stays (pipeline 512 + the plug-in's own). Fix: delay the pass-through by `getLatencySamples()`.

### dsp-30 [LOW] [CONFIRMED by reading] src/PluginWindow.h:1067, 1136-1165 - after "Reload plugin" Cmd-Z no longer knows that plug-in's knobs until its window is opened again
- `PluginParamUndo` is made in the window's constructor only and listens to the old instance. Fix: make it again in `recreateEditor`.

### dsp-31 [LOW] [CONFIRMED by reading] src/Groove.h:268-269 - a groove taken from an audio clip is read from the whole file, not from the clip's part
- Fix: pass the clip's offset, length and speed.

### dsp-32 [LOW] [CONFIRMED by reading] src/DrumKit.h:366-375, 409-428 - drum kit picks are saved without undo and "Pick all again" makes one undo step and one listen per sound
- Fix: one transaction around the loop, the picks written with the undo manager, the window refreshed on undo.

### dsp-33 [LOW] [CONFIRMED by reading] src/KompleteKontrol.h:350-355 - volume and pan turned on the keyboard make undo steps without a name
- Fix: `beginNewTransaction ("Volume (keyboard)")` when a turn starts (no turn in the last 0.5 s).

### dsp-34 [LOW] [CONFIRMED by reading] maxdsp/src/SongRead.cpp:592, 256-258 - song reading takes only the first drum stem; two stems with one name share their levels
- With "Kick" and "Hats" as two tracks the hats are never read and nothing says so. `s.on` / `s.level` are kept by name: of two tracks called alike the last one decides where both are silent.
- Fix: sum all stems of Kind::drums into `drum` (and their `on`); keep levels by stem number.

### dsp-35 [LOW] [PLAUSIBLE] src/Loudness.h:558-564 (the spectrum window in a static `unique_ptr`, never freed before JUCE shuts down: a possible crash at quit); src/MaxVoicePlugin.h:930, 1115, 2116 (menus with `[this]` and no `withTargetComponent`: the window closed while the menu is open);
  src/MaxVoicePlugin.h:521-526 (the bypass delay gives up over 8192 samples: 192 kHz with TUNE and Spectral); maxdsp/include/maxdsp/ATypePresets.h "Straight Gate" (Mix 0.0: a gate preset that does nothing - probably a misread knob, compare with the panel).

### dsp-36 [LOW] Dead or doubled code
- Nothing in the app calls: `setMatchNoteTarget`, `clearMatchNoteTarget`, `toggleMatchNote`, `buildVoiceTimbre`, `WorldShifter` as a choice (only `engine` 1), `HarmonicNet::exportOnnx / save / load / builtInSource` (this one would also write `#include "mspitch/ml/HarmonicNet.h"`, a path that is gone), `writeGroundTruthJson`, the trainer. They belong to maxdsp/tools.
- MaxGuide.h:257 (`std::thread worker`, not used); ChannelEQ.h `iconButton`, not used; `whiteKnob` three times (Glow, Tape, Fresh); the same small FFT is written eight times in maxdsp (BeatTrack, KeyFinder, MaxVoice, VoiceTame x2, FirConvolver, Tape, SoundFeatures) beside pocketfft.

### dsp-37 [GAP] src/Bridge.h:575 - the knobs of a bridged Intel plug-in show 0.00-1.00 only (`getText` does not ask the plug-in). Fix: ask the helper for the text of the shown value.

(dsp-13 also: ChordPad.h:194 writes the octave as "C4 = 60" always, its keys at 259 follow the setting.)

## Files read
Every line to the end, unless said. P = /home/claude/wt/plugins, R = /home/claude/wt/read.

| File | Lines | What it is for |
|---|---|---|
| P src/ChannelEQ.h | 2103 | Max EQ: DSP and window |
| P src/MaxLook.h | 467 | what our windows share: undo names, A/B, presets, typed values, wheel |
| P src/MaxAType.h | 561 | Max A-Type shell and window |
| P src/MaxBreath.h | 439 | Max Breath |
| P src/MaxFresh.h | 207 | the shared bar and knobs of the light windows |
| P src/MaxGBus.h | 496 | Max G-Bus |
| P src/MaxHardware.h | 451 | drawing of steel, wood, lamps, meters |
| P src/MaxModule.h | 359 | the module window (Verb) |
| P src/MaxGuide.h | 407 | the song's key from the backing track |
| P src/MaxGlow.h | 685 | Max Glow |
| P src/MaxTape.h | 692 | Max Tape |
| P src/MaxVerb.h | 1017 | Max Verb |
| P src/MaxComp.h | 1010 | Max Comp |
| P src/MaxSampler.h | 813 | Sampler |
| P src/MaxRemix.h | 694 | Remix FX |
| P src/MaxVoiceHeard.h | 150 | Max Voice: what is heard now |
| P src/MaxRackFaces.h | 142 | the rack modules' faces |
| P src/MaxRack.h | 1472 | Max Virtual Mix Rack |
| P src/MaxVoicePlugin.h | 2121 | Max Voice shell and window |
| R src/PluginWindow.h | 1343 | windows of outside plug-ins, scanning |
| R src/PluginLab.h | 652 | measurements of reference plug-ins |
| R src/QuickFX.h | 1048 | Auto FX and quick effects |
| R src/Bridge.h | 949 | Intel plug-ins in a helper |
| R src/Loudness.h | 614 | loudness and spectrum |
| R src/DrumKit.h | 437 | drum sounds for a part |
| R src/Groove.h | 272 | groove templates |
| R src/Warp.h | 730 | tempo / key of files, following the project |
| R src/AudioToMidi.h | 290 | audio to MIDI |
| R src/ChordAI.h | 469 | chords from audio |
| R src/ChordPlay.h | 297 | chord patterns, arpeggio |
| R src/ChordPad.h | 324 | the chord pad window |
| R src/KompleteKontrol.h | 544 | the NI keyboard |
| P maxdsp/include/maxdsp: AType 127, Adaa 42, AutoFx 169, BeatTrack 73, BreathControl 89, CompModel 80, Dop361 134, Enhancer 164, FirConvolver 35, GBus 72, GateModel 45, KeyFinder 66, MaxVoice 249, NoteClean 163, QuantizeGrid 60 | 1568 | the DSP headers |
| P maxdsp/include/maxdsp: RackCurve 46, RackCut 53, RackDyn 26, RackEq 43, RackFilters 53, RackModule 122, RackVariant 39, SongRead 65, SoundFeatures 134, Tape 97, VoiceColor 63, VoiceLearn 53, VoiceSpace 70, VoiceTame 171, VoiceTune 84, ATypePresets 144, GBusPresets 62 | 1325 | the DSP headers, preset tables |
| P maxdsp/include/maxdsp/vocal: HarmonicNet 109, MatchCheck 40, Notes 29, PYin 66, PitchShifter 176, Rebuild 79, Signal 16, Synth 84, Units 20, VocalMatch 213, WavIO 12 | 844 | pitch, notes, match to reference |
| P maxdsp/src: AType 261, AutoFx 1204, BeatTrack 389, BreathControl 253, CompModel 121, Enhancer 207, FirConvolver 115, GBus 96, GateModel 92, KeyFinder 210, MaxVoice 575 | 3523 | the DSP |
| P maxdsp/src: RackCurve 69, RackCut 156, RackDyn 63, RackEq 74, RackFilters 112, RackModule 583, RackVariant 102, SongRead 692, Tape 381, VoiceColor 134, VoiceLearn 113, VoiceSpace 167, VoiceTame 637, VoiceTune 252 | 3535 | the DSP |
| P maxdsp/src/vocal: HarmonicNet 519, HarmonicShifter 540, MatchCheck 205, Notes 233, PYin 265, PitchShifter 379, Rebuild 541, Synth 357, Units 27, VocalMatch 1873, WavIO 79, WorldShifter 463 | 5481 | pitch, notes, match to reference |

Generated tables, named only: ATypeFit.inc 55, MaxVoiceData.inc 537, RackControlsData.inc 192, RackCurveData.inc 49963, RackCutData.inc 6, RackDefaultsData.inc 225, RackDynData.inc 716, RackEqData.inc 267, RackShapeData.inc 43, RackVariantData.inc 14, TapeData.inc 3149,
vocal/VocalMatchWeights.inc 28, vocal/MaxF0Weights.cpp 299 (its head and `loadBuiltIn` seen), src/MaxRackFacesData.inc 315.

Runs (small programs in /tmp/dsp/p with the P files): dsp-21, 26, 27, 28. Everything else is from reading. The app was not built, nothing was heard.

## Comparison with the other reports (made after everything above was written)
Looked at: ../2026-12-26/*.md and code.md. The state is that of wt/plugins at 8b20f3e plus its uncommitted ChannelEQ.h, and of wt/read.

| dsp | Known as | State now |
|---|---|---|
| 1, 2, 3, 10, 12 | new | open |
| 4 | Sampler: code.md; Remix FX: new | open |
| 5 | same kind as plugins-14 | Verb and Comp fixed since I read them; Remix FX (MaxRemix.h:254) open |
| 6, 7 | plugins-21, 40 | fixed since |
| 8 | plugins-12 | Remix FX fixed since (one step per press); open: arrow keys in Max EQ without a name (ChannelEQ.h:1764 on), now LOW |
| 9 | plugins-18 | being fixed (the band goes on when it is dragged); Option-drag = Q still not reachable: look again |
| 11 | plugins-25 | being fixed |
| 13 | midi-39 (Chord Pad), code.md (Sampler menu); Max EQ, Max Voice, MasterTap, MatchReference: new | open |
| 14, 15, 16, 18 | new (18: the text is proposed inside midi-8) | open; 14 now rewrites Bass and the tone knobs through `setTone` |
| 17 | plugins-33 | fixed since |
| 19 | plugins-40, 41 | EQ, Verb, Comp done; Sampler and Remix FX open |
| 20 | new (plugins-13, 14 are other faults of the same window) | open |
| 21 | new (the inventory of plugins.md does not name it) | open |
| 22 | plugins-15, 16 | open |
| 23 | plugins-5, code.md | open |
| 24 | the stretching: new; names as tempo: near midi-40 | open |
| 25 | plugins-30 | open |
| 26, 27, 28, 33, 35, 36 | new | open |
| 29 | plugins-26 | open |
| 30 | plugins-31, code.md | open |
| 31 | midi-40 | open in wt/read |
| 32 | midi-30 (part) | open in wt/read |
| 34 | tools-16 | wt/read adds all drum stems up already (I read SongRead.cpp in wt/plugins, which is older there); open: two stems with one name |
| 37 | plugins-43 | open |

Counts as written: HIGH 3, MEDIUM 13, LOW 19, GAP 2. Fixed or being fixed meanwhile: 6, 7, 8 (most), 9 (most), 11, 17, and parts of 5, 19, 34.
MaxSampler.h, MaxRemix.h and SongRead.cpp differ a little between the two worktrees; I read the wt/plugins ones.
