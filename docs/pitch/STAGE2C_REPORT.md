# Max Studio Pitch — stage 2c report: MaxF0, our own pitch model

## What it is
- `mspitch_ml` / `HarmonicNet`: a tiny network (2177 parameters) trained by us, on our synthetic voices, with our
  own trainer (`tools/mspitch_train`, C++; PyTorch could not be installed: the package servers are closed to this
  workspace). No outside model or weights.
- Input: a log-frequency spectrum (60 bins per octave = 20 cents, C1–8.4 kHz, each frame's peak = 0 dB, 80 dB
  range). For every candidate pitch (55–1600 Hz) the spectrum is read at 0.5, 1, 1.5, 2, 2.5, 3, 4, 5, 6, 8 x the
  candidate, ±2 bins (50 numbers); one shared MLP 50→32→16→1 scores it; a softmax over the candidates is the
  pitch posterior; the pitch = the posterior-weighted mean around the best bin; a Viterbi pass keeps the track
  smooth. Voicing stays pYIN's.
- Training data: 220 song-like phrase scores (`mspitch_synth`), varied: transposed (55–1600 Hz), formants
  x0.75–1.35, vowels a / e / i / o (u kept out for testing), spectral tilt, 6–40 harmonics, white noise 0–40 dB
  SNR, breaths, "s" / "sh", random rooms (reverb). 199 034 frames from 3 419 s. 25 minutes on 2 cores; the epoch
  with the fewest held-out gross errors (then the finest median) is kept: epoch 157 of 161.
- ONNX: the same network exports as an ONNX graph (Gemm / Relu, opset 13: `mspitch/models/maxf0-s.onnx`);
  ONNX Runtime 1.20.1 gives the same scores as our C++ (largest difference 9.2e-5, `tools/mspitch_onnx_check`).
  In the app the C++ forward pass runs the same weights (built into the program, `ml/src/MaxF0Weights.cpp`): for
  a model this small an ONNX session adds nothing; ONNX Runtime + CoreML stays the path for bigger models.

## Measured (`mspitch_train eval`, server, one core)
Pitch accuracy on frames that the truth and pYIN both call voiced (the pitch choice; voicing is pYIN's in all
three). "Unseen" sets = seeds never trained on, vowel "u" never trained on. All synthetic: real voices not measured
yet (the user is sending recordings; they come next).

stage-1 test voices (clean)

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 7226 | 0.28 | 3.95 | 0.01% | 0.00% | 99.2% |
| MaxF0 (model) | 7226 | 0.71 | 2.40 | 0.00% | 0.00% | 99.6% |
| hybrid | 7226 | 0.28 | 3.95 | 0.01% | 0.00% | 99.2% |

unseen phrases, vowel u, varied (seeds 9001-9012)

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 29651 | 1.21 | 13.32 | 0.58% | 0.23% | 92.6% |
| MaxF0 (model) | 29651 | 0.99 | 5.90 | 0.13% | 0.00% | 98.2% |
| hybrid | 29651 | 1.20 | 12.73 | 0.22% | 0.00% | 92.9% |

unseen phrases, white noise 10 dB SNR

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 14424 | 1.42 | 6.47 | 0.17% | 0.01% | 98.1% |
| MaxF0 (model) | 14424 | 0.92 | 3.25 | 0.08% | 0.00% | 99.3% |
| hybrid | 14424 | 1.42 | 6.43 | 0.08% | 0.00% | 98.2% |

unseen phrases, white noise 5 dB SNR

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 14293 | 3.26 | 14.92 | 0.29% | 0.05% | 87.8% |
| MaxF0 (model) | 14293 | 1.10 | 3.98 | 0.10% | 0.00% | 99.3% |
| hybrid | 14293 | 3.25 | 14.82 | 0.13% | 0.00% | 88.0% |

