# Match to Reference: what the published work says (study, 2026-11-22)

The user (2026-11-22 17:14, 17:16): left-over falsh, crackles, melismas and the artificial sound all bother; study how
Melodyne cleans a voice and how Revoice Pro brings a vocal to a reference - the algorithms, from the scientific side.

**What was read.** Only published material: the makers' manuals and one review (what the products do from outside),
two Synchro Arts patents (the method itself, in the patents' own words), and four papers. Nothing was taken from the
products themselves (no code, no disassembly, no panel artwork). What follows is in our words; what a source does not
say is marked as not said. Our own numbers are from docs/match_reference.md (v13); nothing new was measured here.

## 1. Melodyne (manual + Sound On Sound review of version 5)

The algorithm is not published; these are the stated behaviours.

- **A note's pitch has three parts**, each with its own tool: the centre, the *modulation* (fast, usually meant:
  vibrato, trills) and the *drift* (slow, usually not meant). Each is a percentage: 100 % as sung, 0 % a straight
  line. Both at 0 % is called an unnaturally flat monotone by the manual itself.
- **The centre is weighted musically** (version 5). Before, it was the average of the note's pitch curve, and a note
  that drifted stayed out of tune in places after it was put on the grid. Now the part of the note that decides the
  heard pitch weighs more (the review's example: a quiet sharp tail is ignored, the loud start decides).
- **Noise-like parts are found and left alone**: s, ch, k, t and the breaths between words. Pitch, formant and time
  edits touch only the pitched part; consonants are neither shifted nor stretched. Mixed sounds are said to be
  handled too (how is not said).
- Formants: not on the pages read.

## 2. Revoice Pro (Synchro Arts patents US 7,825,321 and US 12,334,104)

**US 7,825,321 (pitch of a new take from a guide).**
- Both signals: spectral-energy features (filter bank) every 10 ms, level and noise compensated; a pattern matcher
  gives a time path with a point every 10 ms.
- Pitch every 10 ms, window 2.5-3 times the longest period, a 3-point median then an average; unvoiced and silent
  frames have no pitch.
- The guide's pitch is brought onto the new take through the time path; the correction is the ratio of the two,
  computed only where both are voiced, with one octave factor for the whole signal (or the option to keep the new
  singer's own range).
- The ratio is low-pass filtered, interpolated to the shifter's frames and filtered again; the shifter is a
  time-domain overlap-add one working at the pitch period; time edits are pitch-synchronous in voiced sound.

**US 12,334,104 (granted 2025: which parts may be matched at all).**
- Frames are classed by level and voicing against a per-frame threshold from the noise floor and dynamic range.
- *Matchability*: a frame is matchable when guide and dub agree (voiced with voiced); a 3-frame median; unmatchable
  runs under 0.5 s are bridged; ranges are widened by 0.25 s for the aligner.
- In the alignment the distance is set to zero where either side is unmatchable, so a gap in one take does not drag
  the path.
- Pitch has four levels per frame: 0 no pitch in the dub (nothing done); 1 no pitch in the guide (tune to a scale);
  2 both, more than 50 c apart (likely a harmony: tune to a grid, or keep a musical distance); 3 within 50 c (match
  the guide). The same median and gap closing (0.1 s).
- Not said in the parts read: octave handling in detail, vibrato, how the borders between sections are smoothed.

## 3. Papers

- **BERT-APC** (arXiv 2511.20006). The heard pitch of a note is a learned weighted average that gives transitions
  and fluctuations little weight: 94.3 % of notes within -10 / +15 c of hand labels, against 89.2 % for a weighted
  median and 76.9 % for the plain average. One shift per note, so vibrato, bends and slides stay; rendered with
  TD-PSOLA. Listeners gave expression the same score as the commercial tools.
- **KaraTuner** (arXiv 2110.09121). A link from the notes straight to the output pitch made breaks at note
  transitions; glides and vibrato should come from the voice, the notes are only the backbone. The DSP shifters
  were more exact in pitch (17-19 c) than the neural ones (38-69 c) but scored lower in sound.
- **Restoration after shifting** (arXiv 2601.10345). The artifacts of classical shifters (formant moves, robotic
  colour, phasiness, buzz) grow with the size of the shift; a small diffusion model trained on shift-up /
  shift-back pairs repairs them. Research only for us (models, their licences, speed).

## 4. Where v13 differs, by complaint

| Complaint | v13 today | What the sources do | For v14 |
|---|---|---|---|
| Falsh left | note centre = median; slow line "Steady 0.8"; second pair: held notes 28.8 % over 20 c | weighted centre; centre / drift / modulation apart; four matchability levels | weighted centre (level x steadiness, transitions out); three separate amounts; frame matchability as a second opinion on the note model |
| Crackles | F0 cleaned, shift at most 15 c per 5 ms, harmonic + residual engine; 1.5-2.3 new impulses a minute | correction only where both are voiced, filtered twice; noise parts untouched; edits at the pitch period | each remaining impulse located and classed (voicing edge / tracker slip / onset); harmonics faded in and out over periods; mixed frames shifted only below the highest voiced frequency |
| Melismas | ornament target through the time path; second pair median 27 c, 90 % 257 c | frame path + filtering (patent); notes as backbone, the voice's own movement kept (papers) | the steps of a run anchored one by one (step instants in both takes), the shape between them the reference's; a run the singer did not sing is not forced on a flat note unless asked |
| Artificial | 35 ms ramps between notes; WSOLA warp over everything | one shift per note; modulation 100 %; consonants never stretched | the singer's own glide scaled to the new interval instead of a ramp; modulation kept by default; the timing warp only in steady voiced sound |

Also for the alignment: zero distance where one take is silent (a breath or gap in one take only), as in the 2025
patent's idea - ours has open ends but no such rule inside.

## 5. New measures (so "better" is a number)

- Notes whose weighted centre is within -10 / +15 c of the target (the papers' tolerance), per song.
- New impulses per minute, with each one's class.
- Modulation kept: vibrato rate and depth of the render against the input inside held notes.
- Consonants: level and length of the noise parts, render against input (must be equal).
- The user's ears on both songs: the numbers only say where to listen.

## 6. Limits

- Patents are public to read, but US 12,334,104 is in force and US 7,825,321 may still be; what we take are general
  ideas also found in the open literature (weighted note centres, voicing gates, alignment by dynamic programming),
  written our own way. Not legal advice - a patent check belongs to the list before selling (TODO 345).
- Melodyne's inner method stays unknown; only its behaviour is copied as a goal, not its code or look.
- A neural repair stage is a later research step, not part of v14.

## 7. Second round (2026-11-22 17:23): pulse instants, and what the ear accepts

**Where the voice's pulses are** (Drugman et al., "Detection of glottal closure instants from speech signals: a
quantitative review", arXiv 2001.00473; speech, six databases).
- Five published methods compared. SEDREAMS: a mean-based signal that swings at the pitch period marks short
  intervals, the largest step of the LPC residual inside each is the instant. Found 98.1-99.3 % of the instants,
  0.30-0.45 ms timing error, almost unchanged down to 0 dB noise, good in reverb, fast version ~5-7 % of real time;
  the authors recommend it for unknown conditions. YAGA equal on clean speech; DYPSA gets false alarms in noise and
  reverb; the zero-frequency resonator is the steadiest in reverb but depends on the speaker.
- For us: the residual's PSOLA and the timing warp cut at pitch marks; marks placed on these instants instead of on
  waveform peaks is the published way to keep cuts out of the pulse. The same authors' test on singing voices
  (hal-00923964) could not be opened (the site refused the reader); to read before the method is chosen.

**What listeners accept** (Larrouy-Maestri et al., "The evaluation of vocal pitch accuracy: the case of operatic
singing voices"; it also cites Sundberg 1996 and Vurma & Ross 2006).
- Experts: a tolerance zone of about 10 c overall, wider for some tones; single intervals 20-25 c off were sometimes
  still taken as in tune.
- Vibrato extent and rate, tempo and register change how deviations are judged - the interval error alone did not
  explain the ratings.
- For us: a held note's weighted centre within about 10 c is the goal; a fixed "20 c" line for every frame counts
  errors the ear does not hear (inside vibrato, in fast notes). The -10 / +15 c window of section 3 fits this.

## 8. Melodyne as a tool the user owns (2026-11-23): what it can do for us, checked

Checked in our own tree and in Celemony's help pages, not assumed:
- ARA (ara_sdk/ARA_API/ARAInterface.h): a host can ask a hosted plug-in for one transformation only - time-stretch
  (plus content-based fades). There is no pitch request. Content a host can READ from the plug-in: notes (frequency,
  pitch number, start, duration, volume), tempo entries, bar signatures, tuning, key signatures, chords.
- Our host code already reads Melodyne's notes (tracktion_ARAFileReader: playback-region, audio-modification - that
  is, AFTER its edits - and audio-source notes; `getAnalysedMIDISequence`) and already asks it to analyse tempo and
  bars; it already hands the project's tempo, key signature and chords to it.
- Melodyne's Quantize Time macro has a groove reference "Track": another track's (or plug-in instance's) notes set
  the targets - a vocal timed to a reference vocal, by its own engine.
- Its Key Track has "Analyze Key", its Chord Track "Analyze Chords" (on command, over the open tracks).
- Not confirmed: that its Scale Editor opens Scala (.scl) files (remembered, no page found) - to try on the Mac.

**The hybrid this allows (reference-based, most of the sound moved by Melodyne's engine):**
1. Timing in Melodyne: Quantize Time, reference = the reference vocal's track.
2. Pitch, the plain part, in Melodyne: Correct Pitch with the song's key (from Max Guide through the project's key).
   Every note that is simply off lands on its degree - for most notes the same degree the reference has.
3. Our Match to Reference on that result: it leaves a note already on its target bit for bit, so it only moves what
   is still different from the reference - a wrong degree, a melisma's shape - and what Melodyne did stays as it is.
To measure before any code: the user does 1 and 2 on one song and exports; we run 3 and compare the three results
(ours alone, Melodyne alone, the hybrid) with the measures of this document.

**Without clicks (code):** its notes as a second opinion for our note split, and as a check of what its pass did;
its tempo reading of the backing track beside Max Guide's; our timing warp rendered by its time-stretch through
ARA (many short playback regions - quality at the joins unknown: an experiment).

**As a yardstick:** controlled exports (the whole vocal +100 / -100 c; its macro at 100 %) against our engine on the
same edits; its detected notes (MIDI export) against our note split.

**To settle before selling (TODO 345):** what its licence says about measuring its output for a product of ours -
not legal advice.

## Sources
- https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_MacroTiming?env=logic
- https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ChordTrackAndDetection
- https://arxiv.org/pdf/2001.00473
- https://orbi.uliege.be/bitstream/2268/160709/1/MP_Manuscript_operatic_voices.pdf

- https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolModulationDrift_2
- https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_AudioAlgorithms
- https://www.soundonsound.com/reviews/celemony-melodyne-5
- https://patents.google.com/patent/US7825321
- https://patents.google.com/patent/US12334104
- https://arxiv.org/pdf/2511.20006
- https://arxiv.org/pdf/2110.09121
- https://arxiv.org/pdf/2601.10345
