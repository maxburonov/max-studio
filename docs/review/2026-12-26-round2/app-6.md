# App tester 6: our own plug-ins (0.1.181)
Method: small programs that link the real code (/tmp/app6: a, b, c, d, f, k, s; `b.sh` builds them), the real plug-in classes through `applyToBuffer`, and the whole engine (render and live through the hosted
device) where said. The app binary itself was only opened with each plug-in window (12 windows, pictures /tmp/app6/out/ui_*.png); the windows were worked by synthetic mouse events in the real editors, not by xdotool.
Signals: "voice" = 170 Hz sung tone + band-limited hiss, the same at every rate; sines; noise. "res" = residual under the first signal, in dB (-250 = the same samples).
Result: 0 HIGH, 6 MEDIUM, 6 LOW. Known and open things (single badly fitted rack settings, Gate Drums) left out.

## Part 1: findings

### app6-1 [MEDIUM] [CONFIRMED] ChannelEQ.h:640, MaxVerb.h:225, MaxRemix.h:62, Plugins.h:136 - one bad sample (NaN / Inf) silences Max EQ, Max Verb, Max Remix FX and Transient, also after Stop and Play (c8-3 is half done)
- Steps: a track with Max EQ; one sample of its sound is not a number (a broken 32-bit file; Inf from an outside plug-in - the engine cleans only NaN there, see c8-3).
- What happens: the track is silent from that sample to the end, in the render and live, and still silent after Stop, Play from a later place. Nothing says so.
- Proof (engine, 48 kHz, a file with one NaN at 1.0 s beside a clean track): level of the last 0.5 s without a plug-in -24.8 dB; with Max EQ, Max Verb, Max Remix FX, Transient -30.8 dB = only the other track is left; Glow, Compressor
  and Tape go on. The same in render, live, and live again from 1.5 s. Plug-in alone, 44.1 / 48 / 96 kHz: after NaN or Inf every later sample of EQ, Verb and Remix FX is not finite (Transient: silence). All 30 rack modules, G-Bus, A-Type, Breath, Voice recover.
- Fix: `maxdsp/Finite.h` as in the others, at the top of the four `process` / `applyToBuffer`, and a reset when the output went bad.

### app6-2 [MEDIUM] [CONFIRMED] MaxVoicePlugin.h:460 - Max Voice: MIX between 0 and 100 % makes the voice thinner and quieter than either end (the dry part is in time but not in phase)
- Steps: Max Voice as opened, turn MIX to 50 %.
- Proof (level, voice signal, 48 kHz; 44.1 and 96 alike): 0 % -21.6, 25 % -25.4, 50 % -25.8, 75 % -22.1, 100 % -18.8 dB. One card at a time: TONE alone -21.6 / -27.8 / -21.7 (0 / 50 / 100 %: a 6 dB hole); the others within 0.3 dB of a straight line. Measured phase
  of the wet sound: TONE +96 degrees at 300 Hz (its low cut), TAME -160 degrees at 4 kHz (its bands). All cards: +88 at 300 Hz, -131 at 4 kHz.
- What should happen: a value between the two ends, as a parallel mix.
- Fix: the dry part goes through the same all-pass (the low cut's phase as an all-pass, TAME's band split added up again without gains). Old projects: keep by `maxVersion`.

