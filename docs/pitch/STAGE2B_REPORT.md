# Max Studio Pitch — stage 2b report

Stage 2b = the pitch shifter, path B (PSOLA with the spectral envelope kept), sibilant detection / protection / level
(F8), its measurements, the per-clip render cache, Original / Edited (A/B) in the Pitch tab, F5 Formant and F6 Gain.
Asked during the stage (2026-11-07): strong sibilant control (TZ FR-4.10) and a natural voice under extreme changes.

## Path B: how it works (`mspitch::PsolaShifter`, `mspitch_dsp`, standard C++20, no JUCE)
- TD-PSOLA (time-domain pitch-synchronous overlap-add; Moulines & Charpentier 1990, a published method).
- Pitch marks: one per period where the analysis says voiced, on the peak of a zero-phase 1.2 kHz low-passed copy,
  searched ±30% of a period around the predicted next pulse, refined between samples (a parabola through the peak);
  the polarity per voiced segment from the skew. Unvoiced and protected (sibilant) parts get a mark every 5 ms.
- Grains: Hann halves as long as the neighbouring mark distances, read at the (fractional) analysis mark, placed one
  new period apart; the new period comes from the analysed F0 (smooth), not from the mark distances. Overlap-add,
  normalised by the window sum. Where nothing changes the grains read the input at the output time and sit on the
  marks, so they sum back to the input exactly (tested: bit for bit with no change; with only a -6 dB gain the render
  vs the input x gain = 143 dB SNR).
- Lowering: grains x ratio^0.5 shorter (measured: full-length grains kept the old period on part of the notes an
  octave down).
- Level: overlap-add changes loudness with the grain density; where moved grains reach, the 20 ms RMS is brought back
  to the input's (smoothed 3 ms both ways); everywhere else the gain is exactly 1, so nothing unmoved changes.
- Formant shift: per grain, the envelope through the harmonic peaks is moved by 2^(formant/1200), the harmonics stay.
- Several channels: the marks come from the mono mix, every channel uses the same marks (they stay in phase).
- Sub-sample marks + F0-based periods (added after the first measurements) cut the pitch error several times and
  brought the harmonics-to-noise ratio of the render back near the input's (before: a stable note 31.9 -> 23-24 dB
  at every shift, i.e. rougher; after: 24-31 dB).

## Measured: pitch, level, formants, naturalness
Signals: the synthetic voices of stage 1 (44.1 kHz). Every voiced frame is moved by the same interval; the render is
analysed again with pYIN (40–2600 Hz); error = |render − (input + shift)| on frames voiced in both, ±30 ms from
voicing edges left out. Level = RMS of voiced frames, render − input. Formant error = RMS (dB) of the harmonic
amplitudes (to 4 kHz, only where the synthetic voice has harmonics) against the voice's true envelope, each frame's
mean removed; "input" = the measuring floor, "resampled" = the same interval by plain resampling (formants move with
the pitch). HNR = harmonics-to-noise ratio (autocorrelation at one period, 40 ms, steady voiced frames, max 40 dB):
a render near the input's HNR keeps the breath / noise of the voice; much higher = buzzy, much lower = rough.
Shifts whose result is outside 45–2400 Hz are left out (pYIN cannot measure them). Command: `mspitch_bench`.

