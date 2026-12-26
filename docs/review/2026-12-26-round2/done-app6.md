# Fixed - app6 (app-6.md), branch fix-app6 (from 0.1.182)
11 fixed, 1 was fixed already (app6-6, by app3-12). Sound mark: new plug-ins are written with `maxVersion` 4 (tracktion_PluginManager.cpp). The app itself was not built or opened, nothing was heard, nothing ran on a Mac.

| Number | State | What changed | By hand |
|---|---|---|---|
| app6-1 | fixed | Max EQ, Max Verb, Max Remix FX, Transient: `maxdsp/Finite.h` before and after the work, start again if the output went bad. The dry part of Max Voice's Mix too (it has filters now) | not by hand |
| app6-2 | fixed (mark 4) | The dry part goes through all-passes with the phase of TONE's low cut and of TAME's de-esser split (`MaxVoice::alignDry`). No latency added. It runs all the time, so nothing old comes out when Mix is turned down from 100 % | new Max Voice, a vocal, MIX slowly 0 -> 100 % |
| app6-3 | fixed | Every card crossfades with its input over 20 ms and starts clean; the echo, the reverb and the doubler get a sound that fades in | press DYNAMICS and AIR on and off while it plays |
| app6-4 | fixed | A / B is an undo step of its own ("... A / B"), in all windows and in the rack | EQ in A, a knob in B, back to A, Cmd-Z: B again; Cmd-Z: B's knob goes back |
| app6-5 | fixed | "Saved before bands could be added" is told by the whole state (no band has `used`, no `maxVersion`), not band by band | EQ, add a band, Cmd-Z, save, open: count the points |
| app6-6 | the same as app3-12, nothing changed | New samplers fade the voice taken over in 3 ms. Samplers of saved projects still click, on purpose (app3-12) | new Max Sampler, 808, Voices 1, Glide 0 |
| app6-7 | fixed (rack: mark 4) | Input and output gain of the rack's compressors and gates and the weight between two measured steps (VCC Input) glide in 20 ms; Sampler Volume over the block | automate FG-Stress Input |
| app6-8 | fixed | EQ: a band's On / Off crossfades 20 ms (every shape, cuts too; also adding, removing, Undo). G-Bus: IN too | a band of +6 dB off while it plays |
| app6-9 | fixed | G-Bus presets: AUTO FADE off, IN on. Verb presets: the echo's time, feedback, sync, bounce to their defaults | AUTO FADE on, choose "Drum Bus" |
| app6-10 | fixed | A rack without `maxVersion`: a slot that is off (or silenced by Solo) keeps its OUT GAIN, and starts at it | an old song with such a rack |
| app6-11 | fixed | The preset's name, its sum and `presetIndex` belong to the undo step (saving a preset is still no step) | load your own preset, Cmd-Z: the name |
| app6-12 | fixed | Generic Controls of Max EQ lists the bands that are there, and follows | More > Generic Controls |

## Old projects
A curve drawn on a card's switch, a band's On, G-Bus IN or Sampler Volume in a project saved before (mark under 4) sounds exactly as it did; without such a curve the crossfade works there too, for the hand. The rack's knobs and Max Voice's Mix are as they were in every plug-in saved before: only a new one has the fix.
- 534 states (11 plug-ins and the rack; default, presets, random, 30 modules; marks 0 and 3 for all, 1 and 2 for the rack and a quarter of the rest) rendered by the 0.1.182 code and by this one, 734 renders, 48 and 44.1 kHz: no difference caused by the change,
  except the racks without a mark that have a slot off (app6-10, wanted). Four random racks (marks 1 - 3) differ by -148 dB or less; the 0.1.182 code gives the same numbers against itself (the values are rounded in the text file).
- Old rack against the real 0.1.169 code: default, 14 random racks, 30 modules, two rates. Before the fix 9 of the 14 random racks were off in level, by up to 3.6 dB; now 44 of 45 are the same (under -150 dB). The last one has CS-EQ switched off: at 48 kHz it is the same samples, 64 later
  (at 44.1 kHz -56 dB, 58 later) - the slot's true delay, reported to the engine since plugins-11.
- 9 controls with a curve, marks 0 and 3: 18 files, byte for byte the same.

