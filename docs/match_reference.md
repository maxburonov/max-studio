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