| signal | shift c | median c | p95 c | level dB | voiced kept | formant err dB: input / PSOLA / resampled | HNR dB: input / PSOLA |
|---|---|---|---|---|---|---|---|
| stable-microtonal | -2400 | 0.02 | 0.09 | +0.53 | 96.5% | 0.46 / 2.31 / 8.17 | 31.9 / 28.4 |
| stable-microtonal | -1900 | 0.03 | 0.11 | +0.19 | 98.0% | 0.46 / 2.20 / 7.38 | 31.9 / 27.7 |
| stable-microtonal | -1200 | 0.04 | 0.19 | +0.08 | 98.3% | 0.46 / 1.92 / 5.52 | 31.9 / 31.3 |
| stable-microtonal | -700 | 0.06 | 0.24 | +0.04 | 99.6% | 0.46 / 2.38 / 4.36 | 31.9 / 28.4 |
| stable-microtonal | -300 | 0.07 | 0.35 | +0.02 | 99.7% | 0.46 / 1.93 / 2.98 | 31.9 / 29.7 |
| stable-microtonal | +300 | 0.11 | 0.22 | +0.00 | 99.9% | 0.46 / 1.97 / 3.10 | 31.9 / 26.6 |
| stable-microtonal | +700 | 0.10 | 0.64 | +0.00 | 99.9% | 0.46 / 2.17 / 4.69 | 31.9 / 27.5 |
| stable-microtonal | +1200 | 0.22 | 0.47 | -0.00 | 100.0% | 0.46 / 0.36 / 5.83 | 31.9 / 26.5 |
| stable-microtonal | +1900 | 0.38 | 1.57 | -0.00 | 99.9% | 0.46 / 0.35 / 7.12 | 31.9 / 25.3 |
| stable-microtonal | +2400 | 0.64 | 3.37 | -0.94 | 99.9% | 0.46 / 0.27 / 7.49 | 31.9 / 24.4 |
| low-male | -700 | 0.01 | 0.04 | +0.36 | 99.1% | 0.43 / 1.02 / 5.29 | 33.9 / 29.7 |
| low-male | -300 | 0.02 | 0.05 | +0.21 | 99.1% | 0.43 / 0.74 / 2.91 | 33.9 / 32.6 |
| low-male | +300 | 0.01 | 0.06 | +0.00 | 99.5% | 0.43 / 0.76 / 3.04 | 33.9 / 30.4 |
| low-male | +700 | 0.02 | 0.06 | -0.02 | 99.8% | 0.43 / 0.63 / 5.29 | 33.9 / 30.3 |
| low-male | +1200 | 0.03 | 0.12 | -0.05 | 99.6% | 0.43 / 0.45 / 7.60 | 33.9 / 32.7 |
| low-male | +1900 | 0.06 | 0.16 | -0.05 | 99.7% | 0.43 / 0.38 / 7.34 | 33.9 / 32.6 |
| low-male | +2400 | 0.11 | 0.39 | -0.07 | 99.8% | 0.43 / 0.44 / 5.57 | 33.9 / 33.2 |
| high | -2400 | 0.11 | 0.26 | +0.13 | 97.9% | 0.44 / 3.03 / 8.14 | 27.6 / 25.2 |
| high | -1900 | 0.10 | 0.31 | +0.06 | 99.0% | 0.44 / 2.91 / 7.88 | 27.6 / 27.5 |
| high | -1200 | 0.30 | 0.55 | +0.01 | 100.0% | 0.44 / 2.73 / 6.09 | 27.6 / 24.9 |
| high | -700 | 0.25 | 0.64 | +0.00 | 100.0% | 0.44 / 2.38 / 4.57 | 27.6 / 26.9 |
| high | -300 | 0.23 | 0.51 | -0.00 | 100.0% | 0.44 / 2.48 / 3.48 | 27.6 / 29.4 |
| high | +300 | 0.56 | 1.29 | -0.04 | 100.0% | 0.44 / 2.85 / 3.45 | 27.6 / 31.6 |
| high | +700 | 0.70 | 1.65 | -0.03 | 100.0% | 0.44 / 2.06 / 4.29 | 27.6 / 25.6 |
| high | +1200 | 0.93 | 3.72 | -0.29 | 100.0% | 0.44 / 0.27 / 5.22 | 27.6 / 22.7 |
| vibrato | -2400 | 1.49 | 9.89 | +0.42 | 98.5% | 0.53 / 2.51 / 8.12 | 17.5 / 8.8 |
| vibrato | -1900 | 1.34 | 6.73 | +0.06 | 99.2% | 0.53 / 2.48 / 7.41 | 17.5 / 10.7 |
| vibrato | -1200 | 1.12 | 4.80 | +0.05 | 99.3% | 0.53 / 2.05 / 5.50 | 17.5 / 13.4 |
| vibrato | -700 | 1.06 | 3.81 | +0.02 | 99.7% | 0.53 / 1.59 / 4.79 | 17.5 / 15.4 |
| vibrato | -300 | 0.91 | 3.96 | +0.02 | 99.8% | 0.53 / 1.57 / 2.58 | 17.5 / 16.9 |
| vibrato | +300 | 0.96 | 3.87 | +0.01 | 99.9% | 0.53 / 1.51 / 2.97 | 17.5 / 18.3 |
| vibrato | +700 | 0.90 | 3.88 | -0.01 | 100.0% | 0.53 / 1.20 / 4.57 | 17.5 / 19.7 |
| vibrato | +1200 | 0.89 | 4.01 | -0.00 | 100.0% | 0.53 / 0.52 / 6.80 | 17.5 / 22.4 |
| vibrato | +1900 | 1.03 | 4.29 | -0.01 | 100.0% | 0.53 / 0.46 / 6.52 | 17.5 / 20.9 |
| vibrato | +2400 | 1.43 | 4.18 | -0.75 | 100.0% | 0.53 / 0.38 / 0.00 | 17.5 / 19.6 |
| noise-snr20 | -2400 | 0.22 | 1.34 | +0.50 | 96.8% | 0.48 / 2.45 / 8.16 | 19.5 / 19.8 |
| noise-snr20 | -1900 | 0.24 | 1.63 | +0.18 | 97.6% | 0.48 / 2.30 / 7.38 | 19.5 / 19.2 |
| noise-snr20 | -1200 | 0.24 | 1.40 | +0.06 | 98.6% | 0.48 / 1.98 / 5.52 | 19.5 / 19.5 |
| noise-snr20 | -700 | 0.25 | 1.42 | +0.06 | 99.0% | 0.48 / 2.01 / 4.36 | 19.5 / 18.5 |
| noise-snr20 | -300 | 0.26 | 1.58 | +0.03 | 99.3% | 0.48 / 1.94 / 2.98 | 19.5 / 18.8 |
| noise-snr20 | +300 | 0.27 | 1.42 | +0.00 | 99.6% | 0.48 / 1.84 / 3.10 | 19.5 / 19.6 |
| noise-snr20 | +700 | 0.31 | 1.39 | -0.02 | 99.7% | 0.48 / 2.01 / 4.70 | 19.5 / 19.9 |
| noise-snr20 | +1200 | 0.59 | 1.56 | -0.02 | 99.8% | 0.48 / 0.40 / 5.84 | 19.5 / 20.9 |
| noise-snr20 | +1900 | 0.81 | 2.39 | -0.03 | 99.9% | 0.48 / 0.43 / 7.13 | 19.5 / 19.7 |
| noise-snr20 | +2400 | 1.38 | 4.57 | -0.88 | 99.8% | 0.48 / 0.30 / 7.61 | 19.5 / 18.0 |
| noise-snr10 | -2400 | 0.75 | 2.26 | +0.45 | 97.2% | 0.65 / 2.66 / 8.18 | 9.9 / 11.6 |
| noise-snr10 | -1900 | 0.75 | 2.23 | +0.14 | 98.3% | 0.65 / 2.42 / 7.41 | 9.9 / 11.0 |
| noise-snr10 | -1200 | 0.85 | 2.48 | +0.05 | 99.1% | 0.65 / 2.05 / 5.56 | 9.9 / 10.3 |
| noise-snr10 | -700 | 0.85 | 2.70 | +0.05 | 99.1% | 0.65 / 1.82 / 4.38 | 9.9 / 9.8 |
| noise-snr10 | -300 | 0.85 | 2.57 | +0.01 | 99.9% | 0.65 / 1.72 / 3.01 | 9.9 / 10.2 |
| noise-snr10 | +300 | 0.76 | 2.34 | -0.01 | 100.0% | 0.65 / 1.55 / 3.12 | 9.9 / 11.7 |
| noise-snr10 | +700 | 0.97 | 2.84 | -0.01 | 100.0% | 0.65 / 1.64 / 4.70 | 9.9 / 12.2 |
| noise-snr10 | +1200 | 1.45 | 3.59 | -0.02 | 100.0% | 0.65 / 0.59 / 5.84 | 9.9 / 13.6 |
| noise-snr10 | +1900 | 2.30 | 5.40 | -0.02 | 99.9% | 0.65 / 0.59 / 7.15 | 9.9 / 12.3 |
| noise-snr10 | +2400 | 3.77 | 8.52 | -0.35 | 99.7% | 0.65 / 0.54 / 14.09 | 9.9 / 11.1 |

