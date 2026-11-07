# Max Studio — notes for every session

Answer the user in Uzbek. Record every request in TODO.md and WORKLOG.md. Work step by step.

## Max Studio (the DAW)
- C++20, JUCE 8 + Tracktion Engine, macOS arm64 (min 13.0). Main code in `src/` (headers included from `src/Main.cpp`).
- No other DAW names in the UI (Logic, Pro Tools, Cubase, Reaper, FL Studio ...).
- Designs are shown as PNG mockups first, then coded (`design/`). Accent colours always saturated (vivid, not pastel);
  no yellow / amber accents (user, 2026-11-07); exception: analog meter faces may have a warm incandescent backlight (user, 2026-11-07 23:01).
- Every plug-in window carries the Max Studio badge in its lower left corner (MaxHW::badge; user, 2026-11-07).
- Delivery: GitHub (maxburonov/max-studio, main) and the T9 drive ("/Volumes/T9/Max Studio") — check md5 against the
  last synced base first, never overwrite the user's own changes, never delete there (move to `_to_delete`).
- Every plugin of ours that follows a reference plugin (Plugin Lab measurements in "/Volumes/T9/Max Studio/Plugin Lab":
  levels, sweep, attack/release, harmonics, voice renders) takes those measurements over 1 to 1 - EVERY parameter measured
  across its range and carried over, not only the default (user, 2026-11-07, said twice) - and is checked by a null test:
  the same vocal through both at matching settings, one phase-inverted, the residual measured (dB under the reference
  render, and how much of the reference's own effect is left). This applies to all our plugins (Glow, Comp, Verb, EQ ...).
- The user builds on the Mac himself ("Build Max Studio.command"); say "build'ga tayyor" after a clang syntax check.
  The Mac build also writes "Max Studio <version>.zip" (app + install notes) for other Macs.

## Max Studio Pitch (inside Max Studio) — fixed decisions
- Spec: `docs/pitch/TZ.md` (section 15 wins over 3.2 and 13), rules: `docs/pitch/PROMPT.md`.
- It replaces a general vocal pitch editor (pop / 12-TET is as important as maqom) and opens as the "Pitch" tab of
  the audio editor (double-click an audio clip). Edits render to a cached file per clip; the original never changes.
- Engine in `mspitch/`: `core`, `analysis`, `tuning`, `dsp` = standard C++20 only (no JUCE) → reused in the V2 plugin.
  `ml` = ONNX Runtime + CoreML EP (compare with Core ML directly later). UI = `src/PitchEditor.h` (JUCE).
- Pitch shift only with DSP: path A (WORLD-type) and path B (PSOLA / phase vocoder + spectral envelope) behind one
  interface (`mspitch::PitchShifter`), chosen by a blind A/B test. No neural resynthesis.
- Three layers per note: Center Correction, Trajectory Preserve, Ornament Preserve. Not every wobble is vibrato.
  Uncertain segments are never changed automatically — they show in the confidence map.
- Scales / maqom profiles are JSON data (`mspitch-scale`), each system its own centres; unconfirmed values are
  `"placeholder": true` and shown as examples.
- Tests: Catch2 (C++), pytest (Python research). Never claim a number that was not measured; give the method.
- Third-party code: say the licence before adding it. Do not copy closed products' code, UI or algorithms.
- Data: no commercial recordings without consent; use the synthetic generator (`mspitch_synth`).
- Look (user's choice, v4 mockup `design/pitch_editor_mock4.png`): near-black navy, every note lavender, white pitch
  curve, violet accent; a note off its centre keeps its colour and gets a small dot + "+27 c". Tools on F1-F12.
- Each stage: report what was done, how it was checked, how to run it, the next step — then wait for approval.

## Build / test commands (server)
- App: `cd /home/claude/maxstudio && CPATH=/home/claude/xstub cmake --build build -j2 --target MaxStudio`
- Pitch engine alone: `cmake -S mspitch -B /tmp/mspb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/mspb && /tmp/mspb/mspitch_tests`
- Benchmark: `/tmp/mspb/mspitch_bench`
- Screenshots: `./shot.sh <name> "<hooks>" dark|logic <secs>` (hook `pitchview` opens the Pitch tab on a synthetic voice)
