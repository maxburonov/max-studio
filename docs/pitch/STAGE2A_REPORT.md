# Max Studio Pitch — stage 2a report

Stage 2a = note segmentation measured against ground truth, the non-destructive edit model, the F1 Select / F2 Pitch /
F3 Vibrato / F4 Drift tools, the inspector, undo / redo through the project.

## Note segmentation: how it was measured
- Signals: `mspitch::TestScores` (stage 1 sets) plus `phrases(seed)` 1–6: song-like synthetic phrases (4 phrases,
  breaths between them, glides into notes, vibrato on long notes, fast runs), 44.1 kHz.
- Segmenter: `mspitch::splitNotes` on the pYIN track (hop 5 ms), default `NoteSplitParams`.
- Matching (`mspitch::evaluateNotes`): a found note matches a true note when its onset is within 50 ms (for a note that
  starts with a glide, the reference onset is the middle of the glide). Each note matches once.
- onset F1 / precision / recall over the matches; onset and offset errors in ms over the matched notes (median, p95);
  "slide onset" = the same for notes that start with a glide; centre = |found centre − true cents| of matched notes.
- Command: `mspitch_bench` (server, one core, 2026-11-07).

## Results
| signal | notes truth / found | onset F1 | precision | recall | onset median ms | onset p95 ms | slide onset median ms | slide p95 ms | offset median ms | offset p95 ms | centre median c | centre p95 c |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| stable-microtonal | 8 / 8 | 1.000 | 1.000 | 1.000 | 5.0 | 5.0 | 0.0 | 0.0 | 10.0 | 10.0 | 0.05 | 0.29 |
| low-male | 8 / 8 | 1.000 | 1.000 | 1.000 | 0.0 | 3.3 | 0.0 | 0.0 | 5.0 | 5.0 | 0.01 | 0.02 |
| high | 8 / 8 | 1.000 | 1.000 | 1.000 | 5.0 | 5.0 | 0.0 | 0.0 | 10.0 | 10.0 | 0.68 | 1.28 |
| vibrato | 5 / 5 | 1.000 | 1.000 | 1.000 | 5.0 | 5.0 | 0.0 | 0.0 | 10.0 | 10.0 | 1.85 | 3.29 |
| portamento | 6 / 6 | 0.833 | 0.833 | 0.833 | 5.0 | 5.0 | 0.0 | 0.0 | 60.0 | 116.0 | 0.08 | 0.25 |
| melisma | 12 / 10 | 0.909 | 1.000 | 0.833 | 5.0 | 5.0 | 2.5 | 2.5 | 15.0 | 131.9 | 0.27 | 4.36 |
| noise-snr20 | 8 / 8 | 1.000 | 1.000 | 1.000 | 5.0 | 5.0 | 0.0 | 0.0 | 5.0 | 10.0 | 0.06 | 0.31 |
| noise-snr10 | 8 / 8 | 1.000 | 1.000 | 1.000 | 0.0 | 0.0 | 0.0 | 0.0 | 5.0 | 5.0 | 0.19 | 0.54 |
| phrases-1 | 30 / 31 | 0.951 | 0.935 | 0.967 | 3.9 | 7.1 | 1.7 | 6.8 | 8.2 | 76.1 | 0.14 | 4.43 |
| phrases-2 | 27 / 25 | 0.923 | 0.960 | 0.889 | 1.0 | 3.6 | 2.6 | 5.9 | 5.7 | 92.7 | 0.02 | 4.53 |
| phrases-3 | 28 / 26 | 0.926 | 0.962 | 0.893 | 1.5 | 4.3 | 2.1 | 11.5 | 5.8 | 241.5 | 0.13 | 6.61 |
| phrases-4 | 29 / 28 | 0.982 | 1.000 | 0.966 | 3.8 | 7.8 | 1.0 | 2.9 | 8.9 | 40.3 | 0.37 | 3.45 |
| phrases-5 | 28 / 29 | 0.947 | 0.931 | 0.964 | 1.2 | 6.2 | 1.9 | 34.8 | 7.0 | 89.1 | 0.22 | 3.42 |
| phrases-6 | 25 / 25 | 1.000 | 1.000 | 1.000 | 5.0 | 8.2 | 1.0 | 4.3 | 9.8 | 59.4 | 0.42 | 6.10 |

Known weak spots (measured above): a slide between two notes of nearly the same pitch, and very short notes in fast
runs, are sometimes joined into one note (melisma recall 0.83, portamento 5 of 6). Offsets at a breath are late in a
few notes (p95 up to 241 ms): the pitch track holds into the breath noise. A note can be split by hand in stage 2b
(F11 Split).