unseen phrases, white noise 0 dB SNR

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 0 | 0.00 | 0.00 | 0.00% | 0.00% | 0.0% |
| MaxF0 (model) | 0 | 0.00 | 0.00 | 0.00% | 0.00% | 0.0% |
| hybrid | 0 | 0.00 | 0.00 | 0.00% | 0.00% | 0.0% |

unseen phrases, reverb (RT60 0.8 s, wet 0.4)

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 15567 | 1.12 | 10.03 | 0.80% | 0.40% | 95.0% |
| MaxF0 (model) | 15567 | 1.39 | 8.25 | 0.50% | 0.00% | 97.0% |
| hybrid | 15567 | 1.11 | 9.75 | 0.50% | 0.00% | 95.3% |

unseen phrases, low voice (transposed -1500 c), few harmonics (8)

| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |
|---|---|---|---|---|---|---|
| pYIN | 13809 | 0.01 | 13.69 | 0.39% | 0.01% | 91.8% |
| MaxF0 (model) | 13809 | 1.24 | 5.08 | 0.18% | 0.00% | 98.5% |
| hybrid | 13809 | 0.01 | 13.66 | 0.28% | 0.00% | 91.8% |

speed (one core + the trainer's threads off): pYIN 60x real time, MaxF0 on top of it 17x real time

In the app MaxF0 chooses the pitch ("model" rows): fewer gross and octave errors than pYIN in every set, p95
better in every set (2.4–8.3 c vs 4.0–14.9 c), median a little coarser on clean voices (0.71 vs 0.28 c) and with
reverb (1.39 vs 1.12 c). Pitch detection can be switched back to "pYIN only" (click the status line in the Pitch
tab). MaxF0 makes the analysis slower: 17x real time on top of pYIN's 60x (a 3-minute song: about 14 s).

### Voicing assist: tried, measured, left off
Letting the model call frames voiced that pYIN leaves unvoiced (when it is sure of a pitch) found the voice at
0 dB SNR, but called far too much voiced elsewhere (silence / breath / sibilants / reverb tails):

| set | tracker | recall | false alarm | assisted frames | their median c | their gross >50 c |
|---|---|---|---|---|---|---|
| stage-1 test voices (clean) | pYIN | 100.0% | 4.93% | 0 | 0.00 | 0.0% |
| stage-1 test voices (clean) | assist 0.5 | 100.0% | 35.79% | 2 | 2.66 | 0.0% |
| stage-1 test voices (clean) | assist 0.6 | 100.0% | 28.25% | 2 | 2.66 | 0.0% |
| stage-1 test voices (clean) | assist 0.7 | 100.0% | 22.07% | 2 | 2.66 | 0.0% |
| stage-1 test voices (clean) | assist 0.8 | 100.0% | 17.41% | 2 | 2.66 | 0.0% |
| unseen phrases, vowel u, varied (seeds 9001-9012) | pYIN | 97.1% | 4.86% | 0 | 0.00 | 0.0% |
| unseen phrases, vowel u, varied (seeds 9001-9012) | assist 0.5 | 99.9% | 56.19% | 847 | 2.47 | 1.3% |
| unseen phrases, vowel u, varied (seeds 9001-9012) | assist 0.6 | 99.9% | 43.86% | 833 | 2.44 | 1.1% |
| unseen phrases, vowel u, varied (seeds 9001-9012) | assist 0.7 | 99.8% | 34.10% | 821 | 2.38 | 0.9% |
| unseen phrases, vowel u, varied (seeds 9001-9012) | assist 0.8 | 99.8% | 24.60% | 811 | 2.30 | 0.6% |
| unseen phrases, white noise 10 dB SNR | pYIN | 99.9% | 0.41% | 0 | 0.00 | 0.0% |
| unseen phrases, white noise 10 dB SNR | assist 0.5 | 100.0% | 50.87% | 8 | 8.25 | 0.0% |
| unseen phrases, white noise 10 dB SNR | assist 0.6 | 100.0% | 38.30% | 8 | 8.25 | 0.0% |
| unseen phrases, white noise 10 dB SNR | assist 0.7 | 100.0% | 26.17% | 8 | 8.25 | 0.0% |
| unseen phrases, white noise 10 dB SNR | assist 0.8 | 100.0% | 16.15% | 8 | 8.25 | 0.0% |
| unseen phrases, white noise 5 dB SNR | pYIN | 99.0% | 0.00% | 0 | 0.00 | 0.0% |
| unseen phrases, white noise 5 dB SNR | assist 0.5 | 100.0% | 49.23% | 136 | 4.63 | 0.7% |
| unseen phrases, white noise 5 dB SNR | assist 0.6 | 100.0% | 35.71% | 132 | 4.53 | 0.0% |
| unseen phrases, white noise 5 dB SNR | assist 0.7 | 99.9% | 24.33% | 130 | 4.04 | 0.0% |
| unseen phrases, white noise 5 dB SNR | assist 0.8 | 99.9% | 14.55% | 124 | 4.02 | 0.0% |
| unseen phrases, white noise 0 dB SNR | pYIN | 0.0% | 0.00% | 0 | 0.00 | 0.0% |
| unseen phrases, white noise 0 dB SNR | assist 0.5 | 99.8% | 48.93% | 14406 | 1.54 | 0.1% |
| unseen phrases, white noise 0 dB SNR | assist 0.6 | 99.7% | 35.74% | 14392 | 1.54 | 0.1% |
| unseen phrases, white noise 0 dB SNR | assist 0.7 | 99.5% | 23.41% | 14363 | 1.53 | 0.0% |
| unseen phrases, white noise 0 dB SNR | assist 0.8 | 99.2% | 13.80% | 14311 | 1.53 | 0.0% |
| unseen phrases, reverb (RT60 0.8 s, wet 0.4) | pYIN | 100.0% | 28.40% | 0 | 0.00 | 0.0% |
| unseen phrases, reverb (RT60 0.8 s, wet 0.4) | assist 0.5 | 100.0% | 88.05% | 5 | 0.98 | 0.0% |
| unseen phrases, reverb (RT60 0.8 s, wet 0.4) | assist 0.6 | 100.0% | 84.18% | 5 | 0.98 | 0.0% |
| unseen phrases, reverb (RT60 0.8 s, wet 0.4) | assist 0.7 | 100.0% | 80.03% | 3 | 0.37 | 0.0% |
| unseen phrases, reverb (RT60 0.8 s, wet 0.4) | assist 0.8 | 100.0% | 75.35% | 3 | 0.37 | 0.0% |
| unseen phrases, low voice (transposed -1500 c), few harmonics (8) | pYIN | 98.5% | 0.59% | 0 | 0.00 | 0.0% |
| unseen phrases, low voice (transposed -1500 c), few harmonics (8) | assist 0.5 | 99.6% | 47.62% | 148 | 7.73 | 6.1% |
| unseen phrases, low voice (transposed -1500 c), few harmonics (8) | assist 0.6 | 99.5% | 33.92% | 135 | 7.47 | 3.0% |
| unseen phrases, low voice (transposed -1500 c), few harmonics (8) | assist 0.7 | 99.3% | 22.63% | 119 | 7.03 | 3.4% |
| unseen phrases, low voice (transposed -1500 c), few harmonics (8) | assist 0.8 | 99.3% | 13.23% | 108 | 7.03 | 3.7% |

So the assist stays off (threshold 0); a separate voicing model is a later step (TZ 15.3 #2).

## How to run
- `cmake -S mspitch -B /tmp/mspb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/mspb`
- train: `/tmp/mspb/mspitch_train train mspitch/models/maxf0-s.json 25 220`; table: `... eval mspitch/models/maxf0-s.json`
- into the program: `... builtin mspitch/models/maxf0-s.json mspitch/ml/src/MaxF0Weights.cpp 0`
- ONNX check: `/tmp/mspb/mspitch_onnx_check mspitch/models/maxf0-s.json mspitch/models/maxf0-s.onnx`