PSOLA speed: 356.9 s of audio in 1.343 s = 266x real time (one core)

What the table says: pitch lands within 0.01–3.8 c (median) at every interval up to two octaves; the level within
±1.0 dB; the formants stay much closer to the voice than resampling (0.3–3.1 dB vs 2.9–14 dB; one resampled cell
reads 0.00 because too few harmonics were left below 4 kHz to measure). Naturalness limits
seen: lowering a voice with deep vibrato by 1900–2400 c drops its HNR from 17.5 to 9–11 dB (rougher; part of this is
the measure itself, a longer period sees more vibrato change per lag); a noisy voice raised 1200+ c gets 2–4 dB
more periodic (the noise starts to repeat with the grains). Path A (WORLD type, separate aperiodicity) is the answer
to try for both in the A/B test.

Formant shift (stable voice, pitch unchanged): spectral centroid 300 Hz–4 kHz x1.014 / x1.078 / x1.230 for
+300 / +700 / +1200 c and x0.972 / x0.926 / x0.891 for −300 / −700 / −1200 c (exact: x1.19 / x1.50 / x2.0). The right
way and more for more, but only part of the way on this voice (its formants are narrower than the harmonic spacing,
so the envelope between harmonics is not known). To be compared with path A.

A whole edit (`phrases(1)`: Correct Pitch 100% + one note +500 c, transitions as in 2a): render vs the edited curve
median 0.51 c, p95 3.04 c, level +0.002 dB, voiced kept 99.96%, largest sample step 0.4806 vs the input's 0.4812 (no
clicks).

