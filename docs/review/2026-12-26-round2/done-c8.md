# Fixed - part c8 (code10-8.md), branch fix-c8
7 of 7 fixed. The app was not built or run; nothing here was heard. On a Mac nothing was run.

number | state | what was changed | how to test by hand
---|---|---|---
c8-1 | fixed (new racks: sound 3) | `rackdyn::moved`: only controls away from their default count; at the default's value a knob's curve is the default itself | new rack, FG-Stress, a vocal: louder than in an old project (about +2.5 dB)
c8-2 | fixed | a hit found a little before sample 0 counts as 0 | a loop cut on the kick, Grid to Audio: the first line is on its start
c8-3 | fixed | `maxdsp/Finite.h`: Tape, Max Voice, the rack, G-Bus, A-Type, Breath take a bad sample (Inf, NaN, over 1e15) as silence; all but Breath also start again if their output went bad (A-Type had that) | not by hand
c8-4 | fixed | all bass stems are summed for the bass line, the chords and the part's name list | Max AI reads a song with an 808 and a bass track
c8-5 | fixed | melody: of two notes starting within 30 ms the longer stays | Audio to MIDI, melody, with the grid
c8-6 | fixed | at the range's edge the nearest scale note inside the range | not reachable in the app today
c8-7 | fixed | the test replaces the nothrow new / delete too | -

## c8-1: what was wrong in the app
The tester ran the module alone. The rack plug-in also sets every switch, and that takes the switches' part of the fault away. So Gate Drums in the app
did not "not gate": it gated about 18 dB too deep. Everything below is measured the way the rack opens a module (every control set).

Gain of a steady 1 kHz tone, sound 2 / sound 3 (dB):

module | -48 | -18 | -12 | -6 dBFS
---|---|---|---|---
The Monster | 11.5 / 11.7 | 6.0 / 7.9 | 0.3 / 2.2 | -5.4 / -3.5
U73b | 10.6 / 8.5 | 4.7 / 4.5 | -0.7 / -0.8 | -6.1 / -6.2
FG-2A | -1.2 / -0.3 | -6.5 / -5.1 | -11.9 / -10.1 | -17.3 / -15.1
Custom Opto | 7.1 / 6.3 | 4.0 / 3.0 | -1.2 / -2.1 | -6.6 / -7.2
FG-116 | 0.1 / 0.2 | 0.1 / 0.2 | 0.1 / 0.2 | -0.4 / -1.3
FG-116 Modern | 0.0 / 0.0 | 0.0 / 0.0 | 0.0 / 0.0 | -0.7 / -0.7
FG-116 Vintage | 0.8 / 0.7 | 0.8 / 0.6 | 0.6 / 0.3 | 0.5 / 0.3
FG-401 | 0.1 / 0.1 | 0.1 / 0.1 | 0.1 / 0.1 | 0.1 / 0.1
FG-Stress | 4.6 / 5.5 | 1.6 / 4.0 | -3.9 / -1.3 | -9.6 / -7.0
Gate Classic | -22.6 / -20.1 | 0 / 0 | 0 / 0 | 0 / 0

Bleed at -44.5 dB between drum hits: Gate Drums -78.8 / -61.0 dB, Gate Classic -55.2 / -52.9 dB.

## c8-1: against the measured data
The .inc tables hold fitted parameters, not the measured renders (those are not on the server). So there are two different errors.
- Model against the table: the default, and each of the 515 other measured settings moved alone (Mix apart), 17 level steps of 1 kHz from -48 to 0 dBFS: 0.0000 dB, except
  0.0005 dB for a repeat ("8_(2)") in FG-116 Modern, where the first fit of the two is used. On drums the residual to the fit is under -196 dB, that repeat -38.5 dB.
- Model against the measured level steps, at the default. They are kept in tools/vmrfit/fit/*_default.txt, rounded to 0.1 dB. rms (largest), dB; the gates limited at -60 dB as in the fit:

module | sound 2 | sound 3
---|---|---
FG-2A | 1.51 (2.25) | 0.35 (0.43)
Custom Opto | 0.85 (1.37) | 0.28 (0.45)
FG-116 | 0.38 (1.12) | 0.19 (0.60)
FG-116 Modern | 0.05 (0.13) | 0.05 (0.12)
FG-116 Vintage | 0.39 (0.93) | 0.22 (0.28)
FG-401 | 0.15 (0.37) | 0.15 (0.37)
FG-Stress | 1.81 (3.10) | 0.32 (0.58)
Gate Classic | 1.27 (3.25) | 0.14 (0.47)
Gate Drums | 8.16 (17.74) | 7.18 (25.75)
The Monster, U73b | no measured steps on the server | the fit files give 0.25 and 0.42 rms for the fits used

- Gate Drums' error is the fit's own (its file says 7.10): the reference closes fully on a steady tone, the model does not. On drums the fit file gives a residual of -11.0 dB.
- Moved settings against the measurement: only the fit files' own rms, median 0.08-0.48 dB for the compressors, 0.21 Gate Classic, 6.5 Gate Drums. Some single settings are fitted badly (up to 69 dB
  in FG-Stress, 21 dB in U73b, 13 dB in FG-116); that is in the tables and was not touched.
- Mix is not taken from the table (dsp-21: a real blend). Blend against the table's Mix fits: up to 7.9 dB. Those fits miss the measurement by nearly the same rms (The Monster at 25 %: 2.67 dB,
  blend against fit 2.69), which suggests that the blend is the nearer one; a null test against the renders is needed to prove it.

## Also changed in sound 3
- U73b's `def` is a median of all settings, not a fit. Its default was measured and fitted six times over (all six alike): that fit is used now. The two differ by up to 0.50 dB.
- rms time 0 means a peak detector. A knob between a peak and an rms setting jumped by up to 2.7 dB (The Monster's Output just off its default). The detector now fades between the two
  (`CompModel::Params::rmsShare`, 1 = as before). The gates' side-chain low-pass 0 = off goes through 22 kHz, not through 1 Hz.
- Several controls moved together were never measured; there the sum stays an estimate, as before.

## Saved projects
Sounds 0, 1 and 2, old code (ec0a8f5) against new: 31 rack modules x 3 sounds x 6 settings, and 33 settings of Tape, G-Bus, A-Type, Breath and Max Voice, at 48 and 44.1 kHz, stereo, 1.5 s:
1182 renders, all the same samples. A preset or chain saved with sound 2 or older keeps its sound.
maxVersion 3 is shared with c7-13 (the Sampler); the line in tracktion_PluginManager.cpp is the same as in main.
c8-2, 4, 5 and 6 are tools: they change what is made next, not what a project holds.

## Checks
- maxdsp_tests: all 156 cases passed (18 908 746 assertions); new: tests/test_code10fixes.cpp and one case in test_songread.cpp. Syntax check of the app and of the engine: clean
  (after the engine check only that version line's comment changed).
- maxvocal_tests under the address and undefined sanitizers: all 22 cases passed (23 191 assertions), no report. This is the run the tester could not finish.
- maxdsp_tests under the same sanitizers, the 44 cases of the changed parts (rack, plug-in fixes, notes, song reading, this part), without switching the new / delete check off: passed, no report.
