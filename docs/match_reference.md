# Match to Reference

One render command in Max Studio (the user, 2026-11-09). A vocal clip is tuned toward a reference vocal, but not 1:1.
A note the singer meant as the reference's note, sung out of tune, moves toward it. A note sung another way on purpose
stays: another note held, a run, a chromatic or blue note, another octave. A harmony line is tuned to the key instead
of being pulled onto the melody. Only the note centres move, so the vibrato, slides and breaths stay the singer's own.

It is not an editor (CLAUDE.md): the only choice per note is tuned / kept. Design: `design/match_reference.png`;
in the app: `design/match_reference_app.png`.

## Where

- Engine: `maxdsp/include/maxdsp/vocal/VocalMatch.h`, `maxdsp/src/vocal/VocalMatch.cpp`.
- Our own pitch tracker (pYIN + the MaxF0 net), note split and PSOLA shifter. These come from the archived Max Pitch
  engine (branch `archive/max-pitch-v1`, namespace now `maxdsp::vocal`) and are used for render only.
- Dialog: `src/MatchReference.h`. It opens from Item > Match to Reference…, the clip menu, and the smart action
  `matchref`.
- Result: a new take of the clip. Take 1 is the original recording, so clip menu > Takes goes back to it. The file is
  written to `Audio Files/<name> matched.wav`; the part outside the clip is copied bit for bit.
- Training and measurement: `maxdsp/tools/vocalmatch/vocalmatch_gen.cpp`, `maxdsp/tools/vocalmatch/train.py`.
- Tests: `maxdsp/tests/test_vocalmatch.cpp` (6 tests) and the app hook `MAXSTUDIO_SHOT=matchref`.

## How

1. **Pitch.** Both voices are tracked with pYIN plus MaxF0 and the vocal is split into notes.
2. **Alignment.** The two takes are lined up with a two-pass DTW (50 ms over the whole plane, then 10 ms in a ±0.3 s
   band). The local tempo is limited to between ½ and 2, and the start and end are open. The frame distance combines:
   - mean / variance-normalised cepstra (the words), as cosine distance;
   - level rises (onsets);
   - voiced / unvoiced;
   - pitch class, with a small weight;
   - the melody's movement over 60 ms. This is the same in a harmony line or another octave.
3. **Context from the reference.** Read from the reference: the key (Krumhansl-Kessler profiles), its tuning (A4 need
   not be 440), and a whole-octave distance between the singers.
4. **Note features.** Each note gets 11 features:
   - how far it is from the reference;
   - whether that distance is a whole number of semitones;
   - the phrase's median distance, and how far this note is from it;
   - the interval from the previous note against the reference's interval;
   - whether it is in the key;
   - how many reference notes it covers;
   - its duration and wobble;
   - the reference's voiced share.
5. **Note model.** A small network (11 → 16 tanh → 3) gives the probability of mistake / on purpose / harmony.
   - It is trained on synthetic singer pairs with known answers.
   - Rule on top: a harmony is a line, not one note. A note whose phrase keeps another distance cannot be a harmony.
   - "Your own way" scales the on-purpose and harmony probabilities by e^(4·(x−0.5)).
6. **Targets.**
   - A mistake moves `amount` of the way to the reference's note centre.
   - A harmony note moves to the nearest note of the key.
   - The shift is constant inside a note, with 35 ms ramps between notes.
   - Rendered with PSOLA, which keeps the formants.

## Timing (Off / Gentle / Tight)

- **What moves.** Each reference note start is matched to the vocal note whose start lines up closest with it, through
  the DTW, within 120 ms. In a run inside one reference note, only the first note is placed; the others follow.
- **How far.**
  - Gentle: half way, starts closer than 20 ms are left alone, at most 150 ms.
  - Tight: all the way, starts closer than 8 ms are left alone, at most 300 ms.
- **Rules.** The local tempo stays between ½ and 2, and the clip keeps its length.
- **The warp.**
  - WSOLA: 25 ms Hann grains at 50 % overlap, ±6 ms search for the grain most like the natural continuation.
  - Every channel uses the guide's grain positions, so stereo stays together.
  - With Timing off the output is the input bit for bit (tested).
- **When it is offered.** Only with a reference track of the project, because the two need a common timeline. A
  reference chosen as a file has none.

## Measurements (2026-11-09, synthetic pairs; real voices not measured yet)

**Method.** `vocalmatch_gen` makes pairs:
- The reference: its own tuning ±20 c, light vibrato.
- The vocal: another voice with other formants and tilt, 30 % of pairs an octave away, tempo ±10 %, onsets ±35 ms.
- Each vocal note is one of:
  - a mistake: 10–90 c off, or in tune;
  - on purpose: another note of the key, a chromatic note, or a run of 3–5 quick notes;
  - a harmony phrase: a third or fifth in the key, with mistakes of σ 25 c.

Training used seeds 1–300 (6,323 notes). The model accuracy below is on the held-out last 10 % (633 notes):

| | accuracy on held-out notes |
|---|---|
| Model | 95.3 % |
| Rule "within 1 semitone = a mistake" (version-1 data) | 70.4 % |

The evaluation used 60 unseen pairs (seeds 1000–1059), rendered at amount 100 % and re-tracked with pYIN. Cents are
measured from where each note should end up:

| notes | correct decision | before | after | if every note were pulled 1:1 |
|---|---|---|---|---|
| mistake (555) | 93.9 % tuned | 42.9 c | 5.5 c | 2.4 c |
| on purpose (479) | 95.6 % kept | 2.8 c | 4.1 c | 163 c |
| harmony (198) | 95.5 % harmony | 20.0 c | 10.9 c | 426 c |

Other measurements on the same 60 pairs:
- **Alignment.** Mean error 34 ms; 5.9 % of notes are more than 100 ms off. Before the melody-movement feature and
  the slope limit, 10 pairs gave 370 ms mean and 50 % over 100 ms.
- **Vibrato kept.** The correlation of the curve around the note centre, before and after the render, is 0.95
  (283 moved notes longer than 0.45 s).
- **Speed.** The app hook (7 s of vocal against 9 s of reference) analyses in 1.4 s on the server.

**Timing.** 15 unseen pairs on one timeline (`VM_SAME_TEMPO=1 VM_TIMING=1|2 vocalmatch_gen eval 1000 15`). In these
pairs the vocal is 50 ms late ±35 ms per note. Note starts were found with pYIN + the note split in the render and
compared with the reference note's true start:

| Timing | note starts placed | start error before | start error after | got worse by more than 10 ms |
|---|---|---|---|---|
| Gentle | 227 of 323 notes | 78 ms | 48 ms | 13 |
| Tight | 225 of 323 notes | 78 ms | 27 ms | 14 |

With the tempo also ±10 % (the singer drifts by up to 1.5 s), Tight goes from 366 ms to 168 ms; the 300 ms cap stops
it. The errors include the onset detection itself.

## The user's song (2026-11-09, references.wav + vocal.wav, 204.6 s)

**What the first run got wrong.** The first model (synthetic training only) left 133 of 284 notes "kept". On a real
voice the scoops and slides made notes look unsteady (wobble up to 3.0). Also, notes of a run that sat on the
reference's own note had been taught as "on purpose".

**Fixes.**
- **Wobble feature.** It is now the median distance of the note's middle 60 % from its centre.
- **Synthetic singers.** They now get scoops and more vibrato, and a run's note on the reference's note is a mistake.
  Model 3 is held out at 94.9 %.
- **Note centre.** It is the sustain's centre (its middle 60 %), not the whole-note median, which scoops pulled
  10–20 c off.
