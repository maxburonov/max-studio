# Audio quantize - four DAWs and ours (308 / user 2026-11-12 12:58)

Ableton: watched in Live 12 Suite trial (Windows, 12:59-13:02) on the demo vocal: Warp on -> right-click the waveform ->
Quantize Settings -> Apply; undone after (Edit menu showed "Undo Quantize Audio", then "Undo Change 'Warped'").
Logic, Reaper: read (Apple / Cockos pages, Sound On Sound) - the Mac was off. Pro Tools: from its documentation earlier.
Nothing here is measured (sound quality of each method not compared yet).

## What each does
| | how | settings | gaps | multitrack |
|---|---|---|---|---|
| Ableton | warp markers on every transient, moved to the grid, audio stretched between | grid 1/4 1/8 1/16 1/32, triplets, Amount %; works on a selection in the clip | none (stretch) | - |
| Ableton groove | Extract Groove from a clip; Groove Pool applies it to warped audio too | Base, Quantize, Timing, Random, Velocity, global amount | none | - |
| Logic | Flex Time per track; transient markers; region Quantize | Q-Strength, Q-Swing, Q-Range (only hits near / far from the grid) | Slicing: none stretched, gaps; other modes stretch | Quantize reference track, grouped drums move together (phase-locked) |
| Reaper | Dynamic Split (D): split at transients OR write stretch markers; then Quantize item positions / Snap stretch markers to grid | transient threshold, min slice length, pads, fades; only inside a time selection | split: Fill gaps action; markers: none | split selected and grouped items |
| Max Studio now | Tools::quantizeAudio cuts the clip at hits and moves slices to the grid; Warp to grid; Word Stretch markers by hand | grid = the current grid, strength 1.0 and sensitivity 0.5 fixed in the UI | slices: gaps / overlaps | none |

Ableton seen: on a sung vocal every transient got a marker, inside words too (dozens per phrase) and all went to 1/16.

## What we lack (proposals, the user decides)
1. A quantize panel: grid (incl. triplets), Strength %, Swing, Range (only hits close to / far from the grid), transient
   sensitivity, minimum slice length - our function already takes strength / sensitivity. Small-medium.
2. Two methods to pick: slice (drums; no stretch) + fill gaps / short crossfades, or stretch markers (vocals, bass;
   no gaps) built on our Word Stretch markers. Medium.
3. Only inside the selected time range (fills left alone). Small.
4. Drums: one reference track, all the drum tracks cut / moved at the same places (phase stays). Larger.
5. Groove from audio and onto audio (now only MIDI). Medium.
6. Vocals: words, not every transient - a hit per word / syllable start (our Word Stretch already finds words), so a
   vocal is not chopped like Ableton did. Our own idea; needs a null / listening test.

## Logic Flex - the one users call the best (user 13:03) - what to take and how to check it
Read (Apple guide): click in the upper half of the waveform = one flex marker (on a transient if near one); lower half =
three markers (the click + the previous and next transients), so dragging moves one note and stretches only between
its neighbours; a marquee + click = markers at the borders (+ the outer transients); a marker can be dragged onto a
transient of another track (align a double to the lead); double-click deletes; "delete manually created" keeps the
quantize ones; Slice at transient / flex markers. Modes: Monophonic (vocals / bass, "percussive" keeps the attack),
Polyphonic (phase vocoder), Rhythmic, Slicing (no stretch), Speed, Tempophone; stretch shown green / orange / red.
Ours: Word Stretch already makes three markers on a click (word + neighbouring transients) - Logic's way.
Missing for us: one marker on an upper-half click, marquee markers, drag a marker onto another track's transient,
the stretch-amount colours, per-track mode (monophonic / polyphonic / slicing), delete-only-manual.

Test on the Mac (Logic + Max Studio, the same vocal, 48 kHz):
1. One word moved +30 ms and +80 ms (three-marker drag) in Logic Flex Monophonic and in our Word Stretch; renders.
2. The whole phrase quantized to 1/16 at 100 % and 60 % in both.
3. Measured: the untouched parts null against the original (dB); the moved word - onset smear (attack time 10-90 %),
   spectral flux around the edit, formant shift; plus a blind A/B the user listens to.