## Measured (the tester's programs, 0.1.182 / now)
- app6-2, his voice, 48 kHz, Mix 0 / 10 / 25 / 50 / 75 / 90 / 100 %: -21.5 -23.0 -25.2 -25.7 -22.1 -20.0 -18.7 / -21.5 -21.2 -20.8 -20.1 -19.4 -19.0 -18.7 dB. 44.1 and 96 kHz alike. TONE alone at 50 %: -27.6 / -21.5.
  Single tones 60 Hz - 16 kHz, 50 % against the quieter end, the worst: TONE alone -39.1 / 0.0 dB, all cards -14.2 / -0.1 dB. Latency 1024 samples before and after (0 without Spectral).
- app6-3, above 3 kHz at the switch, dBFS (150 Hz sine): TONE off -11.8 / -86.8, DYNAMICS on -23.8 / -88.2, off -25.6 / -92.5, TAME on -22.7 / -91.3, AIR on -23.5 / -93.8, COLOR on -42.3 / -92.5, SPACE on -54.7 / -93.8, off -51.6 / -92.5.
  On the voice the jump was up to 55 dB over the voice's own (AIR on, DYNAMICS on); now under it in all 12 cases.
- app6-8, the same: EQ band off -27.7 / -126.6, on -65.3 / -130.2; G-Bus IN on -35.0 / -91.4, off -39.4 / -91.4 (the steady value).
- app6-7, above 3 kHz against the sine, dB: The Monster In / Out -50 -50 / -62 -65, U73b -49 -48 / -75 -69, FG-2A -53 / -69, Custom Opto -51 / -71, FG-116 -51 -51 / -73 -88, Modern -50 -50 / -81 -82, Vintage -51 -51 / -63 -67, FG-401 -50 / -95, FG-Stress -42 -47 / -57 -55,
  VCC Channel / MixBuss Input -50 -50 / -102 -98. What is left in the compressors is their other fitted values, which move with the knob. Sampler Volume, 24 dB in 1 s: -33.2 / -75.4 dBFS; a jump of 12 dB: largest step -16.7 / -30.8 (the sine's own).
- app6-1, engine, last 0.5 s, dB (without a plug-in -24.8): EQ -30.8 / -24.6, Verb -30.8 / -25.5, Remix FX -30.8 / -30.6 (its context has the low-pass on), Transient -30.8 / -24.5; render, live and after Stop alike. Alone, NaN / Inf / 1e30 at 44.1, 48, 96 kHz: no bad sample,
  the last 0.5 s as loud as without the bad one (EQ, Verb, Remix FX, Transient, Max Voice at 50 %).
- app6-4: 11 plug-ins and the rack: Undo on A goes to B with its knob, the second Undo takes the knob back, Redo twice is A, the same state. app6-5: 0 - 7 bands, add, Undo, save, open: the number stays. "Band 6 On + Gain" by hand: silent before and after opening.
- app6-6: 0.1.181 -7.2 dBFS (his number); 0.1.182 and now -29.0 (the sine's own step -30.8).
- app6-9: last 0.5 s after the preset -240 / -18.4 dB; Verb's echo 900 ms / 0.9 / 9 / off -> 250 / 0.3 / 0 / on. app6-10: a slot off at +3 dB: out -20.4 / -17.4 dB without a mark, -20.4 / -20.4 with one.
- app6-11: 11 of 11 plug-ins: the name goes back with Undo and comes again with Redo; presets 2, 5, Undo: index 5 / 2. app6-12: EQ with 2 bands 169 / 15 sliders, a third 22, Undo 15.
- maxdsp_tests: all 161 cases passed, 4 new (test_maxvoice, test_gbus, test_compmodel). Syntax check of the app and of the engine: clean.

## Good to know
- A / B empties Redo, as every step does. In the plug-in's window and with Cmd-Z it is one more step on the way back.
- A rack made or changed between the fix of 24 December and the mark of 26 December has no mark either: a slot that is off with OUT GAIN not at 0 gets its gain again, though it was mixed without it. It cannot be told from an older one.
- At Mix 0 % a new Max Voice has the all-passes' phase (the level is flat): mixed with a dry copy on another track it does not cancel.
- Only the voice's two crossovers are matched. The learnt tone curve, the shelves and the side's "mono below" filter turn the phase a little; a Max Voice that has learnt a song was not measured.
- Not in the report and not changed: the EQ modules' band gains of the rack (FG-S, FG-N, FG-A, CS-EQ, AirEQ) still step in automation, -50 to -76 dB in the same test.
- Not tried: the windows by mouse, a Mac, Max Voice's CPU load with the extra filters (three second-order sections per channel).
