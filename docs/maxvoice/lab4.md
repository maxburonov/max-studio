# Instinct — Plugin Lab runs 3 and 4 (2026-11-16)

Run 4a (`Instinct 4 test`): default / default_again / driven / driven_hard, Vocal 1, 2, 6, 11 (+ `voice.wav`), learns on,
"+ modules one at a time", "+ test signals through the learnt chain"; 3 h 15 min, repeat check −300 dB.
Run 4b (`Instinct 4b test`): 93 settings, every step of Delay / Reverb / Smooth / De-ess / Width / Saturation knobs, learns on;
4 h 9 min, repeat check −300 dB. Run 3: 19 vocals, learns on (the values the plug-in sets per voice).
Scripts: `maxdsp/tools/maxvoice/lab4/`. Latency 10465 samples (the renders are compared at the same offset).

## What each module does alone (Vocal 1, after listening; each module alone vs all modules off) — `mods.py`, `h.py`
| module | level | what it does | linear? (residual of the best fixed EQ) |
|---|---|---|---|
| all off | +1.5 dB vs input | input trim + the parts without an on/off switch (Match EQ, I/O): +3…+6 dB above 1 kHz | −16 dB (not a fixed EQ) |
| EQ | 0 | steep low cut + bell −2.8 dB at the learnt 6.8 kHz | −34 dB (linear) |
| Compress | +1.9 dB | crest −1.5 dB; +6 dB up below −36 dBFS, +1.7 dB at −18…−12 (upward + downward), tilt +3 dB at the ends | −17 dB |
| Smooth | 0 | resonance cuts, −0.9 dB at 300 Hz on this voice | −31 dB |
| Excite | 0 | ±0.6 dB tilt, crest +0.4 dB: saturation | −27 dB |
| Width | 0 | side added at −33 dB under the voice, high-passed under ~250 Hz (Focus 250), delayed ≈ 33 ms, detuned (correlation 0.13) | mid unchanged (−33 dB) |
| Delay / Reverb | 0 | side −24 dB | — |
| Gate, De-ess, Air, Tune, FX | no effect alone on this voice (Gate / Tune / FX were off after listening; Air and De-ess show nothing alone) | | |

## What the chain sets after listening — 19 voices of run 3 (`rules.py` … `rules4.py`)
| value | rule found (ours, fitted) | error |
|---|---|---|
| Input | −21.2 dB − loudness (BS.1770) of the first 8 s | 1.0 dB rms, max 3.3 (whole 30 s: 1.8 dB) |
| EQ Low Cut | min (140 Hz, 0.785 × 10th percentile of the sung pitch) | 2.5 Hz rms, max 8.6 (correlation 0.99) |
| EQ Bell 2 | always dynamic, Q 3, range −3 dB; frequency on a 1/6-octave grid 2715…8621 Hz | rule not found: best spectral pick 11 / 19 |
| others | Bell 1 320…1362 Hz, Low Shelf 151…316, High Shelf 7…13.8 kHz, De-ess 15…30, Compress Release 77…150 ms | not fitted yet |

## EQ module — ours: `maxdsp::VoiceEq` (`VoiceLearn.h`)
Low cut = two 4th-order Butterworth high-passes (8th order) at 0.9515 × the low-cut value; bell −2.8 dB, Q × 1.213, static.
Null under the reference's EQ-alone render (input = its all-off render, method: `val.py`, 2 s in to 1 s before the end):

| voice | ours | doing nothing |
|---|---|---|
| Vocal 1 (fitted on) | **−35.4 dB** | +2.6 dB |
| Vocal 2 | **−34.5 dB** | +4.0 dB |
| Vocal 6 | **−27.1 dB** | +2.1 dB |
Same numbers from the C++ class (`ve.cpp`). Tests: `tests/test_voicelearn.cpp` (2 cases, 11 checks).
Left: the bell is dynamic in the reference (Vocal 6 is where it moves most).

## Compress module — CompModel fit (`cfit.py`, `cfit3.py`)
Fitted on Vocal 1 alone: −22.9 dB (doing nothing −12.6), Vocal 2 −21.7 (−11.6) — but Vocal 6 −2.6 (doing nothing −5.6):
Vocal 6 is compressed much harder at the same level (−2.5 dB at −18…−12 dBFS where Vocal 1 gets +1.7 dB), so the
reference's compressor depends on something it learnt from the voice (not only on the level). Joint fit on 1 / 2 / 6:
see below.