## The edit model (`mspitch_edit`)
- The audio and the analysis never change. A touched note keeps a few numbers (`NoteEdit`): shift, Center Correction
  (0..1), Trajectory Preserve = drift (0..1), Ornament Preserve = vibrato and fast ornaments (0..2), formant, gain.
- Edited curve = new centre + drift × driftPreserve + ornament × ornamentPreserve, where drift is the 200 ms moving
  average inside the note minus the centre, and ornament is the rest.
- Transitions between touching notes (user request, 2026-11-07: "the line between two notes adjustable; notes more
  independent; no robot effect in the middle when a note is moved far"). The transition is rebuilt, not cross-faded:
  the sung slide (progress 0..1 from one centre to the other, read on a 25 ms average so vibrato does not count,
  overshoot kept) is stretched onto the new interval. Length = sung length x (new interval / sung interval)^0.75,
  but never shorter than a natural length for the new interval (15 ms + 6 ms per semitone, per side, counted as far
  as the interval was changed), times the note's `transition` (0.25..4, the F2 handle). A transition half never takes more than 45% of its note, so a note's
  body depends only on its own edit.
- "Correct Pitch" never touches uncertain notes (mean confidence < 0.35).
- Stored as JSON (`mspitch-edits`) in the clip's state (`mspitchEdits`) in the project file; every drag / slider /
  menu action is one undo step of the project (Cmd+Z / Shift+Cmd+Z).
- Tests: `test_edits.cpp` (identity, shift keeps vibrato, ornament 0 / 2, centre correction 12-TET and microtonal,
  uncertain notes skipped, legato fade, JSON round trip, history, transitions) — 29 test cases, 2404 assertions pass.

## Transitions: measured
Signal: `TestScores::portamento()`, first touching pair (sung: 700 c, 10–90% in 70 ms, steepest 9.95 c/ms).
The second note moved further away; "steepest" = largest frame-to-frame change / 5 ms.

| move | new interval | 10–90% time | steepest |
|---|---|---|---|
| +300 c | 1000 c | 115 ms | 9.5 c/ms |
| +700 c | 1400 c | 150 ms | 9.8 c/ms |
| +1200 c | 1900 c | 195 ms | 10.6 c/ms |

Handle (move +400 c): 0.5x = 65 ms, 1x = 125 ms, 2x = 240 ms. The steepest point stays at the sung one (9.5–10.6 vs 9.95 c/ms). In every case the progress never goes back between 10%
and 90% (no plateau or dip in the middle). The earlier model (30 ms raised-cosine fade of the change) would add the
whole move in 60 ms: for +1200 c that is about 31 c/ms on top of the sung slide (worked out from the formula, not
measured). Neighbour independence: with the next note moved +900 c, every frame of the previous note before its
transition and every frame of the note after (outside its own transition) is unchanged (shift exactly 0).
Tests: `[transition]` in `test_edits.cpp` (4 test cases). How it sounds is checked in 2b, when the pitch shifter exists.

## In the app
- Tools bar: F1 Select, F2 Pitch, F3 Vibrato, F4 Drift active; F5–F12 shown, they arrive with the audio engine (2b)
  and the model (2c). Correct Pitch… menu; "Asl egri" shows the original curve of edited notes (orange, dashed).
- F2: drag a note up / down → it lands on the scale's centres; Option = one cent at a time, Shift = free; double-click
  = straight onto the centre. Several selected notes move together. The dot on the curve between two touching notes
  is the transition: drag up = longer / softer glide, down = shorter (Option = fine); its span is shown while
  hovered; double-click = back to the sung length; violet dot = changed. Inspector: "Transition in" (log scale).
- F3 / F4: drag up / down = deeper / flatter. Select: click, Shift / Cmd-click, drag a frame on the empty canvas,
  Cmd+A, Esc; Backspace = back to the original. Middle button or Option-drag on the empty canvas moves the view.
- Colours: the surfaces (canvas, bars, inspector) follow the DAW theme; the notes, curve and accent keep the pitch
  colours (lavender, white, violet).
- Inspector (right): the selected note (original centre, now, target, difference, start, length, confidence) and the
  five sliders; Formant and Gain are stored now and heard from 2b.
- Stage 2a changes the picture only: the sound is still the original until the pitch shifter (2b) renders it.

## How to run
- Engine and tests: `cmake -S mspitch -B /tmp/mspb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/mspb && /tmp/mspb/mspitch_tests`
- Table above: `/tmp/mspb/mspitch_bench`
- App: double-click an audio clip → Pitch tab. Screenshot hook: `pitchview pitchedit`.
