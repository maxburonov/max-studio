# Code tester 6 of 10: notes, chords, sampler, control surfaces (snapshot 0.1.178, 7cbe7df)
Line numbers: /home/claude/wt/read/src. Proof programs: /tmp/c6/t.cpp (the snapshot's own lines cut out and linked with the real engine), /tmp/c6/tf.cpp (the same with the fixes below), /tmp/c6/s.cpp (Max Remix core, address + undefined sanitizer).
Counts: HIGH 0, MEDIUM 4 (3 CONFIRMED by a program, 1 PLAUSIBLE), LOW 9.

## Findings
### c6-1 [MEDIUM] [CONFIRMED] Arranger.h:215-235, 299-366 - moving, deleting or duplicating a section loses or overlaps a chord held over its edge
- Steps: Verse 0..16, Chorus 16..32; chords C 0..8, Am 8..20, F 20..32 (the detector writes one chord when the harmony goes on over the section line). Move the Chorus to the front, or delete the Verse.
- Measured: moved: `F 4..16, C 16..24, Am 24..36` - the Chorus' first 4 beats have no chord, Am ends 4 beats too late. Verse deleted: only `F 4..16`. Chorus deleted: Am stays 8..20 (over whatever moves up to 16).
- Why: takeChords takes only chords that BEGIN inside, shiftChords moves only those that begin after; nothing is cut at the edges. closeTime / openTime (Cut Section, Insert Silence) got that rule on 2026-12-26 (arrange-15), these three did not. A chord over the drop place is not cut either. Chord players are written again from this list at the next chord edit, so their music gets the hole.
- Fix (tried in tf.cpp, all three cases come out right): before deleteSection
  `inline void splitChordsAt (te::Edit& ed, double beat) { auto l = Chords::list (ed, false); std::vector<ValueTree> rest; for (auto c : l) if (const double b = c[Chords::beatID], n = c[Chords::lenID]; b < beat - 1.0e-6 && b + n > beat + 1.0e-6) { auto r = c.createCopy(); r.setProperty (Chords::beatID, beat, nullptr).setProperty (Chords::lenID, b + n - beat, nullptr); rest.push_back (r); c.setProperty (Chords::lenID, beat - b, &ed.getUndoManager()); } putChords (ed, rest, 0.0); }`
  and, after beginNewTransaction and the line that reads sb / lb, in all three `splitChordsAt (ed, sb); splitChordsAt (ed, sb + lb);`, in moveSection also `splitChordsAt (ed, destBeat);` (destBeat as it came in).

### c6-2 [MEDIUM] [CONFIRMED] PianoRoll.h:989-1012 - a controller lane drawn or erased over the seam of a looped clip wipes the whole loop
- Steps: a MIDI clip looped every 4 beats, with a mod wheel curve; in the lane, Option-drag (or draw) from just before the repeat to just after it.
- Measured: 16 points, erase at beat 3.9: 16 left; dragged 16 px on to beat 4.1: 1 left. Drawing goes the same way: laneClear (min, max) over the loop, then a straight line over all of it.
- Why: `toContent` folds beat 4.1 to 0.1, so the stretch from laneTo (3.9) to `at` (0.1) is the whole loop. (Pedal: laneTo jumps back, the drawn stretch becomes one grid step.)
- Fix (erase tried): keep the pass of the press. Member `double lanePass = 0;`, in laneDown `toContent (..., &lanePass)`, and
  `double laneContent (double b) const { const double c = toContentDelta (b) - lanePass, ll = loopLen(); return ll > 0.0 ? jlimit (loopStart(), loopStart() + ll, c) : jmax (0.0, c); }`
  In laneDrag use `laneContent (jmax (0.0, xToBeat (e.x)))` for `at` and `laneContent (snap (xToBeat (e.x), false))` for the pedal.

### c6-3 [MEDIUM] [CONFIRMED] PianoRoll.h:425-429 with 482-497 - the lasso held at the edge drops the notes that scroll out of the view
- Steps: Cmd-drag from the first notes to the right edge and hold: the grid scrolls (control-20), let go.
- Measured: 30 notes, scrolled to beat 13.4: the lasso covers 24 notes, 11 are selected - only those on the screen. A Delete or Transpose after it hits a part of what was marked.
- Why: edgeScroll moves dragStart out of the view, rightly; the selection is then made with the rectangle already cut to `grid`, anew on every move.
- Fix (tried: 24 of 24): `const auto whole = Rectangle<int> (dragStart, grid.getConstrainedPoint (e.getPosition())); lasso = whole.getIntersection (grid);` and test the notes with `.intersects (whole)`.

### c6-4 [MEDIUM] [PLAUSIBLE] Arranger.h:478, 642-643; Main.cpp:15655-15668 - sections are moved, copied, deleted and cut under a frozen track, which goes on playing the old order
- Steps: freeze an instrument track, drag a section in the Arrange lane (or Cut Section / Insert Silence). Every other track is in the new order, the frozen one sounds as before; nothing is said.
- Why: `take`, `shiftFrom`, `put` and sectionEdit go over all clip tracks without asking isFrozen; EditNodeBuilder.cpp:1640 plays the freeze file while the track is frozen. The same rule is kept for clips (ui-17, main-19, arrange-43), not here. Not reproduced: my small program could not make a real freeze (its render came out empty); the way is read from the code.
- Fix: `static bool anyFrozen (te::Edit& e)`: for each te::getClipTracks (e) with clips, `if (frozenSaid (t)) return true;`. Ask it in ArrangerLane::mouseUp before moveSection, in the two menu items, in sectionEdit and in the callers of pasteTimeCopy, and return.

### c6-5 [LOW] [CONFIRMED] GlobalTracks.h:183-190 - a new marker: Cancel leaves an undo step, OK makes two (arrange-28 is half fixed)
- Measured with the engine's own undo timer, answer after 1.5 s: Cancel: marker gone, but Cmd+Z brings it back. OK with the name "Hook": Cmd+Z only takes the name back, the marker "Marker 2" stays.
- Why: the engine begins a new transaction 350 ms after the last change (Edit::UndoTransactionTimer), so undoCurrentTransactionOnly() does nothing and removeFromParent becomes a step of its own; setName likewise.
- Fix: ask the name first and make the marker in the OK branch (transaction, createMarker, setName), nothing on Cancel.

### c6-6 [LOW] [CONFIRMED] MaxRemix.h:122-129 - Scratch kept on for more than 8 s changes to other audio (jobs-23 of 24 December fixed only Repeat)
- Measured: pressed at 10.00 s: plays what came in at 9.87..10.00 s for 8 s, after that 17.87..18.00 s, for good.
- Why: the ring is 8 s long and the anchor stands still.
- Fix: as Repeat: while `srcPhase < sliceLen` store ring[anchor - srcPhase] in kept[c][srcPhase] each sample; from then on read from kept at `anchor - readPos` (the hand never goes further back than about 0.26 of sliceLen).

### c6-7 [LOW] [PLAUSIBLE] Arranger.h:478, 642-643 - sections can be moved, copied and deleted during a recording
- main-21 gave Cut Section, Insert Silence and Paste Time "Stop the recording first"; the Arrange lane does the same work without it. What the engine then does was not checked. Fix: the same question at the same three places as c6-4.

### c6-8 [LOW] [CONFIRMED by reading] PianoRoll.h:606, 1294, 1322, 1395 - a chord player's clip is cut off from the chord track although nothing was edited
- Delete with nothing selected, a click in the velocity lane beside every note, Scale quantize with no key set: `touched()` runs before anything is known to change; the clip loses its player mark and "edited by hand" is shown.
- Fix: Delete: return true when `selected` is empty; velocityDrag: call touched() inside the loop at the first note hit; quantizeToScale: at the first note that is moved.

### c6-9 [LOW] [CONFIRMED by reading] PianoRoll.h:767-792 - Cut / Copy / Paste of a muted note gives a sounding one
- ClipNote has no mute; Cmd+D and Option-drag keep it. Fix: `bool mute;` in ClipNote, `n->isMute()` in copyNotes, `if (n.mute) nn->setMute (true, &um);` in pasteNotes.

### c6-10 [LOW] [PLAUSIBLE] PianoRoll.h:517 - a key pressed again within 180 ms on the piano roll's keyboard is cut off
- Every mouse-up turns off all guide notes 180 ms later, also the note of the next press. Fix: in the delayed call `if (sp && sp->heldKey < 0)`.

### c6-11 [LOW] [PLAUSIBLE] PianoRoll.h:225-231, 255-264 - Esc while the piano roll's ruler is dragged can take back the last edit
- The ruler begins no transaction of its own, but Esc calls undoCurrentTransactionOnly(). The engine's timer usually has closed the last step; pressed within 350 ms of an edit it has not (it waits while the mouse is down). Fix: in holdDrag `if (drag.mode != DragMode::lasso && drag.mode != DragMode::ruler)`.

### c6-12 [LOW] [PLAUSIBLE] ChordPad.h:100, 146, 360-361 - Mod or Pitch moved before the first note is not recorded
- `throughInput` is only decided in noteOn; until then it is false and the message goes straight to the track. Fix: in mouseDown for the two strips, when no note sounds, `throughInput = inputIsOn (target());`.

### c6-13 [LOW] [CONFIRMED by reading] KompleteKontrol.h:350-357 - two fixes for one thing
- `turn()` with turnKey / turnAt (dsp-33) is called by nobody; ControllerStep (control-25) does the work. Fix: delete the three members.

## Seams looked at
MainComponent -> PianoRoll (openPianoRoll, F7, project change, HeldDrag in perform), detectChords -> Chords::apply -> Players::refreshAll, sectionEdit / pasteTimeCopy -> Arranger::closeTime / openTime / putChords, Max Sampler's hitFinder / tempoFinder -> runInBackground, ChannelRack -> PatternModel, Project::setRackSample, TempoTrack -> TempoEdit, the engine's undo timer, insertTimeSig, playGuideNote, MidiList controllers.

## Files read, every line
- PianoRoll.h 1-1822 - note editor; ChannelRack.h 1-637 - Step Rack; ChordTrack.h 1-790 - chord list, detection job, players, lane
- ChordAI.h 1-490 - chord recognition; ChordPlay.h 1-299 - player styles; ChordPad.h 1-388 - on-screen keyboard
- Arranger.h 1-648 - song sections; GlobalTracks.h 1-454 - markers, signature, key, heads; TempoTrack.h 1-259 - tempo lane
- MaxSampler.h 1-1104 - sampler; MaxRemix.h 1-761 - performance effects; DrumKit.h 1-470 - kit chosen by ear
- AudioToMidi.h 1-297 - audio to notes; KompleteKontrol.h 1-555, ControlSurface.h 1-460 - the two controllers
Nothing was left out. Of the callers only the places named above were read, not Main.cpp as a whole. Not tested: the running app, sound by ear, real controllers.

## Compared with the earlier reports
c6-5 = arrange-28 (marked fixed, is half done); c6-6 = jobs-23 of 24 December (its Scratch half); c6-1 = the rest of arrange-23 / arrange-15; c6-3 comes from control-20's fix; c6-2 from midi-43's; c6-9 from midi-5's; c6-13 from dsp-33 / control-25. The others were not found there.
