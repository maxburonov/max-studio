# Done: c2 (findings of code10-2.md)
15 findings: 15 fixed, 0 not a fault, 0 left. One more fault was found on the way and fixed (c2-x).
Proof programs (not in the repository): /tmp/c2/t.cpp, /tmp/c2/s.cpp - the project's headers + the engine built from this worktree. The app itself was not built and its self-test was not run in the app;
the text of the new self-test block was run in s.cpp (its Max AI step replaced by the same TempoEdit call). Nothing was tried on a Mac.

| number | state | what was changed | by hand |
|---|---|---|---|
| c2-1 | fixed | TempoEdit.h: `change()` writes the beat numbers of everything anew when a signature gets another note (BeatMap: the place in quarter notes stays). Later signatures, tempo points, keys, notes, pedal / bends / sysex, takes, loops, the take volume / pan / pitch lines, Quantize, swing, chords, sections, Step Rack patterns, chord players. Clip times, automation and the cycle stay the numbers they are | a song in 4/4 with MIDI, a loop that follows the tempo and a vocal: signature > 6/8: only the bar lines move; Cmd+Z once |
| c2-2 | fixed | Max AI's timeSig step goes through `TempoEdit::change` | Max AI: "make it 6/8": as above |
| c2-3 | fixed | `perform`: the held-key and mouse-drag rules stand before Quick Actions and the Action List's own actions; Max AI's "command" step refuses during a drag | "Move Clips to Playhead" on a key, drag a clip, press it: refused |
| c2-4 | fixed | `~Project` lets go of autoFades before the edit goes | quit; no crash report |
| c2-5 | fixed | Melodyne's panel keeps the clip's ID and the project's serial number, not the clip | Cmd+M, at once Cmd+N |
| c2-6 | fixed | the rule and its words in one place (`frozenText`, Arrange.h; `frozenSaid`, `frozenClips`, `frozenRange` use it). Added: next / previous take, explode takes, mono / stereo, take reset, stretch marker, Follow Tempo / Key / Chords, Tempo Detect, Explode Overlapping Clips; Max AI: clip, notes, writePart, placeSample, placeMidi, audioToMidi "onto", bass, melody, chords | freeze a track, select a clip, Next Take: said in the status line |
| c2-7 | fixed | one `transposeMidi` for Clip Pitch and Max AI: the clip moves as one, `maxTranspose` is kept | notes 118 122 125, Max AI +7 then -7: the same notes |
| c2-8 | fixed | Max AI's stretch takes pedal, bends and sysex along | stretch a clip with a pedal |
| c2-9 | fixed | `Tools::fileRate` in "measure" and Balance the Mix | a loop that follows the tempo, Balance |
| c2-10 | fixed | an unknown song part is an error; the sections of the Arranger lane are searched too (only the engine's own arranger track was, which the app does not use) | Max AI: "listen to the chorus" with and without one |
| c2-11 | fixed | the cycle goes back with the Undo of the step that moved it (not when it was set anew since) | cycle on, change the tempo, Cmd+Z |
| c2-12 | fixed | Window menu: Mouse Actions... | Window menu |
| c2-13 | fixed | `crashHandled` is set when the choice is really carried out (also for a project opened from the Finder) | after a crash: Restore, Cancel, File > Startup Window |
| c2-14 | fixed | the cache key has reverse, the file's rate and the stretch markers. c3 changes the same lines (`Tools::partOf (c).key`): on a merge conflict take c3's, it holds all of this | Reverse, then Tab |
| c2-15 | fixed | move, duplicate and placeSample call `cutUnder`; several duplicated clips keep their places among each other, after the last one | Max AI: duplicate the clips of a track |
| c2-x | new, fixed | the engine took a clip's offset for quarter notes and used it as beats (`getBeatsPerSecondAt`, default argument): in 6/8 a MIDI clip or tempo-following loop trimmed at its LEFT played another part of its content than the one shown. Now it plays what is shown. A project from before is converted once on opening (`TempoEdit::keepOldOffsets`, property maxBeatOffsets), so it sounds as it did | in 6/8 trim a MIDI clip at its left: the notes stay where they are |

## c2-1: how it was proved
- t.cpp: 8 songs (with / without a tempo ramp, a later 3/4, swing + Quantize), each through 4/4 -> 6/8 -> 4/4, undo, undo, redo, 7/8 put in at bar 7, 12/16 at the start, 7/8 taken out, 2/2, all undone:
  212 places per song (notes on / off, pedal, place in the file of the loop, take lines, automation, tempo points, keys, chords, sections, cycle), worst 0.000000 ms. The project's state after Undo is the same tree
  (only in the first song of a run the MIDI input list, which the engine fills in by itself, differs).
- Render of 30 s before and after 4/4 -> 6/8, and after 5/4 at beat 48: bit for bit the same (sampler + a loop with the stretcher + a recorded clip); with swing and Quantize the difference is 68 dB under the song.
- s.cpp: chord players and a pattern written again after the change, Undo after that; tracks and clips from a 4/4 project into a 6/8 one: 0.000000 ms.

## What the reviewer should know
- A looped MIDI clip, or a loop that follows the tempo, that lies over the place where the beat becomes another note is cut in two there (it can have one speed only).
- Swing and Quantize count from the song's start in one kind of beat. Where they cannot say the same any more (a second signature with another note, a groove that would begin elsewhere) the notes are written as they sound
  and Quantize / swing of that clip are off (maxOwnGroove, as after Glue). In a song with one signature this does not happen.
- Not part of this: a NEW Step Rack pattern or chord player made in a 6/8 song still counts an eighth as its quarter (as before); moving a MIDI clip by hand from a 4/4 part into a 6/8 part still doubles its speed.