- **Size limit for a slip.** A slip is moved only when it is within 1.5 semitones (Balanced). A blip under 80 ms
  moves at most a semitone.
- **Own notes.** Notes kept as sung on purpose are now put on their nearest semitone, in the reference's tuning.
- **Steady (60 %).** It takes out the slow wander inside a note: the 200 ms average, after the first 60 ms and
  before the last 40 ms.
- **How far.** The default is now 100 %.

**Result.** 166 notes tuned, 49 in tune, 59 kept (own note, in tune), 10 without a reference.

**Measured.** Both files were tracked the same way (pYIN + MaxF0, middle 60 % of each note), 273 notes:

| | before | after |
|---|---|---|
| median distance from where the note belongs | 19.5 c | 3.8 c |
| notes more than 20 c off | 132 | 28 |
| slow wander, notes over 0.4 s (spread of the 200 ms average) | 21.1 c | 14.0 c |

Most of the 28 are blips under 0.1 s.

## Version 7 (2026-11-09 21:00): clean render, finer alignment

**Crackles.** The render's F0 had 87 jumps over 300 c (the tracker's octave slips) and voicing flicker. Each one put
the PSOLA grains a period off. Fixes:
- The F0 used for the render is cleaned: a frame more than 200 c from its 35 ms median is replaced, islands and gaps
  up to 15 ms are removed or bridged.
- The shift changes at most 15 c per 5 ms.

**New engine C: harmonic + residual (default).** Our own code from McAulay & Quatieri 1986, Serra 1989 and Stylianou
1996, after studying the public descriptions of the Melodyne patent EP2099024 (tonal and noisy parts kept apart, the
residual left as it is) and the Vovious review (harmonics, formants, a vocal-tract model).
- Every 5 ms the harmonics are measured at the F0, refined within ±1.5 %, with a three-period window.
- The output is the input + (moved harmonics − measured harmonics), so breath and consonants are never touched.
- The moved harmonics take their amplitudes from the measured envelope (the formants stay) and keep the voice's pulse
  shape (the phase of each harmonic relative to the fundamental).
- Unmoved parts are the input bit for bit; a dual-mono file is rendered once.

**Finer alignment.** Inside each sung stretch the alignment is redone on the pitch curve (DTW on pitch and slope,
±60 ms around the first alignment, an octave slip costing little).

**Notes.** "On purpose" within 1.5 semitones of the reference's note is believed only for a held (≥ 0.35 s), steady,
in-key note. Before this, 27 notes were put on the semitone next to the reference's and heard as wrong notes.

**Measured on the user's song.**

| Measure | Before | Version 7 | Method |
|---|---|---|---|
| New impulses vs the input | – | 2.1 per minute (PSOLA: 6.2) | LPC residual over 9 × RMS, events the input does not have |
| Transparency, new impulses in 30 s, +30 c shift | – | 3 (PSOLA: 8) | 30 s of the vocal |
| Frame distance to the pitch-aligned reference, median | 19.6 c | 12.4 c | |
| Frames more than 40 c off | 24.6 % | 17.9 % | |
| Notes more than 20 c from where they belong | 127 of 268 | 25 | |
| Ornament shape, median | 17.4 c | 11.1 c | |

The harmonic model leaves −21.4 dB of the voiced input as residual: breath and room, which stay unshifted.

**Time.** About 1–2 minutes for a 3.4-minute song on the server (2 cores). The user said that is fine (20:45).

## Version 10 (2026-11-09 22:00)

**What changed.**
- **Follow the reference's slow line.** A note that follows the reference now follows its slow line too: the
  reference's 200 ms average inside the note, relative to its centre. Steady takes the vocal's slow line onto it, so
  neither singer's vibrato counts.
- **Level fix in engine C.** The envelope between harmonics is now interpolated in power instead of log-amplitude. The
  log-amplitude average lost about 1 dB above 1 kHz. With a ±30 c shift every band from 100 Hz to 8 kHz now stays
  within −0.25…+0.63 dB of the input; 8–14 kHz is −0.5 dB.

**Measured on the user's song.**

| Measure | Before | Version 10 |
|---|---|---|
| Held notes' middle, 200 ms averages vs the reference, median | 10.8 c | 4.4 c |
| Same, 90th percentile | 33.3 c | 18.0 c |
| Same, share over 20 c | 27.8 % | 8.8 % |
| Ornaments, median | 17.4 c | 6.0 c |
| Frames over 40 c | 24.6 % | 16.8 % |
| Notes over 20 c from where they belong | 127 | 22 |
| New impulses | – | 2.3 per minute |

## Limits

- **Synthetic training data.** Real singers will make cases the model has not seen. A wrong note sung by mistake
  (more than a semitone) looks like one on purpose; the user switches it by hand.
- **Clips with processing are refused.** The clip must not be stretched, warped, looped, reversed or pitched.


## Version 12 (2026-11-10)

The user asked for the tonality and the melismas to be studied, for it to work on other songs too, in theory and in
the spectrum, and for an independent test.

**Tonality of the user's reference.** Held notes (≥ 120 ms, 188 notes, 36 s): only 7 pitch classes, C 35.5 %, Bb 19.7 %,
C# 17.9 %, F 11.2 %, Ab 6.0 %, F# 5.6 %, Eb 3.8 % (99.7 % of the time). Every class is within 1.5 c of 12-TET; no
modulation in any 25 s window. Version 10 put 5 notes sung "their own way" on G, A and D, notes the song never has.

**The scale is learned in cents.** The degrees are the peaks of the reference's held-note time over the octave (5 c bins,
12 c smoothing). A degree needs 1.5 % of the time, 0.25 s and two notes. Off the semitone grid (more than 25 c) it must also
be tight and frequent: 4 %, three notes, and a spread under 30 c. On the grid, a loose cluster takes the grid's pitch. It
is built for any mode, including degrees between the semitones (a maqom's neutral third; Catch2 test with a Rast-like
scale); measured so far on 12-TET material and simulated quarter tones only. The
tuning comes from note centres, the second pass only from notes near the grid. An own note goes to a degree within 35 c,
else to its semitone when the singer is within 30 c of it, else to the nearest degree. If the reference has less than 8 s
of held notes, the key profile stays.

**Melismas of the user's reference** (pitch moving > 60 c per 100 ms, ≥ 150 ms): 116 places, 56 % of the sung time; median
0.32 s, extent median 407 c (75 % over 250 c), about 11 notes a second; 42 trills, 26 turns, 14 runs down, 2 up, 32 single
steps.

**Changes for the melismas.**
- A long reference note whose middle moves more than 150 c (5th to 95th percentile) is a trill, not vibrato, so it is now
  an ornament. Version 10 covered 57 % of the melisma frames.
- The nola reaches 6 semitones (it was 2.5).
- The smoothing is 12 ms (it was 25).
- The ornament's target now follows the time alignment. Before, a pitch DTW against the vocal's own curve was pulled toward
  the vocal's wrong shape. Self-test diagnosis: the render followed its target to 1.6 c, but the target was 15 c off.
- The pitch refinement of the alignment is pulled harder toward the first alignment (1.0, was 0.3), for the same reason.

**Self-test with known answers.** Tool: `vocalmatch_gen selftest`. One voice makes both takes, 60 s each.
- The reference is the voice moved to another key or tuning, in some cases with one degree raised a quarter tone.
- The vocal is that reference with known mistakes: 55 % of the notes detuned by 15–60 c, 8 % wrong by 70–140 c, and the
  melismas flattened by 60 %.