### app6-3 [MEDIUM] [CONFIRMED] maxdsp/src/MaxVoice.cpp:441-482 - Max Voice: the cards' On / Off switches click, and since plugins-42 they can be automated, so the click is printed
- Steps: automate "Dynamics On" (or press the card's switch) while the voice sounds.
- Proof (render path, 150 Hz sine at -20 dBFS; what is above 3 kHz at the switch, steady -60 to -80 dBFS): TONE off -11.8, DYNAMICS on -23.8 / off -25.6, TAME on -22.7, AIR on -23.5, COLOR on -42.3, SPACE off -51.6 dBFS. On the voice signal the jump (third
  difference) stands 30 dB (SPACE off) to 57 dB (AIR on) over the voice's own; TONE was not caught there, SPACE on makes none.
- Fix: each card runs all the time or is started again, and its output is crossfaded with its input over 20 ms. The knobs beside them (Input, Output, Intensity) are smooth or nearly so.

### app6-4 [MEDIUM] [CONFIRMED] MaxLook.h:365 (MaxAB::switchTo), MaxRack.h:1429 (the rack's own) - after A / B, Undo and Redo write the other slot's values into the one that is heard
- Steps: set A. B: turn a knob. Back to A. The arrow is lit; press Undo (or Cmd-Z).
- What happens: A's knob takes the value B had before the turn. Glow Wet 0.491 -> 0.539, Compressor Mix 0.794 -> 0.839, Tape Mix 0.283 -> 0.400, A-Type Headroom, Breath, Verb, Remix FX, Transient alike (8 of 11 plug-ins;
  EQ and G-Bus: B's step was no change of value; Max Voice: arrow not lit, nothing changed; the rack has the same code, by reading). With a preset chosen in B: Undo, then Redo while on A puts B's preset into A
  (Compressor A "Clean, 20 %" became "FET, 60 %").
- What should happen: a comparison never changes what is compared.
- Fix: make the switch itself one undo step (the property writes with the UndoManager, `beginNewTransaction ("A / B")`): Undo then first goes back to B and only after that takes B's knob back. Rack the same.

### app6-5 [MEDIUM] [CONFIRMED] ChannelEQ.h:871 and :1006 - Max EQ: a band taken back with Undo is there again after the project is opened (the rule for projects from before bands could be added)
- Steps: EQ with one to six bands, double-click to add one, Undo, save, open.
- Proof: bands 1 -> 1 after Undo, 2 after opening; also 2 -> 3, 3 -> 4, 4 -> 5, 5 -> 6, 6 -> 7 (slots 2 to 7 of 24; slots 1 and 8 not). It stands at 0 dB, so the sound is the same (res -272), but it is one more point, and it takes a slot.
- Why: Undo leaves `b3on`, `b3q`, `b3thr`, `b3range` in the state and takes `b3used` away; "has on, has no used" is read as an old project.
- Worse, by the same rule: Generic Controls (More menu) lists all 24 bands. "Band 6 On" + "Band 6 Gain" +12 there do nothing now (no `used`), after opening the band plays: res against dry -271 dB before, -7.7 dB after, 1 dB louder.
- Fix: write `used` = false for every band when a new EQ is made, and take the rule only when no band at all has a `used` and the state has no `maxVersion`.

### app6-6 [MEDIUM] [CONFIRMED] MaxSampler.h:306 (freeVoice) - Max Sampler: a note that takes over a sounding voice cuts it off at once: a click
- Steps: Voices 1 (a mono 808), Glide 0, a new note while the last one sounds; or more notes than Voices.
- Proof: 441 Hz sine, two notes 0.4 s apart: a step of -7.2 dBFS in one sample at the second note (the sine's own largest step: -30.8). Glide > 0 in Chromatic is not touched (the voice goes on).
- Fix: the old voice fades in 3 - 5 ms in one of 4 spare voices, the new one starts on time.

### app6-7 [LOW] [CONFIRMED] maxdsp/src/CompModel.cpp:76, GateModel.cpp (outG), MaxSampler.h:420 - level knobs still step per block (plugins-39 left these out)
- 6 dB in 1 s as automation in a render, a 150 Hz sine; what is above 3 kHz, relative to the sine: FG-Stress Input -42, Output -47; U73b Output / Input -48; FG-401 Make-Up, The Monster, FG-116 (all three) Input / Output -50 to -51; VCC Input -50; Custom Opto Output -51; FG-2A Gain -53. The rack's
  other output knobs (Trimmer, CS-EQ, Hollywood, FG-73 ...) -106 to -110, Max EQ -90, Max Compressor -113. Sampler Volume, 24 dB in 1 s: -33 dBFS above 5 kHz at a 6 dBFS sine. Fix: inG / outG glide per sample over 20 ms.

### app6-8 [LOW] [CONFIRMED] ChannelEQ.h (band On), GBus.cpp (IN) - switched off while sounding they click
- As app6-3: a +6 dB band on the sine off -27.7 dBFS (on -65.3); G-Bus IN on -35.0, off -39.4 dBFS. Fix: On / Off glides as Gain to 0 dB (cuts: a crossfade), IN crossfades 20 ms.

### app6-9 [LOW] [CONFIRMED] MaxGBus.h:118, MaxVerb.h:756 - two factory preset lists are not the whole sound (plugins-21)
- G-Bus: AUTO FADE on, choose "Drum Bus": the fade stays on, silence (last 0.5 s -240 dB, in -21). Also IN off stays off. Verb: Echo Time, Feedback, Sync and Bounce of the old setting stay (900 ms / 0.9 / 9 / off after "Vocal Plate"), heard as soon as Echo is turned up. The other 7 lists sound the same from the default and from
  random settings (EQ and Remix FX: residual -50 dB or less, the glide out of the old setting). Fix: fade = 0, in = 1; the four echo values to their defaults.

### app6-10 [LOW] [CONFIRMED] MaxRack.h:325 - an old project whose rack has a slot switched off with OUT GAIN not at 0 changes its level
- 0.1.169 against now, the same state without `maxVersion`: a rack with slot 8 off at +3 dB plays 3.0 dB quieter (-13.8 -> -16.8 dB). The fix of 24 December is right for new racks but has no version guard. Fix: with `maxVersion` 0 the slot that is off keeps its OUT GAIN, or tell the user.

### app6-11 [LOW] [CONFIRMED] MaxLook.h:422 (MaxPresets::mark) - after Undo of one of your own presets its name stays in the box
- Settings go back (state equal), the box still says the preset taken back (12 of 12 plug-ins), because `presetUser` is written without the UndoManager; `presetIndex` alike, so the arrows go on from the wrong place. Fix: both with the UndoManager.

### app6-12 [LOW] [CONFIRMED] PluginWindow.h:29 - Generic Controls of Max EQ shows 168 band knobs, those of unused bands do nothing
- See app6-5. Fix: only the bands in use (as the window), or `used` = true when such a knob is moved.

Looked at and NOT a fault: the rack's OUT GAIN and a switched-off slot's delay keep a remainder when the plug-in alone is started, but in the engine (project opened and rendered, live, render of an empty bar) it is never heard. Two passes of Max Voice (doubler) differ by -37 dB and of Tape (wow 100 %)
by -15 dB: their movement is free, with it at 0 they are equal. Breath's Sensitivity changed nothing on noise breaths at five levels (-24 to -48 dB); by the code it only decides on breaths with a pitch in them.

## Part 2: inventory
| What | How much | Result |
|---|---|---|
| Every automatable control over its range, 44.1 / 48 / 96 kHz | 294 (11 plug-ins, 30 rack modules): 6 values a rack knob, 9 the others, every switch position | no NaN; levels at the three rates within 0.7 dB (Gate Classic's side-chain filters 0.9, Gate Drums left out); each does something, except: Breath Sensitivity (above), G-Bus Fade Rate (needs AUTO FADE), phase switches (level only). EQ: only band 1 of 24 |
| EQ slopes 6 / 12 / 24 / 48 dB, Low and High Cut, 3 rates | 24 | right |
| Sampler: layer A and global | 25 settings x 3 rates | ok (pitch, length, level the same at all rates); block sizes 32 - 2048 the same samples, Motion too; steal: app6-6 |
| Remix FX pads, Gate, Filter in 4/4 and 6/8 | 8 each | ok, back to dry exactly after release |
| Automation: jump and 1 s sweep of every knob | 11 plug-ins, 30 modules | app6-3, 7, 8 |
| Latency reported / measured, 5 rates | 41 x 5 | equal (Tape at 96 kHz 332 / 330: its wow; Voice +1: its phase; Breath only at 44.1 / 48) |
| Track in time, on and bypassed, render and live, 48 kHz | 15 set-ups (Voice with TUNE, three TAME modes, EQ Linear / Spectral / both, rack 3 modules) | in time; bypassed = the dry samples in a render |
| Block sizes 32 - 4096, render / live path | 41 | the same samples (Voice, Tape: above) |
| Silence, +12 dB square, 1e30, NaN, Inf | 41 x 3 rates | silence stays silence; app6-1 |
| Saved, copied, opened again; with and without `maxVersion` | 12 plug-ins x 8 random states (EQ 10) | the same samples; app6-5 |
| Copy / paste plug-ins to another track, one Undo | 11 | ok (Transient is no insert) |
| Factory presets from default and from random, Undo, Redo | 9 lists, all presets (A-Type 105, G-Bus 32) | ok; app6-9 |
| Own presets save / load / Undo | 12 | ok; app6-11 |
| A / B there and back | 11 (rack: window's own, by reading) | ok; app6-4 |
| Undo / Redo of each control | 458 tries | all right, state and sound |
| Windows: click, drag, wheel, double-click on a grid | Glow, Compressor (new look), Breath, Tape, Verb, EQ, G-Bus, A-Type, Remix FX, Sampler, Voice (TONE page only, click and drag), rack (coarse grid) | one step each, Undo complete; EQ Add Band: app6-5. No crash |
| Old projects: 0.1.169 against now | 219 states (default, presets, random, 30 modules), 48 / 44.1 kHz | same samples: Glow, Compressor, Breath, Tape, A-Type, G-Bus, Transient, Voice, rack modules alone. Cause not found: one Voice state (-52 dB, only at 48 kHz) and one EQ state (Linear with two Spectral bands on Right, -42 / -38 dB). EQ Linear with M / S bands differs (dsp-1, on purpose). Verb's first second differs (-13 to -47 dB, falling): the old
  one slid its pre-delay in from 0. Tape Stop -21 dB (2 samples, a fix). Rack: app6-10 |

Not reached: the Compressor's external side chain and its classic look, Voice's other six pages by hand, learning (Voice, Breath) and "Learn whole song", MIDI to the Remix pads, Sampler layers B - D and Slice at hits, Max Guide, EQ bands 2 - 24 one by one, whole-song automation curves drawn in the lane,
projects from before 0.1.169, a multi-hour run, long names.

## Part 3: hand tests on the Mac (short)
1. Max Voice on a vocal, MIX slowly 0 -> 100 %: is it thin in the middle?
2. The same vocal plays, press DYNAMICS and AIR on and off: a click?
3. Sampler, an 808, Voices 1, Glide 0, notes that overlap: a click at each new note?
4. EQ: add a band, Cmd-Z, save, close, open: how many points?
5. EQ in A, turn a knob in B, back to A, Cmd-Z: does A stay?
