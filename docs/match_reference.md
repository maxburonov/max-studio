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
