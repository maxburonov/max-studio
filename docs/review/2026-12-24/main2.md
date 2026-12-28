Read: src/Main.cpp 10658-16512 in full (commands, menus, Max AI steps, project dialogs, windows, start and shutdown), plus the functions called from there (Project.h, TopBar.h, TempoEdit.h, Tools.h, AudioToMidi.h, DrumKit.h, MatchReference.h, MaxAI.h, Dialogs.h, and in the engine TransportControl, WaveInputDevice, ClipOwner, Clip, MidiList, AutomationCurve, PitchSetting, Renderer) as far as each finding needed. Skipped: 8200-10657, the self-test (one block of checks, ends at "SELFTEST DONE"). Nothing was built or run; "CONFIRMED" means followed through in the source.

## HIGH

### main2-1 [HIGH] [CONFIRMED] src/Main.cpp:14881 - The Up / Down arrow keys (Previous / Next Track) move the selected clips to the track above instead of selecting a track
- Steps: select a clip, press Down (or Up). The clip goes to the track above, both times. With no clip selected, both keys only say "Select clips first"; the track selection never moves. The same from the FaderPort's prev / next and its encoder (map at 693), and from the Navigate and Track menus.
- Why: the labels `case Cmd::prevTrack: case Cmd::nextTrack:` stand on the block of `clipTrackUp / clipTrackDown` (14881-14902). There `dir = clipTrackDown ? 1 : -1`, so nextTrack is -1 as well. The block that is written for them (14903-14911, it tests `Cmd::nextTrack`) only has `extendUp / extendDown`. Nothing takes the arrows earlier in the arrange (the only other handlers are in the piano roll, EQ, lists and dialogs).
- Fix: move the two labels `prevTrack`, `nextTrack` from line 14881 to line 14903.

### main2-2 [HIGH] [CONFIRMED] src/Main.cpp:14675 (TopBar.h:1412, 951) - Pressing Record again while recording throws the take away and deletes its file
- Steps: record a vocal, press Record a second time to stop (the key `*`, the Record button, FaderPort or Komplete Kontrol). No clip appears and the WAV is gone. Space / Stop keeps the take.
- Why: `Cmd::record` -> `TopBar::startRecording` -> `t.stop (true, false)`. The first argument is `discardRecordings` (tracktion_TransportControl.h, `stop`). `performStop` passes it on, and `applyRecording` in tracktion_WaveInputDevice.cpp (about line 782) calls `recordedFile.deleteFile()`. No question is asked. No note in TODO / WORKLOG says that this is wanted.
- Fix: `t.stop (false, false)` at TopBar.h:1412 and 951.

### main2-3 [HIGH] [CONFIRMED] src/Main.cpp:16238-16248 - The Startup window opened from the File menu replaces the project without asking about unsaved changes
- Steps: change a project, File > Startup Window..., click New Project, a recent project, a template, or drop files. The changes are gone, no "Save changes?".
- Why: `a.newProject`, `a.open`, `a.fromTemplate` (also used by the template window) and `a.dropFiles` call `project->newProject / openProject / newFromTemplate` directly. These do not ask (Project.h:242, 298: "The caller has already asked"). Only `a.openDialog` goes through a command with `confirmDiscard`. The menu item (15311) does not ask either.
- Fix: in those actions run the project change through `window->main->confirmDiscard (...)`. At start nothing has changed, so nothing is asked.

## MEDIUM

### main2-4 [MEDIUM] [CONFIRMED] src/Main.cpp:15728 - Quit, New or Open while recording leaves the take out of the saved project
- Steps: while a take is recording press Cmd+Q (or Cmd+N / Cmd+O), choose Save. The project is saved without the take. With no other change since the last save it closes with no question at all.
- Why: `confirmDiscard` saves first (`saveBlocking`); the recording is only ended later by `transport.stop (false, true)` in `~Project` (Project.h:74) or `setEdit`, which makes the clip in an Edit that is then destroyed. The WAV stays on disk, but the offer to add lost recordings comes only after a crash.
- Fix: at the start of `confirmDiscard`: if the transport is recording, `stop (false, false)` first, then look at `hasChanged()` (the clip is made in that call).

