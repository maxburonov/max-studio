# Fixer c6: the findings of code10-6.md
Fixed 12, not a fault 1, left 0.
"Proved" = the worktree's own lines cut into the tester's program and run with the real engine (/tmp/c6w). The others were only read and compiled; the app was not run.

- c6-1 | fixed, proved | Arranger.h: splitChordsAt; delete / duplicate / move cut the chords at the section's edges and at the drop place | hold a chord over a section line, move the section: no hole, no overlap; one Undo brings all back
- c6-2 | fixed, proved | PianoRoll.h: laneContent keeps the lane in the pass that was pressed; nothing is written past the loop's end; the pedal drawn up to the seam comes up 1/64 beat before it (on the end itself it would not play and the pedal would stay down) | looped MIDI clip, mod wheel lane: Option-drag over the seam, only the end of the loop is erased
- c6-3 | fixed, proved (24 of 24) | PianoRoll.h: notes are tested with the whole lasso, only the drawing is cut to the grid | Cmd-drag, hold at the right edge until it scrolls, let go: the first notes are selected too
- c6-4 | fixed, not run with a real freeze | Arranger.h anyFrozen: asked in the section drag, Duplicate, Delete, Cut Section, Insert Silence, Paste Time, Duplicate Time, and in the assistant's "stems on the grid" (sibling). Only a frozen track with music after the place stops it | freeze a track, drag a section: status line "The track is frozen ...", nothing moves
- c6-5 | fixed | GlobalTracks.h: the name is asked first, the marker is made with OK (an empty name = "Marker N") | double-click the marker lane, Cancel: no marker, no Undo step; OK: one Undo takes it away
- c6-6 | fixed, proved (15 s, address + undefined sanitizer) | MaxRemix.h: Scratch keeps its piece as Repeat does; the first 8 s are unchanged | Shift-click Scratch, leave it on 15 s: the same sound
- c6-7 | fixed | ArrangerLane::blocked: "Stop the recording first" in the drag, Duplicate, Delete | record, drag a section
- c6-8 | fixed | PianoRoll.h: touched() only where something changes: Delete, velocity lane, Scale quantize; siblings: transpose, nudge, Quantize, Arpeggiate, erase in a lane | a chord player's clip, Delete with nothing selected: no "edited by hand"
- c6-9 | fixed | PianoRoll.h: ClipNote.mute | mute a note, Cmd+C, Cmd+V: the new one is muted
- c6-10 | fixed | PianoRoll.h: the delayed note-off leaves a held key alone | click a key twice fast and hold: it sounds on
- c6-11 | not a fault | the ruler's branch in mouseDown returns before holdDrag(), so no Esc action is set for it and undoCurrentTransactionOnly() is never reached | -
- c6-12 | fixed | ChordPad.h: chooseWay() also for Mod and Pitch | record, move Mod before the first note: it is in the clip
- c6-13 | fixed | KompleteKontrol.h: turn, turnKey, turnAt deleted (no caller) | -
