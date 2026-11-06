# Max Studio Pitch — stage 1 report

Stage 1 = module skeleton, import / playback (Max Studio's own), synthetic test signals, pYIN F0 + voicing with
measured errors, the Pitch canvas, the microtonal scale model.

## How the numbers were measured
- Signals: `mspitch::TestScores` (synthetic singing: a harmonic tone with a vowel-like envelope), 44.1 kHz, ground
  truth every 5 ms (`mspitch_synth` writes them as WAV + JSON).
- Tracker: `mspitch::PYin`, hop 5 ms, integration window 23.2 ms, 55–1760 Hz.
- Errors: |estimate − truth| in cents on the frames both call voiced (`mspitch::evaluate`). RPA50 / RPA10 = share of
  truth-voiced frames within 50 / 10 cents. "steady" leaves out ±30 ms around onsets, offsets and note changes.
- Speed: wall time of `PYin::analyse` on one core of the build server (Intel Xeon 2.1 GHz). The Mac is measured
  separately (`mspitch_bench`).
- Command: `mspitch_bench` (the same table is printed by `mspitch_tests`).

## Results (server, 2026-11-07)
pYIN (mspitch), hop 5.0 ms, window 23.2 ms, 44100 Hz

| signal | median c | p95 c | mean c | max c | RPA50 | RPA10 | steady median c | steady p95 c | steady RPA10 | octave err | voicing recall | false alarm |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| stable-microtonal | 0.07 | 0.36 | 0.11 | 0.7 | 100.0% | 100.0% | 0.06 | 0.36 | 100.0% | 0.00% | 100.0% | 0.00% |
| low-male | 0.01 | 0.23 | 0.05 | 9.8 | 99.7% | 99.7% | 0.01 | 0.02 | 100.0% | 0.00% | 99.7% | 0.00% |
| high | 0.67 | 1.33 | 0.75 | 1.8 | 100.0% | 100.0% | 0.65 | 1.33 | 100.0% | 0.00% | 100.0% | 0.00% |
| vibrato | 1.51 | 5.61 | 2.00 | 14.2 | 100.0% | 99.9% | 1.54 | 5.60 | 100.0% | 0.00% | 100.0% | 0.00% |
| portamento | 0.13 | 6.69 | 1.17 | 21.2 | 100.0% | 97.7% | 0.12 | 6.35 | 97.9% | 0.00% | 100.0% | 0.00% |
| melisma | 0.27 | 23.49 | 3.40 | 56.2 | 99.7% | 89.4% | 0.27 | 0.40 | 100.0% | 0.00% | 100.0% | 0.00% |
| noise-snr20 | 0.14 | 0.51 | 0.18 | 1.3 | 100.0% | 100.0% | 0.13 | 0.48 | 100.0% | 0.00% | 100.0% | 0.00% |
| noise-snr10 | 0.66 | 2.56 | 0.92 | 19.7 | 100.0% | 99.9% | 0.63 | 2.31 | 100.0% | 0.00% | 100.0% | 0.00% |

speed: 45.4 s of audio in 0.709 s = 64x real time (one core)

## Known limits
- Synthetic voices only. Real singing (breath, roughness, reverb, consonants) will score worse: a set of real,
  consented recordings with hand-checked F0 is needed to measure that (TZ 15.11, item 2).
- Melisma p95 is large (23 c) because notes of 90–140 ms leave many frames inside transitions; steady parts stay under
  half a cent. Fast transitions need a shorter window or a neural F0 model (stage 2 comparison).
- Voicing is decided from the YIN candidates + periodicity + energy; consonants / breath are not yet a separate
  class (stage 2: the small voicing classifier, TZ 15.3 row 2).
- Note split: a rule-based preview (`mspitch::splitNotes`: a curve smoothed over 160 ms so vibrato stays inside a note,
  boundaries moved to the half-way crossing, slides joined to the note they lead into). Checked on the synthetic sets
  (held notes, vibrato, legato slides: right count, centres within 2 c / 8 c), boundary error in ms not measured yet.
  It only draws the blobs; editing uses the stage-2 segmentation.

## Next (stage 2 proposal)
1. Note segmentation (rules first: stable pitch runs, onset from energy + pitch jumps; then the small 1D-CNN/BiGRU on
   F0 + voicing + energy features) with onset F1 / boundary error in ms on synthetic + real data.
2. A neural F0 model of our own (small CNN on frames), trained on synthetic + augmented data; compared with pYIN on
   the same set (cent error, low register, vibrato, speed) through ONNX Runtime + CoreML.
3. Note blobs, the F1–F12 tools (Pitch, Drift, Vibrato first), the inspector, undo / redo, A/B.
4. Pitch shift paths A and B, the first blind listening test.