## Sibilants (TZ FR-4.10)
- Detection (`mspitch::detectSibilants`, analysis): per F0 frame, energy above 2 kHz vs below, per Hz of band
  (white noise / breath ≈ 0 dB, a sibilant ≥ 8 dB), level ≥ −55 dBFS, pYIN voicing probability ≤ 0.6; frames joined
  (15 ms gaps bridged), segments shorter than 25 ms dropped.
- Test material: `TestScores::withSibilants(seed)` = the song-like phrases with "s" (4.5–11 kHz) / "sh" (2.2–6.5 kHz)
  band-passed noise before notes after a gap ("sa") and after the last note of a phrase ("as"), −26 .. −14 dB RMS,
  breaths and a noise floor as before; ground truth per frame.
- Protection: the renderer leaves sibilant frames (±5 ms) as they are — no pitch or formant change, even if the
  analysis called a frame voiced. SNR inside the sibilants (15 ms in from their edges, where the next note's 12 ms
  fade overlaps) with every voiced frame moved ±2400 c and formants ±1200 c: "exact" = > 150 dB (bit for bit).
- F8 Sibilant: each detected sibilant has its own level (−60 .. +24 dB), stored with the edits; measured: −9 dB asked
  = −9.0 dB in the render.
- No false sibilants in the other test material (all stage-1 sets + phrases 1–3: 0 found).

| signal | true / found | segment recall | segment precision | frame precision | frame recall | onset median ms | offset median ms | SNR in sibilants at -2400 / +2400 c (formant half) |
|---|---|---|---|---|---|---|---|---|
| sibilants-1 | 16 / 16 | 1.00 | 1.00 | 0.975 | 0.960 | 5.0 | 5.0 | exact / exact |
| sibilants-2 | 11 / 11 | 1.00 | 1.00 | 0.976 | 0.980 | 0.0 | 5.0 | 72 / exact |
| sibilants-3 | 9 / 9 | 1.00 | 1.00 | 0.980 | 0.966 | 5.0 | 5.0 | exact / exact |
| sibilants-4 | 13 / 13 | 1.00 | 1.00 | 0.979 | 0.951 | 0.0 | 5.0 | exact / exact |
| sibilants-5 | 10 / 10 | 1.00 | 1.00 | 0.984 | 0.953 | 0.0 | 5.0 | exact / exact |
| sibilants-6 | 15 / 15 | 1.00 | 1.00 | 0.986 | 0.946 | 5.0 | 5.0 | exact / exact |

## In the app
- After an edit (mouse up, slider, menu, undo / redo, scale change) the clip is rendered in the background (150 ms
  after the last change) to "Pitch Renders/<file> pitch <hash>.wav" next to the project (or in the app data folder
  for an unsaved project), 24-bit, all channels. The hash covers the original file, the analysis, the edits, the
  scale and the engine version: the same edit is never rendered twice. A 5 s clip renders in about 25 ms (server).
- The clip then plays the render; its original path is kept on the clip ("mspitchOriginal") and never changes; the
  analysis always reads the original. No edits = the clip plays the original again. A render no clip uses any more
  is deleted (renders are a cache).
- Top bar: Original | Edited switch (A/B, kept on the clip), render progress line and state ("Edited · 24 ms").
- F5 Formant (drag up / down, ±1200 c, Option = fine) and F6 Gain (±24 dB) are on; the inspector sliders too.
- F8 Sibilant: the sibilants show as small teal marks at the bottom of the canvas ("s" / "sh"); in F8 they grow and
  can be dragged up / down (that one's level; Shift = several, Cmd+A = all, double-click = 0 dB); clicking F8 again
  opens "all sibilants −3 / −6 / −9 / −12 dB / back to 0".
- Checked in the app (hook `pitchview pitchedit pitchsib pitchrender`): 4 of 4 demo sibilants found, the render is
  played, Original / Edited switch the files, lengths identical.

Not measured yet: how it sounds. That is the blind listening test (2d), on recordings made with consent.

## How to run
- Engine and tests: `cmake -S mspitch -B /tmp/mspb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/mspb && /tmp/mspb/mspitch_tests`
- Tables above: `/tmp/mspb/mspitch_bench`
