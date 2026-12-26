# done-app2: the 12 findings of app-2.md (vocal editing), 2026-12-26

All 12 are real and fixed (app-2-10 as the report proposes: it is said, the engine still cannot draw it). Undo is one step for each.
Method: the tester's programs (b, c, d, e, f) built again with this worktree's `src/Main.cpp` (-O0) and the engine objects of `/tmp/fx5/o`, plus my own cases (`/tmp/fa2/g.cpp`, block "extra" in `/tmp/fa2/f.cpp`).
"Before" is the tester's log of 0.1.180. Levels and steps are from the offline render at 48 kHz. Synthetic sounds only. Syntax check of main and engine: only SYN_END. The engine was not changed.

| No. | State | What changed | Before -> after (measured) | By hand |
|---|---|---|---|---|
| app-2-1 HIGH | fixed | Project.h `EdgeFades`: taken before a change, `settle()` after it. Two clips that played on into each other and no longer do get the short fade at that edge, undoable. Used in Delete / Cut of clips and ranges, Ripple, nudge, Move / Shuffle / Trim actions, mouse move and trim, clips to another track, W (mute), Strip Silence, clips cut under a moved one (layers off), Max AI's delete. Clips under 1.5 s get 2 ms at the start, none if they start at their file's start | largest sample step (tone itself 0.0144): split + delete 0.4987 / 0.4885 -> 0.0049 / 0.0046; range + Delete 0.4987 / 0.0046 -> 0.0049 / 0.0046; nudge 0.4987 / 0.4995 -> 0.0049 / 0.0050. 1 s left after the range: -> 0.0049 / 0.0116 | cut a breath out of a vocal by a range + Delete, listen to both edges |
| app-2-2 HIGH | fixed | Glue and Merge to stereo stop and say it when a clip (audio; for Glue also MIDI) has a Take Volume / Pan / Pitch line | -12.0 dB in all 8 seconds -> nothing changed, -15.3 ... -44.2 dB as before | draw a Take Volume line, Cmd+J on two clips: the status says "use Bounce in Place" |
| app-2-3 MEDIUM | fixed | The gap ends where the crossfaded next clip starts; the crossfade is made again between the two that are left (also "all tracks") | gap left 2.995 s (5 ms) and 2.8 s (200 ms) -> none, they overlap by 5 / 200 ms; the clip after it and the other track both move 3.000 s | Ripple on, delete the middle one of three crossfaded clips |
| app-2-4 MEDIUM | fixed | Paste: where two clips play on into each other again, fades up to "Short fade length" go at that joint | first 3 ms after 6.0 s: -19.8 -> -9.6 dB (original -9.6); largest difference to the original 0.393 -> 0 | range, Cmd+X, Cmd+V at the same place |
| app-2-5 MEDIUM | fixed | Tools.h `heardPart`: a loop is read round by round. Used by Strip Silence, Normalize / Gain staging, Audio Quantize (cut) and its window | audible samples lost 83 796 -> 0; also 0 at speed 0.8 and with an offset in the loop | Strip Silence on a looped vocal |
| app-2-6 MEDIUM | fixed | The cut is kept on the right clip (`maxXfadeCut`, seconds of its content, undoable) and used while it lies in the overlap | "before": end 4.0, 3.9, 3.8, 3.7 -> 4.0 four times; "after": start 4.0 ... 4.3 -> 4.0 four times; then "centred" 3.9 - 4.1 | Batch Fades, "Before the cut", Apply several times |
| app-2-7 MEDIUM | fixed | The editor remembers the track and the middle of its clip; when the clip is gone it shows the clip that plays there | after Cmd+Z of Gain and of Fade in: "nothing" -> the whole clip 1.00 - 4.00 | Audio editor, Gain on a part, Cmd+Z |
| app-2-8 MEDIUM | fixed | Nudge and the Move / Shuffle actions keep the clips that already lay over the moved one, as a drag does | after +10 / -10 ms: left clip ends 3.90 without its fade -> 4.10 with its 200 ms fade; at 3.90 s -39.9 -> -15.7 dB | layers off, nudge a crossfaded clip |
| app-2-9 LOW | fixed | Esc with any modifier gives up a drag (ActionList.h, `ContextKeys::Listener`) | slip and stretch at the left edge: changed -> as before, 0 undo steps | Option-drag inside a clip, Esc with Option held |
| app-2-10 LOW | said | S and Option-click in a fade (20 ms or more of it left): "Cut inside a fade: one side keeps it, the level at the cut changes" | level unchanged by the fix: -15.4 -> -9.3 dB; the status was empty | split in the middle of a long fade |
| app-2-11 LOW | fixed | Strip Silence, Normalize and Gain staging say what they did; several clips = one undo step | "1 clip(s)" -> "no silence of 0.25 s found (under -45 dB)" / "+24 dB is the most a clip can have (peak -16.0 dB)" | Normalize a very quiet clip |
| app-2-12 LOW | fixed | Shuffle Left / Right keep the overlap of a crossfade, also with the neighbour that is not selected | pair 4.1 / 4.1 -> 4.1 / 3.9 (Left), 6.1 / 5.9 (Right) | Shuffle Left with a crossfaded pair |

Other checks: the 76 actions of the tester's sweep that ran in both give the same undo / redo result as before; all 12 mouse drags one undo step or none, all Esc cases as before the drag; save + open difference 0; Auto FX the same 17 phrases;
Match to Reference within 0.2 dB. 400 clips on one track: `EdgeFades` before + after 1.9 ms (-O0).

## Changed on the way
- A looped clip split in a later round: the cut gets no fade now (largest difference by the split 0). It counted as a new edge.
- Glue on several tracks: when one track could not be glued, the status says so too.

## Not done, found on the way
- Engine, `WaveNodeRealTime` (`loop.rescaled (loop.getStart(), speed)`): at a speed other than 1 a loop that does not start at 0 of its file plays from another place than the clip shows. Left: the fix would change how existing projects sound. `heardPart` follows what is heard;
  if the engine is changed one day, its line `p.loopFrom /= p.speed` must go too.
- Tab to Transient, Warp to grid, Chop, Audio to MIDI and Tempo Detect still read a looped clip as if it ran on (partOf); their results go back to places in the file.
- "Hear Only This Clip", deleting a section or a time range, and edges made by stretching do not go through `EdgeFades`.
- A short piece (under 1.5 s) pasted alone still gets no fade in: the one-shot rule of 2026-12-14 (kicks).
- The crossfade handle and "Remove crossfade" still take the middle of the overlap as the cut.

## Not tested
Nothing was heard and nothing ran on a Mac; no real vocal; no recording or playback while editing. Read only: Max AI's delete, copy-and-move by mouse, "clips to track above / below" with a split pair, Glue of MIDI clips with a line, "not all" in the Glue status, Audio Quantize of a loop (only its hits were looked at).