### main2-5 [MEDIUM] [CONFIRMED] src/Main.cpp:12182 - Undo in the Max AI panel undoes whatever came last, also the user's own later edit
- Steps: let Max AI change something, then move a clip by hand, then press Undo in the panel. The clip move is undone, Max AI's changes stay, and the panel says "Undone - the project is as it was".
- Why: the panel passes the plan's name and expects false when other changes came after (MaxAI.h:1194-1195). The lambda ignores the name and calls `um.undo()`.
- Fix: compare with `um.getUndoDescription()` and return false when it differs (needs main2-6, or the last part of a plan has no name).

### main2-6 [MEDIUM] [CONFIRMED] src/Main.cpp:12179 - A Max AI plan is not one undo step: one Undo takes back only its last part
- Steps: a plan with a pause over 0.35 s (a second round of thinking, a "listen", an audioToMidi step), then Undo once. The earlier steps stay.
- Why: `beginUndo` opens one transaction, but the engine's `UndoTransactionTimer` (tracktion_Edit.cpp:21) starts a new one 350 ms after the last change unless there is an `Edit::UndoTransactionInhibitor`; src/ uses none. `AudioToMidi::toTrack` (269) and menu commands run by a plan also open their own.
- Fix: hold an `UndoTransactionInhibitor` from `beginUndo` until the plan ends (release it at a project change). For steps that open their own transaction, count the transactions of the plan and undo that many.

### main2-7 [MEDIUM] [CONFIRMED] src/Main.cpp:493-519, 10987 - A Max AI plan goes on in another project, and an unfinished audio-to-MIDI step blocks that function until a restart
- Steps: (a) ask Max AI something, open another project while it thinks or works: the steps, made from the first project's track list, run on the new one. (b) a plan is converting audio to MIDI, open another project: the panel waits for ever, and every later audioToMidi step answers "a conversion is running already".
- Why: `onEditAboutToChange` does not touch `aiPanel`, `aiAsyncHook`, `a2mForAI`. Every step uses `project.getEdit()` of that moment. For (b), `runInBackground` calls `done` only for the same `editSerial` (7563) and `audioToMidi` gives no `always`, so `a2mAIDone` never runs.
- Fix: in `onEditAboutToChange` stop the panel's plan, set `a2mForAI = false` and clear `aiAsyncHook`.

### main2-8 [MEDIUM] [CONFIRMED] src/Main.cpp:12435-12548, 13191-13207 - "Learn my sounds" and the drum-kit step keep working with a track of a project that is gone
- Steps: start Learn my sounds (minutes long), open another project between two renders. Or: a drumKit step is listening, open another project.
- Why: `learn` (track, plug-in, raw `ext`) is not released in `onEditAboutToChange`. The next `learnNext` loads a preset into a plug-in whose Edit was destroyed and renders the old track with the new Edit's parameters. `guardHolders` keeps the track's memory, not its `edit`. The drumKit callback has no `editSerial` check and calls `DrumKit::build (new edit, old track)`. (While a render is running, `newProject` / `openProject` return silently, so the change works only in the gaps.)
- Fix: in `onEditAboutToChange` save the catalogue, drop `learn` and `aiLearnThen`. In drumKit keep the track's itemID and the `editSerial`, and look the track up at the end.

### main2-9 [MEDIUM] [CONFIRMED] src/Main.cpp:13264-13296 - Max AI's "compare" keeps raw track pointers through two renders that leave the window free
- Steps: a comparison is running; one of its tracks (muted before, or on the "against" side) is deleted, or Undo removes the track the plan had just made. When the render ends, a freed track is used: crash.
- Why: `unmuted` and `B` are `te::Track*` arrays held by the callbacks. `finish` calls `tt->setMute (true)` on them and the second render is made from `B`. The tracks can be deleted meanwhile (the render has its own thread).
- Fix: keep `EditItemID`s and look them up with `te::findTrackForID` in both callbacks.

### main2-10 [MEDIUM] [CONFIRMED] src/Main.cpp:11796 - Delete with a marquee sometimes leaves the piece inside the range
- Steps: marquee over long clips on many tracks, Delete or Cut. Now and then one piece stays (with ripple on, the later clips then stop at it).
- Why: a clip stores start and length, so after the two splits its end is `start + (end - start)`, which can be one rounding step above the marquee's end (or its start one step below). The test is exact: `getStart() >= s && getEnd() <= e`. The same arithmetic run 200 000 times with grid positions: 0.9 % of the pieces fail the test, about one Delete in four over 30 tracks.
- Fix: a tolerance of 1.0e-6 s on both sides.

