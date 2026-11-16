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
Joint fit on Vocal 1 / 2 / 6 (`cfit3.py`, 2 rounds): −21.9 / −23.9 / **−3.1 dB** — one CompModel cannot do both. Vocal 6's
params differ from Vocal 1's only in the EQ frequencies, Release (112 / 116), De-ess and Input (+2.6 / −3.2), so what makes
the difference is not a visible parameter (the section also has Leveler Range 4 dB / Speed 50, Threshold 0.0, Ratio 4,
Attack 15 ms). Next: the 4a `signals/` renders (levels, attrel, bursts through each voice's learnt chain) to see the
static curve and timing per voice.

## Run 4b: which knobs change the sound at all (`effect.py`: each setting's `voice.wav` against the default's)
The test signals of 4b (sweep / levels / attrel) are not learnt; `sweep.wav` (the first signal, −12 dBFS) came back
identical to the input in every setting (as in run 1) — use `sweep_-18` and later. On the learnt `voice.wav`:
- **No effect at all (bit-identical to the default):** Delay Mix, Reverb Mix, Delay Time (all 7 steps), Smooth Depth (all 5).
  Delay Mix = 100 is shown in the parameters after listening, but the sound does not change: the mixes follow the
  Intensity macro (run 2: Intensity 0…150 % moved Delay / Reverb Mix 2…10). So the wet level must be measured through
  Intensity, or from the 4a `modules/Delay.wav`, `Reverb.wav` (each alone on the learnt chain).
- **Small effects** (Delay / Reverb are at ≈ −19 dB at the default 5 %): Delay Feedback (−36 … −29 dB difference; echoes every
  ≈ 513 ms at Feedback 90), Delay Mode (Tape / Ping-pong −19 / −24 dB; Dub −58; Clean = default), Reverb Mode / Size /
  Pre-delay (≈ −19 dB each; Hall = default — every Size / Pre-delay step differs from the default by the same −19 dB, which
  looks like the whole reverb changing rather than one knob: to be checked before it is used), Reverb Decay (−46 … −28), Reverb Duck 100 (−24 dB, side −23.5), Width Delay /
  Detune (≈ −28 dB), Smooth Low / High (−29 … −76 dB), De-ess (−55 … −28 dB; +0.3 dB level at 100).
- **Saturation Tone** is a tilt: −100 → +0.8 dB at 125 Hz, −3.0 dB at 12 kHz; +100 → −1.0 / +2.7 dB; +50 → about half.
  **Saturation Type** (Tube = default): Console / Pentode / Tape −25 / −28 / −22 dB, small tone changes (≤ 0.7 dB).

## Compress module — solved (2026-11-16 23:xx, `stat.py`, `cfit4.py`)
The static curves through each voice's learnt chain (`signals/levels.wav`, 1 kHz) end on a ceiling that moves against the
learnt Input trim: Vocal 1 (trim −3.2) −11.2 dBFS, Vocal 6 (trim +2.6) −17.0 dBFS — 5.8 dB apart, the trims 5.8 dB apart.
So the trim drives the compressor and is taken back after it. Model: in + trim → CompModel → out − trim
(`voicelearn::compress (trim)`), fitted on Vocal 1 / 2 / 6 together:

| voice (Input trim) | ours | doing nothing |
|---|---|---|
| Vocal 1 (−3.2) | **−22.6 dB** | −12.6 |
| Vocal 2 (−2.9) | **−23.1 dB** | −11.6 |
| Vocal 6 (+2.6) | **−22.2 dB** (was −3.1 without the trim) | −5.6 |
| Vocal 11 (−3.5), not fitted | **−17.4 dB** | −10.8 |
EQ module on Vocal 11 (not fitted): −22.4 dB (doing nothing +1.2). Tests: 3 cases, 13 checks.
Width: in the 4b renders the side is mostly delay / reverb; the Width-alone render (4a) shows a copy ≈ 33 ms late,
−33 dB, high-passed at ~250 Hz, detuned (correlation 0.13) — a time-varying effect: a null test can only show its level
and spectrum, not cancel it.

## Without a new run (2026-11-16 23:xx) — `rev.py`, `tail.py`, `deess.py`, `sat.py`
**Which knobs the sound follows at all.** Bit-identical to the default whatever the knob is set to (runs 3 / 4b,
learnt `voice.wav`): Saturate Drive, Excite Air, Width Mix, Delay Mix, Reverb Mix, Smooth Depth, Delay Time — they follow
the Intensity macro (or the tempo), the shown value is ignored. De-ess is re-set by listening (23 on Vocal 1 whatever it was
set to; the 0…100 steps only move the whole level by −0.12…+0.33 dB, the same on sibilant and normal frames). The knobs
that do act: Compress Amount (0: −15.4 dB diff, 100: −23.6), Match Amount (0: −13.6, 100: −20.4), the Reverb / Delay
character knobs below, Width Delay / Detune, Saturation Tone / Type, Smooth Low / High. So Drive, Air, Width and the FX
levels can only be measured through Intensity (run 5: Intensity 0 / 25 / 50 / 100 / 150 % with each module alone).
Also: the first 1.2 s of every run's first signal pass through unprocessed (`sweep.wav` in every setting, the first
3 steps of `levels.wav` in run 3) — the plug-in has not started yet; those parts are left out.

**Reverb.** Every reverb setting differs from every other by the same −19 dB: the reverb is randomised per setting
(the same setting renders the same, −300 dB). So it cannot be nulled; it is matched by its decay and level, measured on
the 3 s tail after the voice (mid, 50 ms energy, slope 0.3…2.5 s):

| setting | RT60 | | setting | RT60 |
|---|---|---|---|---|
| Decay 0 / 25 / 50 / 75 / 100 | 2.3 / 2.4 / 3.6 / 5.7 / 8.3 s | | Mode Hall (default) / Lush / Plate / Room | 3.1 / 5.0 / 2.3 / 2.3 s |
| Size 0…100, Pre-delay 0…150 | 3.1–3.2 s (no change) | | Duck 0 / 50 / 100 | 2.9 / 3.2 / 3.7 s (ducked under the voice) |
| Delay Feedback 0…45 / 68 / 90 | 3.2 / 4.6 / 7.2 s (echoes every ≈ 513 ms) | | tail level 0.3 s after the voice | −19…−21 dB re the voice |
Side / mid of the tail −1.1 … −2.8 dB (wide). Size and Pre-delay show no change in decay: their effect (early
reflections, onset) is under the randomisation at the default 5 % mix.

**Width** (4a, Width alone): a copy of the voice ≈ 33 ms late, −33 dB, high-passed at ~250 Hz (Focus 250), detuned
(Detune 9 cents; correlation 0.13, 0.126 even at Detune 0 because the side also holds the FX). Time-varying: matched by
level and spectrum, not by a null.

**Saturation.** Drive does not act (above); Tone is a tilt (±3 dB at 12 kHz, +0.8 / −1.0 dB at 125 Hz); Type
Console / Pentode / Tape change the sound by −25 / −28 / −22 dB with ≤ 0.7 dB tone. The harmonics on the 1 kHz steps
(default chain): H2 −44 dB at −30 dBFS, −36 at −21, −35 at −12, −34 at −3; H3 −69 / −61 / −56 / −53 (mostly 2nd
harmonic, as in run 1).
