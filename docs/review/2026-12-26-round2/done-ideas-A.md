# done-ideas-A: the six small features of ideas-A.md (2026-12-26, branch idA)

One commit each. Measured on Linux with small programs that link this tree's code (the loop-back recording device of app-1.md, the 0.1.184 objects, the changed engine unit compiled again). The app itself was not built or run; nothing ran on a Mac.
Syntax check (main and engine): clean.

## 1. A new take mutes the old one under it (ideas-A 1)
What: when an audio recording stops, the older audio clips of that track are cut at the take's edges and the part under it is muted (`ArrangeComponent::muteUnder`), in the step "Recording". MIDI, clips that are muted already and moved clips are not touched.
While recording the track's old clips are silent where the take runs, and only there; the engine hook for that existed but muted the count-in, the pre-roll and the time around a punch too, and did nothing on a track that keys a side-chain: both changed.
Setting: Settings > Recording > Takes > "A new take mutes the old one under it", on. With "Overlapping clips: layer them" off the old part is cut away, as before (app-1-12).
Try: record 5 s, R again at the same place: only the new one is heard, the old one is grey; W on it brings it back; one Undo takes back both.

case (old clip 0-20 s) | old clip heard while recording (blocks of 11 ms) | muted after | one Undo
---|---|---|---
from stop at 4 | only the first block, fading out | 4.000-6.468 = the take | whole again
count-in 1 bar | in the count-in, to 3.99 | the take | whole
pre-roll 1 bar, R at 6 | 4.00-5.99 | 6.000-7.993 | whole
stopped in the pre-roll | 4.00-5.18 | nothing, no clip | -
punch 6-8 from 4.5 | 4.50-5.99 and from 8.01 | 6.000-8.000 | whole
cycle 4-6, 2.5 passes | first block only | 4.000-6.000, takes in one clip | whole
graph built again in the take | first block only | the take | whole
track is a side-chain key | first block only | the take | whole
R while playing | until R | the take | not tried
MIDI clip on the track | (its sound was not measured) | audio only, MIDI clip as it was | whole
setting off / layers off with a punch | all the time / outside the punch | nothing / cut away | whole
Input monitoring on: the input is heard at a steady level (block peaks 0.140-0.141) over the silent old clip.

## 2. R records onto the selected audio track (ideas-A 6)
What: nothing armed + an audio track selected: it is armed, the take starts, the line says "Recording onto Lead (Mic 1 + 2). Its R goes off after the take" - and it does. Something armed: as before.
Refused with a line: record safe, frozen. Folder, bus, instrument, nothing selected: "Nothing is armed ..." as before.
Try: all R off, click the track, press R.
Measured: takes at lag 0; after each take the track is not armed; R again records again (and mutes the first take); record safe / folder / nothing selected: no recording; another track armed: the take is there, not on the selected one.

## 3. Match to Reference on several clips (ideas-A 4)
What: all selected clips of one track are matched as one voice (gaps = silence, crossfades as heard), and each clip gets its own part as a new take: places, gaps, fades, gains and crossfades stay, so nothing needs Glue. New file `src/MatchPieces.h`; `matchToReference` and `addMatchedTake` use it for one clip too.
Pieces of one recording share one new file. Muted pieces stay as they are; clips in Melodyne, stretched, reversed, looped or pitched are left out and named in the status line. Clips of two tracks, or files with different sample rates: said, nothing done. "Open in Melodyne" opens all the pieces.
The clip menu no longer reduces the selection to the clicked clip when that is one of the selected ones.
Try: a comped lead, select its pieces, Match to Reference, Render as a new take; one Undo.
Measured (render of the track before / after): 5 clips, 2 files, a cut, a gap, a -4 dB clip, a curved 0.1 s crossfade between two files, a repeated piece:
- the same sound put back: residual -121 dB; half the level put back: exact outside the crossfade, -117 dB over it; the gap stays silent; one Undo: identical (difference 0). The live take written twice: -121 dB.
- the whole window (two synthetic singers, vocal in 4 pieces, 2 files): the pieces put together equal the one take within 3e-8; 11 notes tuned, 34.8 cents off before, 1.1 cents in the rendered track.

## 4. Next Double (ideas-A 3)
What: Track menu, the track header's menu and the Action List ("Next Double", no key): a new track under the lead (under its last double) with the same plug-ins, sends, output, input, fader and colour, no clips; "Lead Dbl 1", "Lead Dbl 2" ...; armed, everything else on that input disarmed; pan left / right by turns.
Setting: Settings > Mixing > New tracks > "Pan of a new double", 50 % (0 = centre). The status line says the input, the pan and how many plug-ins more run. Only audio tracks (not instruments, buses, frozen tracks); not while recording.
Plug-in and volume automation is copied, pan automation is not. Undo removes the track but does not arm the lead again (arming is never in Undo).
Try: click the lead, Track > Next Double, R.
Measured: 3 in a row: names 1 - 3, pan -50 / +50 / -50 %, EQ value, fader and send as the lead's, only the newest armed; 3 undo steps; a take lands on the double only.

## 5. A send for all selected tracks (ideas-A 7)
What: "+" in the sends of one of several selected strips: the menu's title is "Send to bus (6 tracks)", a bus some have already says "(1 have it)"; all others get it, also with a new bus or "Send to track". One undo step.
Try: select the backs, + on one of them, the reverb.
Measured: 6 backs (one had the send), the bus itself and a plain folder selected: 5 added, none doubled, none on the bus or the folder; one Undo takes all 5 back.

## 6. Mix + instrumental + a cappella (ideas-A 5)
Only the picture: `design/render-instrumental-acapella.png` (the real Render window in a scratch copy). To decide by the user. The window gets 126 px higher (780 x 802 with two rows of levels).

## Also
- Max Voice, TUNE: the "Formant" chip is gone (the DSP never used it: VoiceTune.h). Its value stays in the plug-in's state and is still read, so old projects load as before.
- "Rebuild Song" and "Learn my sounds" are out of the AI menu; both stay in the Action List with their numbers (ActionIds.h untouched).

## Not tested
The app: menus, the settings pages, the send menu's look, the TUNE page, the sound of a real take on a Mac or a real interface. Old takes that are open in Melodyne (cut and muted like any clip, never tried: no Melodyne here). A take over a looped or stretched clip. Two tracks recorded at once with item 1.
Match with Timing "Tight" on pieces with gaps: a note moved past the edge of its clip is cut there (seen in the code, not measured). Match with real voices in pieces. Next Double with real plug-ins (AU / VST3) and with Melodyne clips on the lead.