### main2-11 [MEDIUM] [CONFIRMED] src/Main.cpp:11750 - Ripple "Per track": deleting clips that overlap (crossfaded or layered) closes the wrong gap
- Steps: Ripple per track; A 0-4.01, B 4-8 (crossfade), C from 8; delete A and B. C moves to 4 instead of 0 and stays there, and the automation is moved a second time by 4.01 s. Two clips layered at the same place: the gap is closed twice where there is room.
- Why: the "all tracks" branch joins overlapping gaps first (11739-11748), the per-track branch does not. After B's gap is closed C stands at 4, which is before A's `from` of 4.01, so it counts as a clip that stays, while its automation is still closed up.
- Fix: join the gaps per track in the same way before calling `rippleAfter`.

### main2-12 [MEDIUM] [CONFIRMED] src/Main.cpp:11708-11724 - Ripple "All tracks" moves the automation of a track whose clip does not move
- Steps: Ripple all tracks; a vocal clip from 0 to 60 s with volume automation; on another track delete a clip at 10-14 s. The vocal stays, its automation after 14 s comes 4 s earlier.
- Why: with no clip after the gap `firstMoving` is 1e9, so `shift` is the whole amount although a clip lies over the gap. The same when the next clip is far enough away. The automation from `from - shift` on is removed and closed up without looking at the clip that stays.
- Fix: close the automation gap only when no staying clip reaches past `from - shift` (`stays <= from - shift`). A track with a clip over the gap keeps its automation up to that clip's end.

### main2-13 [MEDIUM] [CONFIRMED] src/Main.cpp:11880 - Slip Contents Left pushes the first MIDI notes together
- Steps: a MIDI clip with notes at beats 0, 0.25, 0.5; Option+Left at grid 1/16, once or more; then Option+Right. The notes that reached beat 0 are on top of each other and stay so (only Cmd+Z brings them back). Cmd+A and Option+Left does it in every MIDI clip.
- Why: `MidiNote::setStartAndLength` limits the start to 0 (tracktion_MidiList.cpp:738). The comment here takes for granted that notes can go before the start.
- Fix: per clip, limit the step to the earliest note's start; at 0 count the clip in `atStart`, as for audio.

### main2-14 [MEDIUM] [CONFIRMED] src/Main.cpp:14053-14061 - Paste Time with the playhead inside the copied range pastes only the part before the playhead
- Steps: locators on bars 1-5, Copy Time, playhead on bar 3, Paste Time. Four bars of room are made, only bars 1-2 come in; the rest is silent. The automation is pasted in full.
- Why: `insertSpaceIntoEdit` splits at the playhead and moves the second half of the source right. `src` is corrected only when it starts at or after `at` (14054), so `overlaps (src)` finds the first half and the new empty space.
- Fix: when `at` lies inside `src`, copy two ranges: [start, at] and [at + len, end + len], each with its own shift.

### main2-15 [MEDIUM] [CONFIRMED] src/Main.cpp:14992 - "Open in <external editor>" does not open the external editor
- Steps: choose RX as external editor, select an audio clip, press the toolbar button that carries RX's name (or Cmd+Option+Shift+E, or the menu item). Our own audio editor opens (Melodyne for a Melodyne clip, the piano roll for MIDI).
- Why: the command calls `openClip (...)`, the double-click action. The external editor is `ClipProperties::openInEditor (project, clip, 0)`, as "External Editor 2" does (14195).
- Fix: call `openInEditor (project, w, 0)` for the first selected WaveAudioClip.

### main2-16 [MEDIUM] [CONFIRMED] src/Main.cpp:16487-16500 - A project double-clicked in the Finder while the app is closed ends behind the Startup window
- Steps: Settings at their default (Startup window at start), app closed, double-click a .maxs. The project loads, but the Startup window is on screen and the main window stays hidden until something is chosen there; New Project or another recent one replaces it.
- Why: on the Mac the file comes after `initialise`, through `anotherInstanceStarted`, so `askOnStart` was already true (16374), the window was made hidden and `showStartupWindow` is posted (16408). `anotherInstanceStarted` neither closes the Startup window nor calls `reveal()`. The order of the two messages was not tried on a Mac; neither order shows the project.
- Fix: in `anotherInstanceStarted` after opening: `startupWin = nullptr; window->reveal();` and a flag that makes the posted `showStartupWindow` do nothing.