Then take what Logic does better into our stretch (method, not code).

## 4/4 loop -> 6/8 (user 13:03: Logic does this with good quality)
The way: transients found, each 16th of the straight bar moved onto the triplet / 6/8 positions (quantize to 1/8
triplets or a swing / 6/8 groove) with Flex stretching between them (Slicing for drums keeps the hits untouched).
Ours: the built-in "6/8" groove exists but only for MIDI (src/Groove.h). Proposal: the same groove applied to audio -
hits found, each moved to its 6/8 place, stretched between (or sliced for drums), with a strength %.
Mac test: one 4/4 fill loop -> 6/8 in Logic and in ours; measured hit timing against the 6/8 grid (ms), attack kept
(10-90 % rise), and a blind A/B.

## Measured 2026-11-12 13:30: stretch quality, Ableton Live 12 vs ours (vocal, x1.25 longer)
Source: Core Library "Vocal Patience Main.wav", rendered by Live (44.1 kHz, 32-bit, warp off = reference R0, and each
warp mode at the clip tempo and at 68.95 BPM = x1.25). Ours: the engine's own stretcher code run offline on R0
(maxdsp/tools/stretch_harness.sh). Measure: maxdsp/tools/warp_measure.py - spec_db = log-spectrum distance at the
linearly mapped time (timing errors count), dtw_db = the same after DTW alignment (timing taken out), onset_keep =
attack sharpness vs the reference. Simple models; a listening A/B goes with them.

| | spec_db | dtw_db | onset_keep | 1:1 null vs R0 |
|---|---|---|---|---|
| Live Complex Pro | 1.58 | 1.24 | 1.12 | -38.2 dB |
| Live Complex | 1.67 | 1.30 | 1.13 | -38.2 dB |
| Live Tones | 2.15 | 0.93 | 0.97 | -1.2 dB |
| Live Texture | 1.94 | 1.58 | 0.88 | bit-exact |
| Live Beats | 7.00 | 1.77 | 1.23 | -17.2 dB |
| ours Soloist (before) | 3.76 | 1.39 | 0.98 | -4 dB |
| ours Soloist (fixed) | 2.05 | 1.41 | 0.98 | bit-exact |
| ours Polyphonic (Signalsmith) | 2.64 | 1.81 | 0.73 | bit-exact |
| ours Polyphonic light | 2.88 | 1.90 | 0.77 | bit-exact |
Pitch kept by all (median f0 0.0 cents); lengths 1.250 (Beats 1.252).

