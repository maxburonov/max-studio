# Max Studio Pitch — engine (`mspitch/`)

The pitch editor of Max Studio: monophonic vocal editing at note level, with microtonal intonation (Uzbek maqom,
Turkish makam, Arabic maqam) treated as music, not as error. Specification: `docs/pitch/TZ.md` (section 15 wins),
working rules: `docs/pitch/PROMPT.md`, decisions: `CLAUDE.md` in the repository root.

## Modules

| target | what | depends on |
|---|---|---|
| `mspitch_core` | units (Hz ↔ cents), mono signal, WAV I/O, synthetic test signals + ground truth JSON | std C++20, nlohmann/json |
| `mspitch_analysis` | pYIN F0 + voicing (FFT difference function, beta threshold prior, HMM voicing, sparse Viterbi pitch), evaluation metrics, render quality (pitch error, level, formant error) | core, pocketfft |
| `mspitch_tuning` | microtonal scales (any cents), nearest centre, root / transpose, JSON load / save | core |
| `mspitch_edit` | non-destructive note edits (shift, Center Correction, Trajectory / drift, Ornament, formant, gain), the edited curve, Correct Pitch, JSON `mspitch-edits` | analysis, tuning |
| `mspitch_dsp` | the pitch-shift interface; path B = `PsolaShifter` (TD-PSOLA, formants kept, formant shift, level matched) | core, pocketfft |
| `mspitch_ml` | the model interface (ONNX Runtime + CoreML in stage 2) | core |
| `mspitch_tests` | Catch2 unit tests | all |
| `mspitch_synth` | writes the synthetic test signals (WAV + JSON) | core |
| `mspitch_bench` | the F0 benchmark (cent errors, speed) and the note-split table (onset F1, boundary ms) | analysis |

`core`, `analysis`, `tuning`, `edit` and `dsp` use no JUCE (they go into the V2 plugin unchanged). The editor UI is
`src/PitchEditor.h` (the "Pitch" tab of Max Studio's audio editor).

## Build and test on its own

```
cmake -S mspitch -B build-mspitch -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-mspitch
./build-mspitch/mspitch_tests          # unit tests + the F0 accuracy table
./build-mspitch/mspitch_bench          # cent errors and speed
./build-mspitch/mspitch_synth out/     # the synthetic signals as WAV + JSON (for listening / research)
```

Inside Max Studio the libraries are built with the app (`add_subdirectory(mspitch)`); the tests only with
`-DMSPITCH_TESTS=ON`.

## Third-party code (all allow commercial use)

| library | licence | where |
|---|---|---|
| Catch2 v3.7.1 (amalgamated) | BSL-1.0 | `third_party/catch2` (tests only) |
| nlohmann/json v3.11.3 | MIT | `third_party/nlohmann` |
| pocketfft (C++ header) | BSD-3-Clause | `src/pocketfft_hdronly.h` (already in Max Studio) |

## Scale files

`mspitch/profiles/*.json` (format `mspitch-scale`, version 1). A profile that specialists have not confirmed has
`"placeholder": true` and must be shown as an example only. No real maqom values ship yet.