### main2-17 [MEDIUM] [CONFIRMED] src/Main.cpp:16043-16056 - The key for Melodyne is written as an undoable edit by a timer: a new project counts as changed, and Undo of a key change first does nothing
- Steps: (a) New Project, touch nothing, wait half a second: "(edited)" in the title, Undo is active, and quitting asks to save. (b) let go a clip on the signature lane ("Cmd+Z undoes it"), wait a second, Cmd+Z: the key stays, only Melodyne's scale goes back; a second Cmd+Z is needed.
- Why: `PitchSetting`'s scale, pitch and accidentals are bound to the Edit's UndoManager. The timer (2 Hz) sets them; with no `maxKey` it uses "Cm", while a new Edit has C major, so a new project always gets a change after `markSaved()`. The engine's idle timer (350 ms) makes it a step of its own.
- Fix: write the values into `ps->state` with a null UndoManager, and only when they differ.

### main2-18 [MEDIUM] [CONFIRMED] src/Main.cpp:15007 - "Unsolo All Tracks" and "Unmute All Tracks" leave folders soloed / muted
- Steps: solo a folder (its strip, its header or the key S), then Unsolo All. "0 track(s) unsoloed", and everything outside the folder stays silent.
- Why: the loop goes over `te::getAudioTracks`, which has no folder tracks; `FolderTrack` has its own `soloed` / mute state, and `areAnyTracksSolo` counts it. The FaderPort's solo clear has the same loop (ControlSurface.h:174).
- Fix: loop over `te::getAllTracks (e)`.

## LOW

### main2-19 [LOW] [CONFIRMED] src/Main.cpp:10948-10956 (and 10917) - Audio to MIDI "Pull note starts to the grid" uses the first tempo for the whole song
- Steps: a tempo map (Tempo Detect: Follow the Playing), the setting on 1/16 (it is Off by default), convert a clip late in the song. The notes are pulled to lines of the first tempo, not to the grid on screen.
- Why: `(start + off) * bpm0 / 60` with the tempo of point 0.
- Fix: go through `tempoSequence.toBeats / toTime` for each note.

### main2-20 [LOW] [CONFIRMED] src/Main.cpp:12913 - Max AI "stretch to N bars" measures the bars at the start of the song
- Steps: a song with a tempo change, a clip after it, "stretch it to 4 bars": the length is 4 bars of the first tempo.
- Why: `barToTime (1 + bars) - barToTime (1)`, not from the clip's start.
- Fix: beats at the clip's start + bars x beats per bar, back to time, minus the start.

### main2-21 [LOW] [SUSPECT] src/Main.cpp:12551-12593 - Every "inspect", "preset" and "findPreset" step reads the preset folders on the window's thread
- Steps: Max AI looks at a third-party plug-in on a Mac with a large library in one of the listed folders.
- Why: `aiPresets` goes through up to 60 000 files per folder each time, nothing is kept. How long this holds the window depends on his disk.
- To settle: time `aiPresets` in perf.log on his Mac. Fix: keep the list per plug-in for the session.

### main2-22 [LOW] [CONFIRMED] src/Main.cpp:11169-11170 - Match to Reference on a clip that was opened in the external editor after an earlier match puts wrong sound around the clip
- Steps: match a clip that starts late in its file, open it in the external editor, match it again, then pull the clip's edge out: a different place of the recording is heard there. Inside the clip it is right.
- Why: the positions (`v.fileStart`) are those of the new "_edit" file, but `src` is taken from the old `matchOriginal`.
- Fix: use `matchOriginal` only when the clip's file is one of the clip's matched takes; else `getOriginalFile()`.

### main2-23 [LOW] [CONFIRMED] src/Main.cpp:15314 (also 15338, 16240) - Open Recent / Versions says nothing when the project cannot be opened
- Steps: File > Open Recent > a project on a drive that is not plugged in: nothing happens, no message.
- Why: the result of `openProject` is not looked at (File > Open does, 13767).
- Fix: the same warning as in `openDialog`.