Found and fixed: Soloist picked the edge of its search (-12.5 ms) wherever the audio was quiet (all similarities 0),
so words after a pause landed up to 12.5 ms early and a 1:1 clip was not the source. Now the ideal place wins unless
another matches clearly better, and quiet input keeps time. Timing error dropped (spec_db 3.76 -> 2.05) and 1:1 is
bit-exact; quality with timing taken out unchanged (1.39 -> 1.41).
Still behind Live Complex Pro in timing (2.05 vs 1.58); our polyphonic mode smears attacks (0.73).
Next: timing-error measure in ms from the DTW path; Soloist timing (smaller search near the ideal, transient lock);
Signalsmith attack keeping (transient pass-through); listening A/B (outputs warp_ab/*.wav).

### 13:45 timing in ms + Soloist tuned
Timing error = reference onsets mapped by the ratio vs the nearest onsets of the stretch (constant offset removed),
median / 90th percentile, x1.25: Live Complex Pro 4.4 / 11.1 ms, Complex 4.2 / 11.0, Tones 7.9 / 17.6;
ours Soloist before 8.5 / 36.9, after the quiet fix 5.0 / 12.9, Signalsmith 8.8 / 21.1.
Soloist drift penalty (a place far from the ideal one pays 0.1 x distance / search range) tuned at x0.8 / 1.25 / 1.5
(penalty 0 / 0.02 / 0.05 / 0.1 / 0.2 / 0.4 / 1.0 tried): 0.1 kept - x1.25 spec_db 2.05 -> 1.56 (Live CP 1.58),
timing 4.2 / 10.9 ms (Live CP 4.4 / 11.1), dtw quality 1.41 -> 1.44 (Live CP 1.24); x0.8 spec 2.16 -> 1.72, dtw 1.57 -> 1.54;
x1.5 spec 2.20 -> 1.86, dtw 1.66 -> 1.70. Higher penalties drift back to plain overlap (dtw worse at x1.5). 1:1 still bit-exact.
Left: pure sound quality (dtw 1.44 vs Live CP 1.24) and the polyphonic mode's attacks (onset_keep 0.73).

### 14:30 where Soloist still differs (user 14:27: "our Soloist was a bit bad before")
Per band (log-spectrum distance after local alignment, x1.25; maxdsp/tools/warp_bands.py):
Live Complex Pro low (60-300 Hz) 2.07, low-mid 1.19, high-mid 0.85, high (5-16 kHz) 1.08;
ours Soloist 2.59 / 1.24 / 0.85 / 1.41; Signalsmith 2.96 / 1.67 / 1.16 / 1.64.
So in the voice band ours equals Complex Pro; the gap is the lows and the air / breath / s band.
Tried, no change by these measures (so not kept): a 1:1 copy at attacks (no repeated attack, lag given back after,
threshold 2 / 4 / 8x, at x1.25 and x1.5); similarity window hop / 1.5 hop / frame. Frame 20-50 ms, overlap 50 / 75 %
also flat (earlier). Next needs ears or the user's own vocals: is the gap audible, and on which sounds.

### 15:50-16:2x 4/4 -> 6/8 with our own algorithm (user: "try it on a vocal or a drum fill")
Tool: maxdsp/tools/sixeight.py (our transient finder ported 1:1, QuantizeGrid, markers, the engine's stretchers run
offline by stretch_harness in a new warp-marker mode). Material: a 2-bar drum groove + 16th fill made here (90 BPM,
known hit times; the Ableton loop render came out silent and the Windows windows kept getting in the way) and the
Live vocal (its phrasing does not sit on a straight grid: onsets ~random against 86 BPM, so it only shows the sound).
| method | stretcher | hits where meant (median / 90 %) | bar-1 eighths after |
|---|---|---|---|
| each hit onto 1/8 triplets (warpToGrid, the 308 "6/8 feel") | Signalsmith | 30 / 136 ms | scattered |
| same | Soloist | 48 / 80 ms | scattered |
| by the beat (2nd eighth -> 2/3, the rest follows) | Signalsmith | 12 / 25 ms | 0 / .67 / 0 / .67 ... |
| same | Soloist | 10 / 35 ms | 0 / .67 / 0 / .67 ... |
Why the first fails: 60 hits in 2 bars, many fall on one triplet line, 27 markers left with very short pieces; the
stretchers cannot follow such fast changes. -> the app's 6/8 action is now Warp::toSixEightFeel (by the beat);
the per-hit triplet warp stays as "Warp Transients to 1/8 Triplets" (sparse parts). Listening files sent (six_eight/*).

### 16:30 real fills (KSHMR Short Fill 01-11, 100 BPM, given by the user) - 6/8 and tempo +-10 / +-20
Onsets of the original, mapped where they should go, vs the onsets of the result (constant offset removed), all 11:
| | Polyphonic (Signalsmith) | Beats (SoundTouch) |
|---|---|---|
| 6/8 100 BPM | 6.7 / 14.7 ms, attack kept 0.48 | 21.2 / 42.0 ms, 0.55 |
| 6/8 80 / 90 / 110 / 120 | 2.5-9.8 / 17.9-27.5 ms, 0.49-0.56 | (80) 15.2 / 47.7, (120) 13.4 / 32.9 ms, 0.50-0.62 |
| 4/4 80 / 90 / 110 / 120 | 0.9-1.5 / 2.5-4.4 ms, 0.52-0.55 | (80) 5.9 / 13.6 ms, 0.63 |
Polyphonic keeps time far better; Beats keeps the attacks a little better but does not follow changing marker speeds.
Weak point for drums: attacks come out about half as sharp (vocal at x1.25: 0.73; Live Complex Pro on the vocal 1.12).
Next for drums: keep the attacks (transients passed through / phase reset at hits in the Polyphonic mode).
SoundTouch (LGPL-2.1, already vendored in the engine) added to stretch_harness for this comparison.
