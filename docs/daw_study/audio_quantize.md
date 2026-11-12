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
