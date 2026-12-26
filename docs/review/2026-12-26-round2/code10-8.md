# code10-8 - maxdsp: include, src (with vocal/), tests  (tester 8, snapshot 0.1.178)
Findings: 1 HIGH, 3 MEDIUM, 3 LOW. "CONFIRMED, run" = seen in a small program (/tmp/c8/p) linked with the snapshot's own code, on Linux x86_64. Nothing was run on a Mac, and the app was not run.
None is in the earlier lists (compared after the reading with ../2026-12-26/*.md, code*.md, control.md, done-*.md). c8-1 touches the same function as dsp-21; c8-4 is what dsp-34 / tools-16 left (they fixed drums only).

### c8-1 [HIGH] [CONFIRMED, run] maxdsp/src/RackModule.cpp:473-478 (updateDyn) with maxdsp/src/RackDyn.cpp:20-41 - the rack's compressors and gates do not sound like their own measured default; Gate Drums as opened does not gate at all
- Steps: put Gate Drums in the Max Virtual Mix Rack, touch nothing, play drums with bleed.
- Why: updateDyn gives EVERY knob to rackdyn::params, also those standing at their default. params() adds (curve at the value - def) for each. The setting measured at a knob's own default value is a separate fit of the
  same sound, with other numbers than `def`. One such set alone sounds nearly the same; the sum of many differences does not. RackDyn.h states the rule as default + the sum over the MOVED controls, and the loop for the switches (480-488) skips defaults. The knobs' loop does not.
- Run, Gate Drums, 10 knobs at their defaults: ratio 13 -> -9.18 (clamped to 1 = no gating), threshold -28.15 -> -61.74, release slope 0.15 -> 1.63. Drum hits with bleed at -44.4 dB: default set -59.9 dB, module as opened -44.8 dB.
  Gate Classic, bleed after the module: -47.8 dB.
- Run, compressors, gain of a steady 1 kHz tone, default set / module as opened (dB):

| module | input dBFS | default set | as opened |
|---|---|---|---|
| The Monster | -18 / -12 / -6 | +7.9 / +2.2 / -3.5 | +6.0 / +0.3 / -5.4 |
| FG-Stress | -48 / -18 / -12 | +5.5 / +4.0 / -1.3 | +4.3 / +1.6 / -3.9 |
| U73b | -48 | +8.0 | +10.6 |
| FG-2A | -6 | -15.1 | -17.3 |
| FG-116 | -6 | -1.3 | -0.4 |
| Custom Opto | -12 | -2.15 | about 0.8-1.0 higher |

- Not from last night: the line was the same before 6f9c423 except for Mix. All sound versions (0, 1, 2) have it. The test in test_rackdyn.cpp asks only `params (m, {})`, so it passes.
- Fix: a knob at its default adds nothing, and in params() the point whose value is the default takes `m.def` (put in if there is none), so there is no jump when the knob leaves the default. The other measured points stay exact.
  Only from a new sound version (3), so that saved songs keep their sound. Test: for each dyn module, the parameters after create() == those of `def`. (The fix itself was not built.)

### c8-2 [MEDIUM] [CONFIRMED, run] maxdsp/src/BeatTrack.cpp:167 with 257-258, 309, 371-378 - Grid to Audio loses the first beat of a loop that starts exactly on its first hit
- Steps: a loop cut on the kick (the usual way), Grid to Audio.
- Why: the hit at sample 0 is found a little before 0 (-0.0008 s). strongestOnset returns that time, and its callers take every value < 0 as "no hit". GridToAudio.h:103-142 then starts the bars from beat 2.
- Run, 16-beat loops: first line one beat late at 44.1 kHz 105 and 120 BPM, 48 kHz 120 and 140, 96 kHz 105, 120 and 140 (e.g. 0.571 s instead of 0).
- Fix: `return best < 0 ? -1.0 : std::max (0.0, e.timeOf (best));`. Run with this line in a copy: the first line is 0.0000 in all 12 cases (44.1 / 48 / 96 kHz, 85 / 105 / 120 / 140 BPM).

### c8-3 [MEDIUM] [CONFIRMED, run] one bad sample (Inf, or NaN) silences or breaks several processors until they are reset - Tape, VoiceColor, VoiceSpace, VoiceTame (EQ, mud, de-esser, resonances), so Max Voice; RackModule (EQ modules); GBus; AType
- Steps: a processor gets one Inf sample (a broken outside plug-in in front). Rare. The engine cleans only NaN, not Inf, out of a plug-in's output (tracktion_GlueCode.h, sanitise).
- Why: the bad value stays in the filter state. CompModel.cpp:68, GateModel.cpp:50, Enhancer.cpp:78 and Dop361.h:67 have a guard; these do not.
- Run: Tape, VoiceColor, VoiceSpace, the VoiceTame parts and the rack EQ modules give no good sound again until reset; Max Voice's voice is gone (output -34 dB). GBus sticks with Inf (it ignores NaN).
  On x86 also memory errors: GBus.cpp:88 crashes with Inf (float -> int index), AType.cpp:116-119 reads outside its table. On the Mac (arm64) that conversion saturates, so no crash is expected there (not run).
  By reading only: BreathControl.cpp:212 keeps the bad value in hpY, so breaths are not found any more.
- Fix: the guard of CompModel.cpp:68-69 (bad samples -> 0, reset when the state is bad) at the top of process() in Tape, MaxVoice, RackModule, GBus, AType and BreathControl.

### c8-4 [MEDIUM] [PLAUSIBLE, by reading] maxdsp/src/SongRead.cpp:188, 290-295, 609 - with two bass stems ("808" and "Bass") only the first is read
- Steps: Max AI reads a song whose stems include an 808 track and a bass track. MaxAISong.h (kindOf) makes both Kind::bass.
- Why: `find (Kind::bass)` returns the first one. The second is in neither the bass line nor the chords' bass, nor in the other parts (groups() takes harmony only), and nothing says so. dsp-34 / tools-16 repaired this for drums.
- Fix: add all bass stems together (x22, Cqt, on) as is done for the drums.

### c8-5 [LOW] [CONFIRMED, run] maxdsp/include/maxdsp/NoteClean.h:176-179 - Audio to MIDI, melody + grid: two notes pulled onto one line both stay
- Run: 0.500 s, 0.020 long, pitch 62 and 0.500 s, 0.430 long, pitch 64: a 20 ms blip together with the real note. dsp-28 covers equal pitches only.
- Fix: in the mono loop, when the next note starts less than 0.03 s after this one, keep the longer of the two and drop the other.

### c8-6 [LOW] [CONFIRMED, run] maxdsp/include/maxdsp/NoteClean.h:139-142 - the key snap comes after the range fold and can leave the range
- Run: range 49..61, C major: 49 becomes 48.
- Fix: when the snapped pitch is outside lowest..highest, take the nearest scale note inside.
- Not to be heard in the app today: its only caller (AudioToMidi.h:241-262) leaves the range at 0..127.

### c8-7 [LOW] [CONFIRMED, run] maxdsp/tests/test_rackfixes.cpp:15-18 - the test's own operator new / delete makes AddressSanitizer stop the whole test run (alloc-dealloc-mismatch)
- Why: the nothrow forms are not replaced, so memory from `new (nothrow)` (std::stable_sort) is freed with the replaced delete. A fault of the test, not of the app.
- Fix: add the nothrow forms, or leave the replacement out under `__SANITIZE_ADDRESS__`.

## Sanitizer build (-fsanitize=address,undefined)
- Builds without errors. maxdsp_tests: all 126 cases outside autofx passed (200778 assertions; run with alloc_dealloc_mismatch=0 because of c8-7), all 23 autofx cases passed (18705474 assertions). The only report is c8-7.
- maxvocal_tests: NOT finished. The server was short of memory, the process was paused from outside, and I ended it; it had written no result. So the vocal code (VocalMatch, WorldShifter, HarmonicNet ...) has no sanitizer result from me.

## Processors tried (44.1 / 48 / 96 kHz; blocks 1, 17, 512, 4096; mono, stereo; silence, full scale)
- With good input all agree between block sizes and stay finite: Dop361, CompModel, GBus, AType (5 modes x 3 side-chain filters), Tape, GateModel, Enhancer, BreathControl, VoiceColor, VoiceSpace, VoiceTune, the VoiceTame parts, MaxVoice (4 set-ups).
- 30 rack modules, sounds 0 and 2: block sizes 1 and 4096 at 48 kHz. Every control at both ends at the three rates: nothing non-finite, no peak over 40.
- Curve modules after 60 rounds of knob moves equal a fresh one (5 modules). VoiceTune is within 1.6 cents, 44.1-192 kHz.
- Bad input: see c8-3. These recover: CompModel, GateModel, Enhancer, Dop361, VoiceTune, the rack's curve and compressor modules; AType too, apart from the read outside its table.

## Files read (lines)
Every line was shown, but some very long lines (mostly in the tests) were cut at about 200-280 characters. Exceptions are below.
- include/maxdsp: NoteClean 184 (notes clean-up), SoundFeatures 134 (sound description), VoiceTune 84, VoiceLearn 53, VoiceSpace 70, VoiceTame 171, VoiceColor 63, MaxVoice 250 (Max Voice), Dop361 134 and Enhancer 164 (Max Glow), CompModel 80, GateModel 45, Adaa 42 (anti-aliasing), RackVariant 39, RackCurve 46, RackDyn 26, RackEq 43, RackCut 53, RackFilters 53, RackModule 123 (rack), QuantizeGrid 60, GBus 72 and GBusPresets 62 (Max G-Bus), AType 127 (Max A-Type), AutoFx 169 (automatic effects), BeatTrack 73, KeyFinder 66, SongRead 65 (song reading), BreathControl 89 (Max Breath), FirConvolver 35, Tape 97 (Max Tape)
- include/maxdsp/vocal: PitchShifter 176, WavIO 12, Units 20, Rebuild 79, Synth 84, HarmonicNet 109, PYin 66, VocalMatch 213, Signal 16, Notes 29, MatchCheck 40 (Match to reference)
- src: GateModel 92, CompModel 121, MaxVoice 582, VoiceColor 134, VoiceTune 252, VoiceSpace 167, VoiceLearn 113, VoiceTame 637, RackDyn 63, RackFilters 112, RackCurve 69, RackEq 74, RackCut 156, RackVariant 102, RackModule 600, FirConvolver 115, SongRead 695, AutoFx 1204, Tape 381, Enhancer 207, BreathControl 253, BeatTrack 389, KeyFinder 210, AType 261, GBus 96
- src/vocal: Synth 357, PYin 265, HarmonicNet 519, Units 27, WavIO 79, Rebuild 541, VocalMatch 1873, PitchShifter 379, Notes 233, MatchCheck 205, WorldShifter 463, HarmonicShifter 540
- tests (test_*.cpp, each for the class of its name): compmodel 118, autofx 655, voicetune 103, noteclean 86, adaa 76, vocalmatch 668, soundfeatures 124, voicelearn 67, songread 75, gbus 70, rackmodule 184, rackfixes 164, voicetame 128, atype 112, voicecolor 78, rackcurve 29, rackfilters 79, rackdyn 40, firconvolver 34, voicespace 122, tape 154, quantizegrid 62, pluginfixes 99, breathcontrol 184, gatemodel 64, beattrack 141, keyfinder 89, enhancer 69, maxvoice 208
- Not read in full: ATypePresets.h 144 (generated, about 2/3), MaxF0Weights.cpp 299 (generated, head and tail).
- Generated, named only: RackCurveData, RackDynData, RackEqData, RackCutData, RackVariantData, RackShapeData, RackDefaultsData, RackControlsData, TapeData, MaxVoiceData, ATypeFit, VocalMatchWeights (.inc). maxdsp/tools was not in my part.
