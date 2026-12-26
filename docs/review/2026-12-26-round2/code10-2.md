# Code tester 2 of ten: Main.cpp, second half (0.1.178, /home/claude/wt/read)
Read: `src/Main.cpp` 11678 - 18548 (from the end of `runSelfTest()` to the end of the file), every line. The seams were read only where a finding or a question led there: Project.h (destructor, setEdit), TempoEdit.h, TopBar.h (signature menu), Dialogs.h (closing dialogs), ActionIds.h, AudioToMidi::toTrack, MaxAIListen.h, tracktion_Renderer.cpp (EditRenderer), tracktion_Clip.cpp.
Proofs: `/tmp/code2/t.cpp` (the project's headers + the engine objects of the 0.1.178 build), the same program under valgrind, and the built app (0.1.178) under Xvfb with xdotool. Nothing was tried on a Mac.

## Findings
### c2-1 [HIGH] [CONFIRMED] TempoEdit.h:46-94, TopBar.h:738 (seam; Main.cpp:14492 is the second caller) - a signature with another denominator makes MIDI and tempo-following audio play at double (or half) speed
- Steps: 120 BPM, 4/4, a MIDI clip on bar 5 (8 - 12 s). Click the signature in the display > 6/8.
- Measured: the clip goes to 4 - 6 s, "bar 3 beat 5", half as long; the cycle 8 - 12 s goes to 4 - 6 s. Recorded audio stays, so the song falls apart.
- Why: an engine beat is the denominator's note (240 / (bpm x denominator) seconds). The snapshot keeps beat NUMBERS; beat 16 is bar 5 in quarters, but in eighths it is 8 quarters into the song. The rule written at the top of the file ("keeps its bar and beat") does not hold here, neither the bar nor the time is kept. The notes inside the clips are in those beats too.
- Fix: in `change()` read the denominator before and after `edit()`. With k = newDen / oldDen != 1 multiply by k: ClipKeep start / end / offset, the automation points, the loop, and (through the undo manager) the start and length of every MIDI note, controller and sysex event in the changed stretch, the chords' and sections' beats, and pattern lengths. Then 4/4 -> 6/8 keeps every time and only the bar lines move. With several signatures k counts per stretch, from the changed signature to the next one. A self-test: MIDI at 8 s is at 8 s after 4/4 -> 6/8 -> 4/4.

### c2-2 [MEDIUM] [CONFIRMED] Main.cpp:14492 - Max AI's "timeSig" step does not go through TempoEdit
- Steps: as above, "make it 6/8" in Max AI.
- Measured: the clip stays at 8 - 12 s, now "bar 6 beat 3", while its notes (kept in beats) play twice as fast inside it: the second half is empty. The display's menu gives another result for the same request (c2-1).
- Why: `sig->numerator = n; sig->denominator = dn;` written directly; every other signature edit uses `TempoEdit::change` (the grooves' `afterChange` is missed too).
- Fix: `TempoEdit::change (e, [&] { sig->numerator = n; sig->denominator = dn; });` - together with c2-1, or it only becomes wrong in the other way.

### c2-3 [MEDIUM] [CONFIRMED] Main.cpp:16405-16416 against 16419-16425 - actions of the Action List and Quick Actions still run in the middle of a mouse drag, and again and again while their key is held (control-11 and control-22 half done)
- Steps (done in the running app): give "Move Clips to Playhead" the key Q, playhead on bar 7; hold a clip with the mouse and drag it; press W: refused, right. Press Q: the clip jumps to bar 7 under the mouse; the next mouse move throws it back.
- Why: `perform` returns for macros and extras BEFORE the `keyRepeats` test and the `HeldDrag::active()` test. The branch for extras in `goesOnWhileHeld` ("Nudge...") can never be reached. (The held key is read from the code only: the repeat flag comes from the Mac's key monitor.)
- Fix: move the two blocks (16417-16425) above `if (info.commandID >= macroBase ...`. `goesOnWhileHeld` then lets "Nudge" through as was meant; `allowedInDrag` refuses extras and macros.

### c2-4 [MEDIUM] [CONFIRMED] Project.h:1581 with 78-102 (seam: `MaxStudioApp::shutdown`, Main.cpp:18481) - every quit reads freed memory: AutoFades outlives the project
- Valgrind: "Invalid read" in `ValueTree::removeListener`, called by `Project::AutoFades::~AutoFades()` (1537), from `~Project` (102); the block was freed by `edit = nullptr` (101).
- Why: `~Project` clears soloSends and idleTracks but not autoFades; as a member it is destroyed after the body, when `edit` is gone. `setEdit` does it right (1458).
- Fix: `autoFades = nullptr;` beside `idleTracks = nullptr;` in `~Project`.
- What it can do: a crash while quitting, after everything is saved. No such crash was seen here.

### c2-5 [MEDIUM] [PLAUSIBLE] Main.cpp:15434-15451 - "Edit in Melodyne" holds the clip itself for up to about 3 s: another project in that time = use after free
- Steps: Cmd+M on a clip while Melodyne loads slowly, then Cmd+N or a project from the Finder before its panel is there.
- Why: `showAraPanel` captures a `WaveAudioClip::Ptr` in timers (150 ms, then up to ten times 300 ms); `onEditAboutToChange` cannot let go of it. Shown by the program under valgrind for the mechanism: a clip pointer kept over `newProject` gives "Invalid read" in `Clip::updateParent()` inside `Project::setEdit`. The way through Melodyne itself was not run (no ARA plug-in on the server).
- Fix: capture `id = c->itemID, serial = project.editSerial`; in the timer return when the serial differs, look the clip up with `te::findClipForID`, and pass the id on to the next attempt.

### c2-6 [MEDIUM] [PLAUSIBLE] Main.cpp:14276-14411, 14697-14717, 15778-15792, 15144, 16531-16602, 16892, 11852 - the "frozen track" rule (main-19, arrange-43) is missing in the other places that change clips
- Why: a frozen track plays its render. `perform`'s list, `forSelectedAudio`, `act` and `nudgeClips` ask `frozenClips()`. These do not: every Max AI "clip" / "notes" step (it reports the change as done), Follow Project Tempo / Key / Chord Track, Explode Overlapping Clips, Add Stretch Marker, Next / Previous Take, Explode Takes, Mono / Stereo, Tempo Detect.
- Fix: add addStretchMarker, nextTake, prevTake, explodeTakes, toggleMonoStereo, takeReset to the list at 16436; `if (frozenClips()) return;` at the start of `follow`'s action, `smartTempo` and `explodeClipRows` (there: the chosen tracks); in `aiRun`, for "clip" and "notes" with "notes": `if (t->isFrozen (te::Track::anyFreeze)) return "the track is frozen: unfreeze it first";`.

### c2-7 [MEDIUM] [CONFIRMED] Main.cpp:14347 - Max AI's "transpose" squashes chords at the end of the MIDI range for good (code-21 was fixed only in `clipPitch`)
- Measured with these lines: 118 122 125, +7 -> 125 127 127, then -7 -> 118 120 120.
- Why: `jlimit (0, 127, ...)` for each note by itself. The clip's own "maxTranspose" is not kept up either, so Clip Pitch Reset does not know of it.
- Fix: the move limited once by the clip's lowest and highest note, as 13156-13163, and maxTranspose written: take that block out into one function for both.

### c2-8 [LOW] [CONFIRMED] Main.cpp:14372-14377 - Max AI's "stretch" of a MIDI clip leaves pedal, bends and sysex where they were (main-20 fixed only Slip)
- Measured: notes from beat 2 to 4, the pedal stays at beat 4. Fix: scale `getControllerEvents()` and `getSysexEvents()` (copied lists, as 13087-13090) by `ratio`.

### c2-9 [LOW] [CONFIRMED] Main.cpp:14791, AIGen.h:752 - "measure" and "Balance the Mix" read the wrong part of a clip that follows the tempo
- Measured: an 8 s file at 60 BPM in a 120 BPM song, silent first half: read 4 s, -120 dB; the clip plays all 8 s, -9 dB. Balance sets a fader from that number.
- Why: `getSpeedRatio()` is 1 while a clip follows the tempo; the rule is `Tools::fileRate` (ClipRate.h). Fix: `Tools::fileRate (*c)` in both places.

### c2-10 [LOW] [CONFIRMED by reading] Main.cpp:14130-14139 - "listen" with a song part that does not exist measures 8 bars from the playhead and says nothing of it
- The brain takes the numbers for the chorus. tools-54 made a wrong track an error, not a wrong part. Fix: after the loop `if (part.isNotEmpty() && b0 == 0) return "no song part \"" + part + "\"";`.

### c2-11 [LOW] [CONFIRMED] TempoEdit.h:92 - Undo of a tempo or signature change leaves the cycle where the change put it
- Measured: 8 - 12 s -> 4 - 6 s, after Undo the clip is back at 8 s, the cycle stays at 4 - 6 s. Why: `setLoopRange` is not in the undo history. Fix: with the undo manager, or the old range put back when that step is undone.

### c2-12 [LOW] [CONFIRMED by reading] Main.cpp:17201-17202 - "Mouse Actions..." is in no menu
- `legacyMenu (7)` has it (17491), but the Window menu takes over only entries without a command manager and `actionList`. Only the Action List has it. Fix: `|| it.getItem().itemID == Cmd::mouseActions`.

### c2-13 [LOW] [PLAUSIBLE] Main.cpp:18219-18237 - Cancel at "Save changes?" takes the crash offer away
- File > Startup Window after a crash, with changes in the new song: Restore, then Cancel. `crashHandled` was set before the question, so the red bar does not come again. Fix: set it inside the function given to `confirmDiscard`.

### c2-14 [LOW] [CONFIRMED by reading] Main.cpp:13025 - Tab to Transient goes to the old hits after Reverse (or a warp change)
- The cache key has file, start, length, offset, speed. Reverse changes none of them. Fix: add `c.getIsReversed()`, `c.getWarpTime()` and `Tools::fileRate (c)`.

### c2-15 [LOW] [PLAUSIBLE] Main.cpp:14255-14315 - Max AI's move, duplicate and placeSample put clips over others without cutting them
- With "Overlapping Clips: Layer" off, paste, duplicate and nudge call `arrange.cutUnder` (arrange-19); these steps do not, so both clips play. "duplicate" without a bar copies every clip of the track onto its neighbour. Fix: `arrange.cutUnder (made, {})` after them; without "bar" the copies start after the last clip.

## Looked at and found right
- A project change during a Max AI step, "compare", Learn my sounds, Stem Splitter: `onEditAboutToChange` and `runInBackground`'s serial let go of all of it. "Learn my sounds: stop" ends properly (dropping the render's handle calls its callback with "Cancelled").
- Copy Time does not reach another project. The Grid to Audio window, the comp editor and the tool windows are closed before the project goes.

## Files read
- src/Main.cpp, 11678 - 18548 of 18548: the clip actions, Audio to MIDI, Match to Reference, Stem Splitter, Max AI's steps, file dialogs, commands and menus, layouts, the main window, start and quit. Finished.

## Compared with the earlier reports (after my own was written)
- New: c2-1 (the reports of 24 and 26 December have the 6/8 grid, bars and grooves, not the change of the denominator itself), c2-2, c2-4, c2-5, c2-8 to c2-15.
- A fix left half done: c2-3 (control-11, control-22), c2-6 (main-19, arrange-43; c3-9 and c6-4 name two more places of the same rule), c2-7 (code-21), c2-8 (main-20), c2-10 (tools-54).
