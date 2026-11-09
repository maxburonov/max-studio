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

## Limits

- **Synthetic training data.** Real singers will make cases the model has not seen. A wrong note sung by mistake
  (more than a semitone) looks like one on purpose; the user switches it by hand.
- **No Timing control yet.** The mockup's Timing (moving note starts) is not built. Only pitch moves.
- **Clips with processing are refused.** The clip must not be stretched, warped, looped, reversed or pitched.