- Both takes are made by the WORLD engine, not the engine that repairs them.
- The repair is compared with the reference in pitch and in spectrum (`tools/vocalmatch/spectral.py`).
- Cases:
  - A: the user's reference voice; B: the user's vocal.
  - Transposed by −470, +330 or +700 c, so the tuning is also 30 c off A440.
  - A5, A6 and B4 have a quarter-tone degree.

| Case | Vocal: held / melisma | v10 | v11 | v12 | v12 timbre distance (vocal / v10 / v12, dB) |
|---|---|---|---|---|---|
| A1 0 c | 34.4 / 36.9 c | 3.3 / 17.7 | 3.4 / 14.0 | 2.0 / 6.1 | 5.11 / 4.07 / 3.71 |
| A2 −470 c | 22.9 / 32.7 | 3.3 / 16.0 | 2.9 / 13.8 | 2.7 / 9.3 | 2.27 / 2.16 / 1.90 |
| A3 +330 c | 30.0 / 33.0 | 3.2 / 16.2 | 3.1 / 13.7 | 2.3 / 9.0 | 3.87 / 3.43 / 3.09 |
| A4 +700 c | 30.7 / 34.2 | 3.0 / 15.1 | 2.6 / 13.0 | 2.4 / 8.2 | 3.98 / 3.77 / 3.48 |
| A5 quarter tone | 33.2 / 33.7 | 4.2 / 14.5 | 3.7 / 12.1 | 2.5 / 5.2 | 4.60 / 4.07 / 3.62 |
| A6 −230 c, quarter tone | 39.6 / 37.4 | 3.1 / 14.5 | 3.3 / 13.1 | 2.8 / 9.2 | 2.97 / 2.36 / 2.16 |
| B1 0 c | 39.9 / 39.1 | 3.8 / 22.3 | 2.7 / 18.7 | 1.5 / 6.7 | 4.92 / 3.59 / 3.29 |
| B2 +330 c | 35.8 / 38.3 | 2.9 / 20.7 | 2.6 / 16.5 | 2.1 / 11.7 | 4.01 / 3.12 / 2.89 |
| B3 −470 c | 24.3 / 37.2 | 3.0 / 19.9 | 2.6 / 17.7 | 2.0 / 11.8 | 2.50 / 1.98 / 1.73 |
| B4 quarter tone | 33.5 / 37.3 | 3.3 / 22.4 | 2.3 / 16.9 | 1.9 / 8.4 | 4.46 / 3.42 / 3.01 |

How the table was measured:
- Held notes: 200 ms averages in the middle 60 % of notes ≥ 0.3 s, median against the truth.
- Melismas: every frame where the truth moves > 60 c per 100 ms, median against the truth. Tracker octave slips are not
  counted.
- Timbre distance: the median RMS difference of 40 mel-band levels, 100 Hz–12 kHz, on voiced frames. The independent
  test showed the gain is in the bands under 1 kHz, which are narrower than the harmonic spacing - so it mostly measures
  pitch, not timbre. From 2 kHz up the repair is no closer than the vocal (2.42 -> 2.29 dB; another case 1.38 -> 1.59 dB).
- The engine's own colour (repaired minus vocal, per band 100 Hz–12 kHz) stays within ±0.31 dB in every case.
- Learned degrees: A6 found the raised degree at 619 c (grid 570 / 670) and B-cases with the less exact singer as reference
  still found 6–7 degrees. One extra degree appeared in B3 (651 c): a note that singer holds.

**The user's song (same tracker, same alignment, the render's pitch against the lined-up reference).**

| Measure | v10 | v12 |
|---|---|---|
| Melisma frames, median | 11.6 c | 5.0 c |
| Melisma frames over 50 c | 12.0 % | 8.3 % |
| Same with ±30 ms tolerance, median / over 50 c | 4.2 c / 4.1 % | 2.8 c / 3.4 % |
| Held notes, 200 ms averages, median / over 20 c | 4.4 c / 8.8 % | 3.0 c / 5.9 % |
| New impulses vs the input | 2.3 per minute | 2.1 per minute |

The v12 alignment differs slightly from v10's, so the "input" line of the song measure moved too (melisma input median
16.5 → 21.6 c). The self-test is the fairer comparison: its truth does not depend on the alignment.

**Independent test (a separate agent that had not seen the work; 2026-11-10).**
- All Catch2 tests passed. With its own cases (other seeds, excerpts, transpositions +150 / -800 / -620 c, a quarter tone
  on F and on C#) v12 was better than v10 on held notes and melismas in every case, and the raised degree was learned.
  It checked the tool's numbers with its own YIN tracker and script: they agree (melismas 11.9 -> 3.0 c, 10.5 -> 3.7 c).
- An octave apart, a 12 s reference (falls back to the key profile), a silent or 2 s reference: no crash, sensible results.
- The song's melisma number depends on the alignment it is measured on: on v10's line v12 is 9.2 c / 9.9 % over 50 c
  (v10 11.5 c / 11.8 %), on v12's own line 4.9 c / 8.1 %. Held notes by its measure: 1.6 c for both.
- Two risks it found, fixed and covered by a Catch2 test:
  1. A note sung its own way could be moved to a far degree of a sparse scale (pentatonic: 140 c). Now never more than
     100 c to a degree, else its own semitone.
  2. The tuning recomputed from note centres could flip by a semitone for a short reference near +-50 c while the key
     was found on the other tuning. Now the note-centre tuning is used only with a learned scale.
- The research switches (environment variables) now exist only in the research build (MAXVOCAL_RESEARCH); the app uses
  the measured defaults.
- Open: the note model was trained when "in key" meant the 12-TET scale; with a learned 12-TET scale both mean the same,
  for other scales the model has not been retrained.

## Version 13 (2026-11-10): another key, the scale, the neural pitch

The user sent a second pair (reference.wav, vocal_1.wav, 279 s) and asked for Match to Reference to become an AI function
with everything that helps, RVC's knowledge included.

**What the second pair showed.** The vocal is sung a semitone below the reference the whole song: the reference's held
notes are on D minor's E, F, D, Bb, A, C; the vocal's on Eb, C#, E, Ab, A, B (the same notes 100 c lower). The difference
vocal - reference over the lined-up time peaks at -100..-90 c. Version 12 knew only octaves: it moved part of the notes a
semitone up (onto the reference) and kept the rest "sung their own way" - two keys at once. Measured on its render: 27.9 %
of the steady 200 ms stretches were on notes outside the vocal's key.

**Changes.**
- **Another key** (`MatchAnalysis::keyShiftCents`): the difference over the lined-up time in 10 c bins over +-4 octaves;
  a peak within 30 c of a whole number of semitones (not an octave) is taken when the voices sit there at least 1.5x as
  often as at the octave and for at least 20 % of the time - a singer who is only flat (Catch2: 45 c) stays in the
  reference's key. The degrees, the tuning and the targets move with it; the key shown is the vocal's.
  `MatchSettings::toReferenceKey` (the panel's "Move to the reference's key") moves the whole vocal into the reference's
  key instead (one constant shift on top). Default: the vocal keeps its key - it was sung to a beat in that key.
- **Onto the song's scale.** A note tuned to the reference goes to the song's degree nearest the reference's note centre
  when that is within 40 c of it (or within 70 c when the nearest semitone is not a note of the song); a note already
  with the reference goes onto the degree too when it is 3 c or more away. Reason: the reference itself sits within 4 c
  of its scale (median of its steady stretches), but a centre measured over the lined-up time takes in a slide or the next
  note - 23 tuned notes came out 25-45 c off the scale.
- A switch, `MatchSettings::onScale` (panel: "Onto the song's scale", on by default): off = exactly the reference's
  note centre, as in v12.
- **Steady 0.8** (was 0.6) and the reference's own slow line inside a note followed only within +-15 c (was +-100).
- **Neural pitch for the reference: RMVPE** (the RVC project's model, MIT; weights from the RVC project's Hugging Face
  page, put on the drive by the user; `src/Neural.h` runs it with ONNX Runtime, its mel front end and decoding written
  here). Its pitch replaces ours where both hear a voice; the voicing stays ours; a sure octave disagreement keeps ours.
- Tried and not taken: the content features of a self-supervised speech model (RVC's hubert_base.pt, a ContentVec /
  HuBERT base; inference written in numpy) for the alignment. On a test with a known alignment (the voice with its
  formants moved +-250..300 c and its timing bent up to +-300 ms; `vocalmatch_gen aligntest / alignmeasure`) the
  alignment was already 5 ms median / 11-13 ms 90th percentile without them, 5 / 11-12 ms with them; on the second
  pair the share of notes lined up with the same note did not rise (52.1 -> 49.8 %). The research hooks stay
  (`ContentFeatures`, `MatchExtras`), the app does not load the model.
- The reference note's centre as the peak of its pitch over the note (instead of the median) was tried and measured
  worse (melismas 27.6 -> 32.5 c): research switch only.

**Trackers against a known pitch** (self-test takes made by WORLD; "produced" = the same with a 1.8 s reverb at -6 dB, a
chord pad and hats underneath): dry, RMVPE vs ours median 2.2-2.3 / 2.4-2.7 c, 90th percentile 11.7-13.0 / 15.3-15.9 c;
produced, 90th percentile 23.6-28.7 / 48.6-79.5 c, over 50 c 4.1-5.0 / 9.8-14.6 %.

**The second pair** (render tracked by our tracker; "off the scale" = steady 200 ms stretches, spread under 15 c, against
the nearest semitone of the song's tuning; references in the vocal's key):

| Measure | input | v12 | v13 |
|---|---|---|---|
| Steady stretches on a note outside the key | 1.1 % | 27.9 % | 0.5 % |
| Steady stretches off the scale, median / over 15 c / over 25 c | 18.6 c / 59.4 % / 34.2 % | 5.5 c / 16.2 % / 8.4 % | 6.1 c / 10.6 % / 4.2 % |
| Melisma frames vs the reference (moved to the vocal's key), median / 90 % | 68.6 / 283.5 c | (other key) | 28.2 / 261.8 c |
| Held notes vs that reference, median / over 20 c | 35.3 c / 69.8 % | (other key) | 9.7 c / 28.8 % |
| New impulses | - | 0.6 / min | 1.5 / min |

What stays different: about 30 s of the 117 s of notes are sung another way than the reference (more than 1.5 semitones
from it at the lined-up time; about half of them have the same note in the reference within 0.6 s, the rest a different
line). They keep their note and are put in tune.

**The first song** (the same measures as for v12): melisma frames 5.0 -> 5.2 c median (90 % 41.1 -> 46.2 c); held notes
vs the reference 3.0 -> 3.4 c, over 20 c 5.9 -> 9.2 % (the notes now go to the scale where the reference itself is off it
by 10-20 c); off the scale median 4.5 -> 3.5 c, over 15 c 7.6 -> 3.7 %, over 25 c 0.8 -> 0.0 %; impulses 2.1 -> 2.3 / min.
RMVPE on this song's (clean) reference changed little (melismas 5.6 c, held 11.4 % over 20 c).

**Self-test matrix (known answer; the truth is the reference's own pitch, whatever its intonation).** Held notes and
melismas, median / share over 20 c (held) or 50 c (melismas), v12 -> v13:

| Case | held v12 | held v13 | melisma v12 | melisma v13 |
|---|---|---|---|---|
| A1 | 2.0 / 14.4 % | 5.7 / 19.2 % | 6.1 / 11.9 % | 6.3 / 13.1 % |
| A2 | 2.7 / 8.3 % | 5.0 / 14.9 % | 9.3 / 9.1 % | 9.7 / 10.2 % |
| A3 | 2.3 / 8.1 % | 4.2 / 14.1 % | 9.0 / 9.0 % | 9.5 / 10.9 % |
| A4 | 2.4 / 7.0 % | 4.3 / 10.0 % | 8.2 / 9.3 % | 8.4 / 10.1 % |
| A5 | 2.5 / 15.8 % | 5.1 / 19.3 % | 5.2 / 9.5 % | 5.6 / 10.3 % |
| A6 | 2.8 / 9.2 % | 4.7 / 13.5 % | 9.2 / 10.0 % | 9.4 / 10.8 % |
| B1 | 1.5 / 4.9 % | 9.4 / 20.5 % | 6.7 / 11.7 % | 8.3 / 15.2 % |
| B2 | 2.1 / 7.6 % | 9.4 / 18.9 % | 11.7 / 13.1 % | 12.8 / 17.0 % |
| B3 | 2.0 / 4.2 % | 10.0 / 15.1 % | 11.8 / 10.9 % | 13.1 / 12.8 % |
| B4 | 1.9 / 5.9 % | 8.6 / 15.6 % | 8.4 / 12.4 % | 9.8 / 15.5 % |

The held-note difference is the scale: in this test the "reference" is a voice with its own intonation (the B voice is
the user's vocal, 5-15 c off the scale in places), and v13 puts the notes on the scale instead of copying that. With
`onScale` off (panel: "Onto the song's scale", default on) B1 is 1.5 c / 7.6 % again (melismas 7.1 c). So: on = no falsh,
the reference's own small deviations left out; off = exactly the reference's note.

**Independent test of v13 (a separate agent that had not seen the work; 2026-11-10) and the fixes.**
What held: key detection on known shifts (-100, +200, -300, -500, +600, +700, -1300, +1100, -1200 c, also with notes
detuned 15-60 c); the RMVPE front end against the RVC project's code (mel bank identical; pitch over the whole song median
0.23 c, 99th percentile 1.8 c apart; voicing 0.10 % apart); the reference-key render +100 c; the doc's numbers within tracker
differences; all Catch2 tests; no indexing or thread problems found. What it found, and what was done:

1. A harmony stem (a third above on 80-100 % of the notes) was taken for another key (+300 / +400 c) and its notes pulled
   off. Now a key shift must also be one distance - at least twice as frequent as a semitone either side of it (a third
   splits between 300 and 400 c; the user's song: 40 % at -100 c, 16-18 % at -200 / 0 c) - and hold in three of the four
   quarters of the song, and the peak must be within 20 c of the semitone (was 30 c). Its cases now: harmony 60 / 80 /
   100 % -> no shift; flat 45-70 c -> no shift (75 c flat counts as a semitone below); all the real shifts as before.
   Catch2 test added (13 cases, 100 assertions pass).
2. "Onto the song's scale" moved notes that already matched the reference (35-58 % of notes by 10 c or more when the vocal
   was the reference itself). Now a note already with the reference stays as sung, and the 70 c rule is gone. A tuned
   note goes to the degree within 40 c, else to the semitone within 35 c, else - a centre between two semitones - to the one
   the singer is nearer. The same check now: 0 notes of 300 moved (four voices, 40 s each).
3. "Move to the reference's key" left short sung bits (0.77 s in 7 stretches) in the old key where our tracker heard no
   voice. Now the vocal's neural pitch fills those frames (`MatchExtras::vocalFillHz`; the app runs RMVPE on the vocal too).
   Checked with RMVPE on both renders: no unmoved stretch of 50 ms or more (was 7).
4. Smaller: the neural pitch no longer overrides ours on any disagreement over 150 c where ours is very sure (> 0.9); the
   panel's progress moves during the neural pitch; the code comment on the flat-singer limit corrected.

**v13 after the fixes** (same measures as above):

| Measure | v12 | v13 |
|---|---|---|
| Second pair: steady stretches outside the key | 27.9 % | 0.5 % |
| Second pair: off the scale, median / over 15 c / over 25 c | 5.5 c / 16.2 % / 8.4 % | 5.9 c / 8.7 % / 0.5 % |
| Second pair: melismas vs the reference in the vocal's key, median / 90 % | (other key) | 27.0 / 257.2 c |
| Second pair: held notes vs that reference, median / over 20 c | (other key) | 9.7 c / 28.8 % |
| Second pair: new impulses | 0.6 / min | 1.5 / min |
| First song: melismas median / 90 % / over 50 c | 5.0 / 41.1 c / 8.3 % | 5.5 / 48.8 c / 9.8 % |
| First song: held notes vs the reference, median / over 20 c | 3.0 c / 5.9 % | 3.4 c / 10.2 % |
| First song: off the scale, median / over 15 c / over 25 c | 4.5 c / 7.6 % / 0.8 % | 3.7 c / 0.8 % / 0.0 % |
| First song: new impulses | 2.1 / min | 1.8 / min |
| Self-test A1 held / melismas | 2.0 c, 14.4 % / 6.1 c, 11.9 % | 4.6 c, 18.6 % / 6.4 c, 12.7 % |
| Self-test B1 held / melismas | 1.5 c, 4.9 % / 6.7 c, 11.7 % | 8.4 c, 17.6 % / 7.9 c, 14.8 % |

The cost is where the reference itself is off its scale: with "Onto the song's scale" on, notes go to the scale, not to
the reference's exact pitch (the self-test's "truth" and the held-note measure count that as an error). Off: as v12.

## Version 14, part 1 (2026-11-22): crackles at the edges of the voice

The user (2026-11-22): left-over falsh, crackles, melismas and the artificial sound all bother. The study of the
published work and the plan are in docs/match_reference_study.md; this is its first step.

**The measure** (`maxdsp/tools/vocalmatch/impulses.py`, its method in the file's head): LPC residual, a sample over
9 x the residual's RMS around it is an impulse; new = the input has none within 3 ms and the render differs from the
input there. Each new one is classed from the edit (voicing edge / tracker slip / fast shift change / unsure pitch /
moved / still). Checked with three planted clicks (3 of 3 found, none without them). The renders are measured as
32-bit float: the research tool's 16-bit files added impulses of their own (song 1: 13 "new" in 16-bit, 6 in float),
so the numbers of the earlier versions (2.1 / 1.5 per minute, another script, 16-bit files) do not compare with these.

**What v13 had** (engine alone on v13's own edit, both songs, 484 s): 18 new impulses, 11 of them at a voicing edge,
1 on a tracker slip, 3 where the shift changes fast, 2 moved, 1 other. The strong ones (over 15 x, six of them) were all at edges.

**Why.** The tracker's voicing ends a few hops before or after the voice's own harmonics do. The harmonic change
ended there within one hop (5 ms), and the residual moved by PSOLA met the untouched input with no fade at all.

**Changes (engine C, `HarmonicShifter`).**
- Past each voicing edge up to 3 more frames follow the edge's F0 while the harmonics still explain half of the sound
  there (up to 5 kHz); the change fades out over them (0.75, 0.5, 0.25).
- Through that fade the residual is still the input less all of the measured harmonics; what is put back is the moved
  harmonics fading into the measured ones. (Leaving part of the voice in the residual was tried first and was worse:
  the unit test's click energy 0.044 against 0.0049 before.)
- A touched stretch meets the untouched input through a 1 ms fade (before: only with Max Rebuild).
- The F0 refinement cannot run away on silence (the parabola's step is held to one search step; found as a hang).
- Tried and not taken: tracker slips inside a voiced stretch left unmoved (`splitSteps`, research switch
  `VM_SPLIT`): it makes new edges in the middle of the voice - 10 and 15 new impulses against 4 and 6.
- A 6-frame fade instead of 3: no difference (4 and 6 both ways); 3 kept.

**Measured** (the same edit through the old and the new engine; `vocalmatch_gen shift`, left channel, float):

| | song 1 (204.6 s) v13 -> v14 | song 2 (279.0 s) v13 -> v14 |
|---|---|---|
| New impulses | 6 -> 4 (1.76 -> 1.17 per minute) | 12 -> 8 (2.58 -> 1.72 per minute) |
| Of them over 15 x the residual | 1 -> 0 | 5 -> 3 |
| At a voicing edge | 3 -> 1 | 8 -> 5 |
| More than 30 ms from any voiced or moved hop | the input bit for bit, both | the input bit for bit, both |
| Change in the tracker's unvoiced hops, re the input there | -31.3 -> -21.3 dB | -33.9 -> -20.3 dB |

The last line is the cost and the point: the voice's tails that the tracker calls unvoiced are now moved with the
note (only while they are harmonic), instead of being left at the old pitch.

Unit test (Catch2, "engine C: where the tracker's voicing ends before the voice does..."): a 12-harmonic tone called
voiced for its first half only, moved +60 c - the energy above the tone at the edge 0.0049 -> 0.000034; far past the
edge the input bit for bit. All 19 vocal cases pass (23168 assertions).

The pitch result is unchanged (full render of both songs with the part-way engine of this step; the last change only
re-splits harmonics and residual inside the fade): ornaments 25.1 -> 3.5 c and 59.0 -> 18.0 c median, as v13.

**Left.**
- Song 2's three strong ones: two note starts at 92-101 Hz with the shift already rising (39.9 s, 52.3 s) and one end
  (219.9 s). At 100 Hz three frames are one and a half periods - the low voice needs its own look.
- The weak ones (9-11 x, 9 of the 12 left) sit where the shift changes at its limit (15 c per 5 ms) or in moved
  notes; whether they are heard at all is for the user's ears.
- Seen on the way, not explained yet: the render has fewer impulses than the input everywhere (song 1: 119 -> 62,
  song 2: 169 -> 67). The engine softens the voice's own sharp moments - a candidate for the "artificial" complaint
  (step 4 of the plan).

## Version 14, part 1b (2026-11-22 18:12, "make it stronger"): the residual at the edges, the pulses' sharpness

**The three strong impulses left on song 2** (39.9 s, 52.3 s, 219.9 s). Rendered without the residual's move none of
them is there (no impulse at any voicing edge at all), so they came from the PSOLA of the residual: its first and last
grains of a voiced stretch. Change: over the first and last three voiced hops the moved residual gives way to the
residual as it is (0 at the edge, full after 15 ms).

**The voice's own sharp moments.** The render had about half the input's impulses (119 -> 62, 169 -> 67). Where:
almost all in the moved voice (song 1: 47 of 60 lost; song 2: 101 of 112; consonants 3 and 1), and there the pulse's
peak in the LPC residual is 0.42-0.46 of the input's with the floor around it unchanged. Over all voiced frames
(20 ms, louder than -40 dBFS) the residual's crest falls with the size of the shift - the pulses are blurred more the
further the note is moved. One cause found and fixed: a moved harmonic kept the phase of the harmonic *number* it had,
but it now sits at another place of the vocal tract's response. Change: each moved harmonic also takes the tract's
phase at the place it comes to, less the place it was measured at - the minimum phase of the frame's envelope (folded
cepstrum, 2048 points, quefrencies under 0.6 of a period), after Quatieri & McAulay 1992 (our own code).

**Measured** (v13's engine -> now; the same edit, float, left channel):

| | song 1 | song 2 |
|---|---|---|
| New impulses | 6 -> 3 | 12 -> 7 |
| Of them over 15 x | 1 -> 0 | 5 -> 1 (52.3 s: 52 x -> 18.5 x) |
| Residual crest, render - input, shift 30-80 c (median) | -1.04 -> -0.90 dB | -1.42 -> -1.14 dB |
| Same, shift over 80 c | -1.57 -> -1.21 dB | -2.01 -> -1.32 dB |
| Same, shift under 30 c | -0.61 / -0.74 -> -0.60 / -0.73 dB | -0.69 / -0.87 -> -0.68 / -0.86 dB |
| Band levels in the moved voice, 100 Hz - 14 kHz (six bands) | within 0.04 dB of v13's | within 0.01 dB of v13's |

(With the tract phase the weak count on song 2 went 4 -> 7: three more at 9.2-9.8 x, pulses that are sharper again and
now cross the 9 x line where the input's own sat just under it.)

**Left.** About 0.6-0.9 dB of crest is lost even at small shifts, and single strong pulses (creak, hard starts) are
still flattened to under half: the harmonics are measured over a three-period window, which averages neighbouring
pulses. Next: a shorter or pulse-synchronous window there (the pulse instants of the study's second round), then part
2 (the weighted note centre).

## Version 14, part 2 (2026-11-22 18:28, "go on"): the falsh that was left

**The measure** (`maxdsp/tools/vocalmatch/steady.py`): every 200 ms stretch of the render's own pitch that is voiced
throughout and steady (standard deviation under 15 c), against the nearest semitone of the song's tuning - the same
idea as v13's "off the scale", now a script in the repository. (`vocalmatch_gen real` writes the render's pitch as
after.csv.) On the server the reference's pitch is our tracker's (no RMVPE weights here), so these v13 numbers are
close to but not the same as the earlier ones.

**Tried first, not taken: a steadiness-weighted note centre** (the study's suggestion; `steadyCentre`, research switch
`VM_WCENTRE`). It differs from the centre used now by more than 10 c on 41 % / 48 % of the held notes of the two
vocals - but the result is the same within the noise (stretches over 15 c: 10.7 -> 8.1 % and 11.5 -> 12.1 %; over
10 c: 23.2 -> 26.1 % and 26.4 -> 30.8 %). The centre is not what leaves the falsh.

**Where it is** (the stretches still over 15 c in v13's render, each looked up in its note):
- Song 1: 10 of 12 in notes counted "in tune" (within 8 c of the reference's centre, so left as sung), which sit
  14-20 c off the scale: the reference's centre over the lined-up time takes in its slides.
- Song 2: 12 of 20 in tuned notes whose centre is on its target (median 2 c) while the stretch is 16-29 c off: long
  notes sagging for part of their length. Steady 0.4 (the user's choice for naturalness) leaves 60 % of that.

**Changes.**
- `MatchSettings::scaleToleranceCents` (12): a held note (200 ms and more) that matches the reference but is more
  than 12 c from the song's degree goes onto the degree - up to 35 c only (further off, the degree found may be the
  wrong one). With "Onto the song's scale" on. Moved by it: 10 of 56 "in tune" notes (median 18 c) and 8 of 28
  (median 22 c).
- `MatchSettings::driftCapCents` (10): the slow wander left after Steady is held to about +-10 c by a soft curve
  (5 c stays 4.6 c, 10 c becomes 7.6 c, 30 c becomes 10 c). Small wander keeps the share the user chose.

**Measured** (v13's decisions -> now; engine as in part 1b):

| Steady stretches | song 1 | song 2 |
|---|---|---|
| The vocal before | median 13.5 c, over 15 c 45.3 % | median 18.6 c, over 15 c 59.4 % |
| Off the scale, median | 4.6 -> 4.1 c | 5.8 -> 5.0 c |
| Over 10 c | 23.2 -> 21.7 % | 26.4 -> 22.2 % |
| Over 15 c | 10.7 -> 7.0 % | 11.5 -> 7.8 % |
| Over 25 c | 0.9 -> 0.9 % | 1.7 -> 0.6 % |
| Inside the listeners' window (-10 .. +15 c) | 84.8 -> 87.0 % | 78.7 -> 82.2 % |
| Ornaments vs the reference's shape, median / 90 % | 3.5 / 41.9 -> 3.5 / 45.6 c | 18.3 / 194.9 -> 19.2 / 195.4 c |
| New impulses (float render of the new edit) | 5 (all under 11 x) | 7 (two over 15 x: 16.7, 18.5) |

All 19 vocal cases pass. What the measure cannot say: whether the capped wander still sounds natural - the user's
ears (Steady 0.8 was heard as less natural on 2026-11-10; the cap acts only on wander over about 13 c).

**Left for part 3.** Song 2's melismas (median 19 c, 90 % 195 c) and the 32 ornaments left alone as "another line".

## Version 14, part 3 (2026-11-22 18:51, "go on"): melismas, and right notes that were moved away

**The measure** (`maxdsp/tools/vocalmatch/melisma.py`): over the ornament frames voiced before and after - the
distance of the render's own pitch to the ornament's target, and each frame still over 50 c by its cause.

**What v14 part 2 left on song 2** (1652 frames over 50 c of 4885): 706 in notes kept as sung on purpose (the
ornament is not applied there by design), 472 with the shift at its speed limit (15 c per 5 ms), 455 where the
ornament covers under half of the note (left to the note's tuning), 14 where the shift was as wanted and the render
is elsewhere. So the engine follows; what is asked of it is the limit.

**Found on the way: right notes moved a semitone away.** When one sung note lies over two or more of the reference's
notes, the reference's centre (the median over the lined-up time) falls between them or on the other one. On song 2
12 held notes (8.8 s) the singer had within 45 c of one of the reference's notes were tuned about 100 c away from it.

**Changes.**
- The reference's note for such a note is the one the singer is on: the reference's pitch over the note is cut into
  plateaus (80 ms steady within 25 c); with two or more at least 80 c apart and one within 45 c of the singer - and
  explaining the note at least 25 c better than the median - that one is taken. (Without the last condition two long
  notes of song 1 were handed a plateau 15 c off and pulled 10 c from the scale by the reference's slow line.)
  Research switch off: `VM_NO_PLATEAU`.
- Inside an ornament the shift may change twice as fast (30 c per 5 ms). With the v14 engine it adds no impulse
  (song 2: 7 -> 6). At 60 c: a little better again (below), same impulses; 30 taken until it has been heard.

**Measured** (part 2 -> part 3):

| | song 1 | song 2 |
|---|---|---|
| Notes whose target moved over 30 c | 1 (0.4 s): 79 c from the sung centre -> 15 c | 10 (6.7 s): 95 c -> 12 c |
| Ornament frames (without kept notes), median | 3.5 -> 3.3 c | 10.3 -> 7.8 c |
| Same, 90th percentile | 40 -> 34 c | 107 -> 118 c |
| Same, over 50 c | 8.0 -> 6.5 % | 23.9 -> 20.9 % |
| Steady stretches over 15 c off the scale | 7.0 -> 6.8 % | 7.8 -> 7.9 % |
| New impulses (float) | 5 -> 4 | 7 -> 8 (two over 15 x, as before) |

The speed limit alone, on song 2 (part 2's decisions): over 50 c 23.9 % at 15 c, 19.6 % at 30 c, 18.2 % at 60 c.
(Song 2's 90th percentile rose because the notes that changed their reference note bring their ornament frames into
the count with them: 3956 -> 4134 frames.)

All 19 vocal cases pass.

**Left.**
- Song 2: 589 frames where the ornament covers under half of a note. Looked at: several are notes whose lining-up is
  doubtful, so applying the ornament there blindly is not safe; needs the per-step anchoring of the study's plan.
- 606 frames in notes kept on purpose, 32 ornaments left alone as another line: by design; "Your own way" decides.
- No unit test yet for the plateau rule (the two songs are its evidence so far).

## Version 14, part 4 (2026-11-22 19:15, "good, go on"): ornaments on part of a note

**Unit test for part 3's rule** ("match: one sung note over two of the reference's takes the one the singer is on"):
the reference sings E for 0.6 s then F for 0.3 s, the singer one long F 20 c flat over both - target 6500 with the
rule, 6400 without it (`VM_NO_PLATEAU`), so the test fails without the rule. 20 cases now.

**The ornament pieces inside notes they only partly cover** (left to the note's tuning since v10), sorted by what the
singer does there: song 2 has 63 pieces (11.6 s) - in 31 (5.7 s) the singer's own curve moves 60 c or more and the
way the reference's does (slopes correlate over 0.3), 45 c from the reference's shape; in 6 (1.2 s) the singer holds
flat while the reference moves 100 c or more; 26 other. Song 1: 53 pieces (6.0 s), 41 sung along, none held flat.

**Change** (`MatchSettings::partOrnaments`, on): a piece of 60 ms or more where the singer sings the turn too (the two
conditions above, on the 12 ms curves) takes the reference's shape like any ornament, with 30 ms fades where it meets
the frames left to the note's tuning. A piece where the singer holds the note stays a held note: a turn that was not
sung is not forced on it.

**Measured** (part 3 -> part 4):

| | song 1 | song 2 |
|---|---|---|
| Ornament frames (without kept notes), median | 3.3 -> 2.7 c | 7.8 -> 5.8 c |
| Same, 90th percentile | 34 -> 24 c | 118 -> 99 c |
| Same, over 50 c | 6.5 -> 5.0 % | 20.9 -> 16.1 % |
| Steady stretches over 15 c off the scale | 6.8 -> 5.9 % | 7.9 -> 7.5 % |
| New impulses (float) | 4 -> 3 (all under 10 x) | 8 -> 6 (one over 15 x: 52.3 s, 18.5 x) |

**v13 -> v14 so far, both songs** (server runs, the reference's pitch by our tracker; v13 = the first run of this day):

| | song 1 | song 2 |
|---|---|---|
| New impulses | 6 -> 3 (over 15 x: 1 -> 0) | 12 -> 6 (over 15 x: 5 -> 1) |
| Steady stretches over 15 c off the scale | 10.7 -> 5.9 % | 11.5 -> 7.5 % |
| Inside the listeners' window (-10 .. +15 c) | 84.8 -> 88.1 % | 78.7 -> 82.1 % |
| Ornament frames over 50 c (without kept notes) | 7.1 -> 5.0 % | 23.8 -> 16.1 % |
| Same, median | 3.5 -> 2.7 c | 10.2 -> 5.8 c |
| Held notes moved away from the reference note the singer was on | 1 -> 0 | 10 (6.7 s) -> 0 |
| Residual crest at shifts over 80 c (pulse sharpness) | -1.57 -> -1.21 dB | -2.01 -> -1.32 dB |

**Left.** Song 2: 371 frames in pieces that do not pass the two conditions, 253 at the speed limit (60 c per 5 ms
measured, waiting for the user's ears), 609 in notes kept on purpose; the impulse at 52.3 s; irregular pulses still
flattened (the residual is not moved in step with the harmonics).

## Version 14, part 5 (2026-11-23): cleaning by the song's key; the key from the backing track (begun)

The user (2026-11-23 00:54 - 01:00): find the song's tonality and clean by it too; read it from the backing track
("minus"); make a plug-in for the backing track that finds the key and helps the cleaning - and the tempo as well.

**What there was.** The key (Krumhansl-Kessler on the pitch track), the tuning and the scale's degrees in cents came
from the reference only; tuned / kept / harmony notes go onto them (targets 1-3 c off the scale). Not used: notes
where the reference is silent - 15 notes (1.1 s) and 30 notes (3.4 s) on the two songs, 34 / 28 c off the semitone,
left as sung - and no key at all without a reference.

**Changes (0.1.82).**
- `MatchSettings::tuneByKey` (on): a note where the reference is silent goes onto the song's degree, or its own
  semitone, by the rule for notes sung their own way - never more than 50 c. Its slow wander is taken out too.
- `MatchAnalysis::keyFromVocal`: a reference with under 5 s of voice (silent, or none) - the tuning, the key and the
  learned scale are read from the vocal itself, and every note is cleaned by them.
- Unit test (21 vocal cases): notes past the reference's end land on the scale and stay as sung with the switch off;
  with a silent reference the key of the test melody is found on the vocal (C major) and its held notes land on it.

**Measured on the two songs, with no reference at all** (a silent file as the reference; steady stretches against
the tuning found on the vocal): the key found is the same as with the reference - Bb minor, C# minor (tuning +4.4 /
+3.4 c). Steady stretches over 15 c off the scale: 38.7 -> 16.2 % and 59.4 -> 16.3 % (with the reference: 5.9 and
7.5 %). With the reference the numbers are as in part 4 (the notes without a reference are few).

**The key from a backing track: `maxdsp/KeyFinder.h`** (ours, after Fujishima 1999, Gomez 2006, Krumhansl-Kessler
1982): spectral peaks 65 Hz - 2.1 kHz in 0.19 s frames, a histogram of the octave in cents, the tuning read from it,
twelve pitch classes, the best major or minor key and how far it is ahead of the next. It can be fed block by block
(a plug-in) or a whole file. Half of a peak that may be a lower peak's third or sixth harmonic counts as that lower
note, all of one that may be its fifth harmonic (within 8 c).
- Unit tests (3 cases, 56 assertions): chord progressions with a bass and hats, major and minor in four keys at
  44.1 and 48 kHz - all named right; tuned +35 / -40 / +12 c - the tuning within 4 c; block by block the same.
- Real backing tracks: **not measured - none at hand.** On the four solo voices of the two songs (keys known) it
  named one right and three a fifth high with the right key second: a voice's third harmonic reads as a fifth. Two
  remedies were tried (harmonic-spread key profiles; a "one voice alone" frame rule): each fixed the voices and broke
  the chords, so neither is in. For a voice alone the pitch-track key above stays the one in use.
- Tool: `maxdsp/tools/keyfinder/keyfind.cpp` (a raw mono float file in, the key whole and per window out).

**Next.** The plug-in for the backing track - mockup `design/max_guide_plugin.png` ("Max Guide": the key, the notes
the song uses, the tuning; the tempo and beats from `maxdsp::beat`; switches that hand both to Match to Reference),
to be coded once the look is approved; the finder checked on the two songs' real backing tracks; the beat used for
the vocal's timing where there is no reference to time against.

## Max Rebuild (research, 2026-11-10)

The user: "remake the badly sung places with the models - the letters and the timbre are there". A badly sung frame
(a big pitch move, 40 -> 120 c ramps the mix from 0 to 1, or the pitch tracker unsure while the frame is voiced: cracks,
strain) gets the timbre the singer has on the same sound, at about the same pitch, where he sings it well: the k = 4
nearest frames of the same take by the content features (ContentVec, layer 9; frames within +-2 semitones of the new
pitch, nothing from +-200 ms around), their harmonic envelope averaged in power and level-matched to the frame. The
engine (C) takes in the difference at the mix; the residual (consonants, breath) stays the frame's own. Technique:
kNN-VC (Baas, van Niekerk, Kamper 2023) and RVC's retrieval index, without a trained network. Tool:
`maxdsp/tools/vocalmatch/neural/rebuild.py`; engine: `TimbreTrack` (PitchShifter.h), `MatchSettings::timbre`.

| Measure (vocal_1, natural settings) | Value |
|---|---|
| frames rebuilt (any mix) / over 0.5 for 150 ms or more | 124 s / 68 places, 17.6 s |
| neighbours: content similarity (cosine, median) / pitch from the target (median) | 0.734 / 0.49 semitones |
| leave-one-out, 1334 well sung frames, envelope error 0-5 kHz vs the real one: moved from 1-3 semitones away (the engine alone) | median 3.89 dB |
| the same, the model (same sound at this pitch) | median 2.61 dB, better in 81 % |
| the same, the model without the pitch condition | median 2.74 dB |
| render difference to the natural render without it | -18.8 dB (431 of 2789 100 ms blocks change by more than -20 dB) |
| new impulses (clicks2.py, vs the original): climax 1 / climax 2 | 4 / 7 (without: 6 / 5) |

Method of the leave-one-out check: `rebuild_check.py` (every 2nd well sung frame, 1500 drawn, seed 1).

### Max Rebuild in the app (2026-11-10)

- `src/Neural.h` `Neural::ContentVec`: the two ONNX files from `cv_onnx.py` (our own ONNX writer from the published
  architecture; weights read by `ptread.py`, no pickle run). Checked: the ONNX model against the numpy reference, 30 s:
  cosine 1.000000, largest difference 3.3e-5; a run padded past the audio with the frame mask: cosine 1.000000 (without
  the mask 0.93 median - why the mask is there). The app's runs (1800 frames, 150 of context) against the numpy runs on
  75 s: cosine median 0.99988, 1st percentile 0.938 (the runs' context differs at their edges). Note: the whole 75 s in
  one attention gives other features (median 0.88 against both): the model is used in runs, as RVC does.
- `maxdsp/src/vocal/Rebuild.cpp` `buildTimbre`: the C++ of `rebuild.py`; on vocal_1 the correction against Python's,
  frames rebuilt at over 20 %: median 0.40 dB (90 %: 1.27 dB), the correction itself median 3.9 dB. Tests: 2 cases.
- Panel: VOICE > Rebuild (AI), on when the model is there; FEEL card (Expression; its vibrato part 0.43 x).
  Design: `design/match_reference_rebuild.png`.

## Max Voice (research, 2026-11-10): the reference's performance in the singer's timbre

The user: the vocal given is always the same song as the reference; take the performance from the reference and keep
the singer's own timbre - better than RVC / kits.ai, whose letters come out wrong. `buildVoiceTimbre` (Rebuild.h): every
voiced reference frame gets the envelope the singer has on the same sound (ContentVec layer 9, each take's mean off) at
about the same pitch (k = 4, +-2 semitones), level-matched, mix 1; the harmonic engine sings the reference with it. The
pitch, timing, dynamics and consonants are the reference's own (nothing is generated), so the letters cannot change.
Tool: `vocalmatch_gen voice`; measure: `/tmp/claude-0/voice/measure.py` method below.

| vocal_1 (the timbre) + reference.wav (the performance), 279 s | Value |
|---|---|
| frames given the singer's timbre / the singer's pool | 23757 / 21135 |
| neighbours: content similarity / pitch from the target (median) | 0.748 / 1.05 semitones |
| letters: ContentVec L9 of the output against the reference, voiced frames, cosine median (10th percentile) | 0.932 (0.820) |
| the same scale: the reference against itself 20 ms later | 0.921 |
| timbre: long-term average spectrum (1/3 octaves, 150 Hz - 8 kHz), RMS difference to the singer: the reference / the output | 4.56 dB / 2.12 dB |
| new impulses (clicks2.py), 1:55-2:55 | 1 (1.0 a minute) |

### v2 (275): "too much of the reference's timbre, like two voices mixed"

Two things were still the reference's: the pulse shape (each harmonic's phase against the fundamental's - the glottal
pulse and how the voice "buzzes") and the residual inside the tone (breath, noise: what the harmonics leave). Now:
- the pulse: the same k neighbours' relative phases, averaged as unit vectors (their agreement is the length, so where
  the singer's frames disagree the reference's own stays), over 25 ms; the engine turns each harmonic toward it by mix;
- the residual of voiced frames: coloured by the same correction (STFT 1024 / 75 %, -24..+18 dB per bin) and set to the
  singer's level of breath in the tone (median of both takes, every 4th frame; here -4.8 dB). Unvoiced frames - the
  consonants - stay bit for bit, so the letters stay the reference's.

| 1:55-2:55 unless said | reference | singer | v1 | v2 | v2 without the pulse |
|---|---|---|---|---|---|
| breath / noise in the tone, median dB under the frame | -19.9 | -25.2 | -23.5 | -24.1 | -25.2 |
| pulse shape: mean angle to the singer's (harmonics 2-10, relative phase, mean over the stretch) | 106 deg | 0 | 105 deg | 15 deg | 106 deg |
| LTAS RMS difference to the singer / to the reference (whole song) | 4.56 / 0 | 0 / 4.56 | 2.12 / 3.29 | 2.12 / 3.86 | 2.10 / 3.85 |
| letters: ContentVec L9 cosine to the reference, median (10th pct), whole song | 1 | - | 0.932 (0.820) | 0.892 (0.742) | 0.922 (0.795) |
| new impulses (clicks2.py, against the reference excerpt) | - | - | 2 | 3 | 3 |

The pulse lowers the ContentVec cosine by 0.03: ContentVec layer 9 still carries some of who sings, so part of this is
the voice changing, not the letters; which is which needs a listening test (the consonants themselves are untouched).
Tool switches: `VM_NO_PULSE=1`, `VM_NO_RESID=1`. Test: "voice: the singer's pulse shape and breath (275)".

## Version 14, part 6 (2026-11-23 04:18): left-over falsh on "Qizim" (user: "a little falsh is still there")

Song: the user's own (vocal 4:42 against a KITS reference vocal, minus mp3; files in his Desktop/vocals). Whole-song
run, 44.1 kHz float, steady.py against the song's tuning (+1.7 c), impulses.py on the render.

Cause found, by listing the worst steady stretches: notes both voices sing 36-45 c off the scale (the singer and
the reference agree, so "in tune") were left, because the in-tune move was capped at 35 c. Others: a long way into a
note (0.7 s) counted as steady; the 12 c tolerance and 10 c drift cap let 6-12 c stay.

| Settings | steady over 15 c | over 25 c | inside -10..+15 c | new impulses |
|---|---|---|---|---|
| v14 (cap 35, tolerance 12, drift 10) | 7.8 % | 1.7 % | 86.8 % | 21 (4.5/min) |
| cap 45 | 6.4 % | 0.3 % | 87.5 % | 21 |
| cap 45, tolerance 6, drift cap 5 | 4.8 % | 0.3 % | 89.4 % | 21 |
| cap 45, tolerance 4, drift 4, steady 0.6 | 5.1 % | 0.3 % | 89.4 % | 19 |

New defaults: `scaleCapCents` 45 (new), `scaleToleranceCents` 6, `driftCapCents` 5. Steady stretches over 10 c stay near
19 % in every row: not moved by these knobs (they are mostly 10-15 c; not looked at further). Unit tests: 22 cases
pass. Not listened to by the author; the user's ears decide.
