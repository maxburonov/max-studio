# session - the life of a project and its data (0.1.177)
Read in full: Project.h, Session.h, StartupWindow.h, NewFromTemplate.h, UndoHistory.h, Comping.h, MaxAIBridge.h, the parts of Common.h, TopBar.h and Main.cpp that belong here, the engine's recording and
transport (tracktion_WaveInputDevice.cpp, tracktion_TransportControl.cpp, tracktion_EditPlaybackContext.cpp, tracktion_InputDevice.cpp), and the changes since f17d323 (what was read only partly stands at the end).
125 elements checked (Part 2). Nothing was run on a Mac; the faults are proved from the code. The arithmetic of session-3 and session-9 was replayed in /tmp/session/t.cpp.
`WaveInput` below = tracktion_engine/modules/tracktion_engine/playback/devices/tracktion_WaveInputDevice.cpp.

# Part 1 - findings

### session-1 [HIGH] [CONFIRMED] tracktion_TemporaryFileManager.cpp:340, Project.h:265, 731, 806 - frozen tracks of different songs share one file: a song can play another song's frozen vocal
- Steps: make song A from a template, freeze "Vocal", save. Make song B from the same template, freeze "Vocal" there. Open A: its frozen vocal is B's. The same with Save New Version: freeze in v01, in v02 unfreeze, change, freeze; open v01 = v02's sound.
- Why: the freeze file is `<Temporary>/edit_<projectID>/trackFreeze_0_<trackID>.freeze` (getFreezeFileForTrack; Edit::getTempDirectory, tracktion_Edit.cpp:2738). newFromTemplate loads with the template's own ID (`loadLive` -> `storedID (f)`), saveAs / saveNewVersion
  keep the ID, and track IDs are the same in all of them. freezeTrack deletes and rewrites that one file (tracktion_AudioTrack.cpp:1099). On load only its existence is checked (:185). Also: with B open and that track not frozen, leaving the app
  (FileFlushTimer -> purgeOrphanFreezeAndProxyFiles) deletes A's file, so A opens unfrozen.
- Fix: a project of its own gets an ID of its own. newFromTemplate: `auto st = te::loadEditFromFile (engine, tmpl, te::ProjectItemID::createNewID (te::ProjectID {})); auto newEdit = makeEdit (st, tmpl);` (after waitForWrites()) instead of loadLive.
  saveAs, when `target != file` and `file != File()`: before writeTo, `auto oldTemp = edit->getTempDirectory (false); edit->setProjectItemRef (te::ProjectItemRef (te::ProjectItemID::createNewID (te::ProjectID {})));`
  `edit->setTempDirectory (File()); if (oldTemp.isDirectory()) oldTemp.copyDirectoryTo (edit->getTempDirectory (true));` and put the old ID back when the write fails. Copies already saved with the same ID stay in conflict until they are saved again under another name.

### session-2 [HIGH] [CONFIRMED] tracktion_EditPlaybackContext.cpp:847 - when the recording file cannot be made, the app shows REC, plays, and records nothing, without a word
- Steps: a project on a drive or in a folder that cannot be written (a read-only disk, no rights); arm a track, press R, sing, stop: no clip, no message.
- Why: prepareToRecordTarget returns the reason ("doesn't have write-access", "Couldn't create the file"), startRecording returns it as juce::Result::fail (:799), and prepareForRecording throws the result away: `startRecording (startTime, punchIn);`.
  performRecord then sets `playing = true` and returns a sync point, so `recording = true` (tracktion_TransportControl.cpp:309-311).
- Fix: prepareForRecording returns the juce::Result. In performRecord, both calls (:1470, :1586): `if (auto r = playbackContext->prepareForRecording (...); r.failed()) { engine.getUIBehaviour().showWarningAlert (TRANS("Recording"), r.getErrorMessage()); return std::nullopt; }`;
  in the second place also `playingFlag.reset();` and `playHeadWrapper->stop();` before the return.

### session-3 [HIGH] [CONFIRMED] WaveInput:876-877, 957-1040 with TransportControl.cpp:268 - pressing Cycle while recording cuts the take into cycle-long pieces and can put an empty clip in the song
- Steps: cycle off, its range bars 1-5; record a verse from bar 21 for a minute; press L (Cycle) or drag a cycle in the ruler. The recording stops, and nothing (a clip of zero length) is on the track.
- Why: `looping` changes first, then stopIfRecording() stops; stopRecording passes `params.isLooping = transport.looping` - the NEW value. splitRecordingIntoMultipleTakes chops the file by the cycle's length (file 1 is cut down to the first piece) and
  `endPos = jlimit (start + 0.5s, loopEnd, endPos)` gives loopEnd, which is before the start. Replayed: cycle 0-8 s, recording 40-100 s -> clip 40.0 .. 8.0 s; Clip makes that length 0. The sound is left only as `<name>.wav`, `_take_2`, ... in the project folder.
  The other way (cycle switched off while loop recording) puts all passes end to end into one clip. Moving the cycle range during a loop recording does not stop it; the new length is used for the cut (same lines).
- Fix: keep how the recording began: `bool looped; TimeRange loopAtStart;` in WaveRecordingContext, set in prepareToRecordTarget (`context.transport.looping && ! edit.recordingPunchInOut`, `context.transport.getLoopRange()`), and use them in applyRecording and
  splitRecordingIntoMultipleTakes instead of params.isLooping / the transport's range. MidiInputDevice's stopRecording needs the same. And in Main.cpp toggleCycle: `if (tr.isRecording()) { setStatus ("Stop the recording first"); return; }`.

### session-4 [HIGH] [CONFIRMED] Main.cpp:17010-17028 (a.crash), 16987 - the red crash bar comes back in File > Startup Window and replaces the open song without asking
- Steps: the app crashed; at the next start choose New Project (or From Template, drop files, or answer the "Recover session?" box). Work for an hour. File > Startup Window: the bar "closed unexpectedly" is there; click "Open as saved" or "Open the backup".
- Why: `crashed = project->crashedLastTime() && ! crashHandled`; crashedLastTime() stays true for the whole run and only a.open and a.crash set crashHandled. a.crash calls openRecovery / openProject / openProjectSafe directly - the only choice of the window
  without confirmDiscard. The unsaved song is gone; "Open the backup" now opens this session's own recovery copy, up to 2 minutes old.
- Fix: `crashHandled = true;` as the first line of a.newProject, a.openDialog, a.fromTemplate, a.dropFiles, and in the callback of "Recover session?" (:17176); in a.crash wrap the work: `then ([this, r] { window->main->confirmDiscard ([this, r] { ...as now... }); });`.

### session-5 [HIGH] [CONFIRMED] Project.h:880-895, 873-879 - Restore after a crash while the project's drive is not there breaks the song's links to its audio for good
- Steps: the song is on T9; T9 drops out and the app crashes (or is killed); start again without T9, "Restore". An untitled song with silent clips opens, nothing is said. Save As anywhere; plug T9 in: the clips stay silent in the new file.
- Why: `base = baseFileOf (state).existsAsFile() ? baseFileOf (state) : rf` takes the recovery file itself as the base, so "Audio/x.wav" is looked up beside recovery.maxs; saveAs (:745-756) then writes that wrong place into every clip as an absolute path.
  recoveryProject() returns File() for the same reason, so the song has lost its name. openRecovery never calls warnMissingMedia (openProject does). The same line stands in openProject:356 and restoreBackup:555 (a backup copied away from its song).
- Fix: `const auto b = baseFileOf (state); const auto base = b != File() ? b : rf;` (the paths only need the folder's name, not that it exists); keepAs: b too when it does not exist but is not isNoProject (b); add `warnMissingMedia();` at the end of openRecovery.
  When b's folder is missing, say first: "The project is on \"T9\", which is not plugged in. Plug it in, then restore." with [Try again] [Open without audio].

### session-6 [HIGH] [CONFIRMED] Main.cpp:15721-15722 with WaveInput:782-787 - Undo (or Delete Track) during a recording can remove the track being recorded, and its take is deleted from the disk
- Steps: Add Audio Track, arm, record; press Cmd+Z a few times (or Shift+Delete) while singing; stop.
- Why: the commands call the UndoManager directly. The engine's own Edit::undo() stops a recording first (tracktion_Edit.cpp:1272-1275), so the take becomes a clip; here the track goes, and at the stop `if (discardRecordings || ! clipOwner) { recordedFile.deleteFile(); return {}; }`.
- Fix: `case Cmd::undo: e.undo(); break; case Cmd::redo: e.redo(); break;`, the same in UndoHistoryPanel (undoB, redoB, goTo). Cmd::deleteTracks and the track menu's delete: `if (tr.isRecording()) tr.stop (false, false);` first.
  And in applyRecording delete the file only for discardRecordings: with no clipOwner keep it and return an error with its path.

### session-7 [MEDIUM] [CONFIRMED] WaveInput:776-777, 2029-2037, 2065-2069 - the drive drops out (or fills up) during a take: the song just stops, nothing says why
- Steps: record into a project on T9, pull the cable.
- Why: a failed appendBuffer only writes to the log and calls stopAllTransports; then applyRecording: `if (! rc->file.existsAsFile() || rc->file.getSize() == 0) return {};` - no error, no clip.
- Fix: in timerCallback after the stop: `engine.getUIBehaviour().showWarningMessage (TRANS("Recording stopped: the file could not be written. Check the drive."));` and in applyRecording return `tl::unexpected (TRANS("The recorded file is not there:") + "\n" + rc->file.getFullPathName())`.

### session-8 [MEDIUM] [CONFIRMED] Main.cpp:14513-14522 - Save As that fails says nothing
- Steps: File > Save As into a read-only place or onto a full disk; or New / Quit > Save on an untitled song and choose such a place.
- Why: `if (project.saveAs (target)) { ... }` has no else. Nothing is saved, nothing is said, and Quit simply does not happen.
- Fix: add `else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save failed", "The project could not be written to\n" + target.getFullPathName() + "\n\nNothing was closed. Choose another place.");`

### session-9 [MEDIUM] [CONFIRMED] WaveInput:1022, 940-945 - every cycle recording shows its first take twice, and one pass counts as two takes; the first take plays, not the last
- Steps: cycle on, record 3 passes: the clip says "take 1/4"; Comp shows 4 lanes, lane 4 = lane 1. Stop within the first pass: "take 1/2", both the same file.
- Why: filesCreated starts with the recorded file (:868) and the same file is added again after the original is cut down; every entry becomes a take. The clip's source stays file 1, so what is heard after the stop is the first pass.
- Fix: delete the second `filesCreated.add (recordedFile.getFile());` (:1022). For the last full pass: after the addTake loop, `wc->state.setProperty (IDs::source, <the source of the last take at least 90 % of the cycle long>, &edit.getUndoManager());`.

### session-10 [MEDIUM] [CONFIRMED] TransportControl.cpp:1458-1475 with WaveInput:975-1012 - Record pressed while the cycle is already playing: the start of the cycle is missing from every take
- Steps: cycle bars 5-9 playing, press R at bar 7, sing three rounds, stop.
- Why: recording starts at the present position (punchIn = currentPos) but is cut every cycle length from there: a take is bars 7-9 followed by 5-7, the clip shows only bar 7 to 9. What was sung in bars 5-7 lies hidden after the clip's end. (From a stop it starts at the cycle's start and is right.)
- Fix: remember the start in the context; in splitRecordingIntoMultipleTakes the first piece is `[0, loopEnd - punchStart]`, all later ones run from loopStart; the clip is placed at loopStart and the first piece gets that much silence in front (or is offered only for its own bars).

### session-11 [MEDIUM] [CONFIRMED] TopBar.h:1421-1434, 1446-1460 - pre-roll with the cycle on hides the beginning of the take
- Steps: Record menu > Pre-roll 1 bar, cycle bars 5-9 on, the playhead at bar 7, record.
- Why: startRecording leaves pre-roll out only for punch, not for the cycle. The engine starts at the cycle's start whatever the playhead says (:1495), and finishPreRoll then trims every new clip to `origin` = bar 7: bars 5-7 are hidden.
- Fix: `if (bars > 0 && ! t.isPlaying() && ! e.recordingPunchInOut.get() && ! t.looping.get())`.

### session-12 [MEDIUM] [CONFIRMED] Project.h:745-756 - Save As (also the first save of a new song), then Undo: a clip that comes back is silent
- Steps: new song, drop some files, delete one clip, save the song for the first time, Cmd+Z.
- Why: saveAs rewrites the paths only of clips on the tracks now. The deleted clip in the Undo list keeps "../../x.wav" or "Vocal_Take_1.wav", relative to the old place, and it is now read from the new one. An Undo of a take choice or of a rendered match brings back an old path the same way.
- Fix: before editRef moves, remember the old base (`oldBases.push_back (oldBase)`), and set the edit's resolver in makeEdit / newProject: `[this, h] (const String& p) { if (File::isAbsolutePath (p)) return File (p); auto f = h->getSiblingFile (p); if (! f.existsAsFile()) for (auto& b : oldBases) if (auto o = b.getSiblingFile (p); o.existsAsFile()) return o; return f; }` (clear oldBases in setEdit).

### session-13 [MEDIUM] [CONFIRMED] Session.h:440-444 - Undo after switching Low Latency off bypasses the plug-ins again, and nothing shows it
- Steps: Low Latency on, record, Low Latency off, Cmd+Z.
- Why: `p->setEnabled` writes with the UndoManager (tracktion_Plugin.cpp:98), but the marks `maxLLBypassed` / `maxLowLatency` are written with nullptr. Undo sets enabled = false again without a mark: the button is off, the plug-ins stay off, and the next Low Latency off does not bring them back. A save or render has them bypassed.
- Fix: it is not an edit: `p->state.setProperty (te::IDs::enabled, false, nullptr)` / `true` instead of setEnabled in both branches.

### session-14 [MEDIUM] [CONFIRMED] PluginWindow.h:869-883 - A / B, then Undo, then A: the settings of B are lost (new since f17d323)
- Steps: in a plug-in window set A, press B, change the sound, press A, press B, Cmd+Z (the sound is A again, the B button is still lit), press A.
- Why: A / B is an Undo step now, but abSlot is not part of it. switchAB first does `pi->getStateInformation (abState[abSlot])`: the sound of A is written over slot B. Every A / B comparison also fills the song's Undo list and empties Redo.
- Fix: A / B is listening, not an edit: call `pi->setStateInformation` directly as before (then flush with flushWithoutUndo), no PluginStateUndo there. Keep it for "copy A to B" only if that changes the sound.

### session-15 [MEDIUM] [CONFIRMED] Main.cpp:16465 - "Save" in the "Save changes?" box does not collect the audio, though the setting says every save does
- Steps: drop a file from Downloads into a saved song, Cmd+Q, Save. The file is not in the song's Audio folder; it goes missing when Downloads is emptied.
- Why: doSave and saveAsDialog call collectOnSave(); confirmDiscard calls project.saveBlocking() alone.
- Fix: `if (r == 1) { ...; collectOnSave(); if (project.saveBlocking()) then(); ... }`.

### session-16 [MEDIUM] [CONFIRMED] Main.cpp:6020-6068, 14539-14553 - collecting on save holds the window for the whole copy, hides its failures, and leaves samples out
- Steps: drop 40 stems from the internal disk into a song on T9, Cmd+S: the window stands still until every file is copied. With T9 nearly full: "Saved", and the files that did not fit are not mentioned. A song with sampler tracks: their samples are not in the folder.
- Why: copyFileTo and hasIdenticalContentTo run on the message thread; copyIn returns File() on failure and nobody counts it (a half-written copy may stay, and the next save then takes a second name). Only WaveAudioClip sources and takes are walked: Max Sampler's "file", the engine sampler's sounds
  and the Step Rack sample (absolute paths) are not, though the command says "Copies every audio file the project uses". Each collecting save also makes the Undo step "Collect media", so Cmd+Z after a save first does nothing visible, and Redo is emptied.
- Fix: list the files first, copy in runInBackground (progress), then point the clips there with `state.setProperty (te::IDs::source, ..., nullptr)` and save; delete a failed copy; end with "N files could not be copied: ..." as a warning; add the samplers' file properties.

### session-17 [MEDIUM] [CONFIRMED] Main.cpp:15386, Project.h:852-869, 588-599 - a backup that could not be written counts as made
- Steps: work while T9 is out (or its disk is full): no backup is written, nothing is said. File > Back Up Now: "Backup saved".
- Why: backupNow gives writeInBackground no `done`, writeTo's result is dropped, `changed.sinceBackup = false` is set anyway; Cmd::backupNow sets its message at once.
- Fix: `backupNow (std::function<void (bool)> done = {})`, passed on. The command says "Backup saved" or a warning from it. For the automatic one: on failure `savedSinceBackup = true;` and once per outage a red status line "The backup could not be written to <folder>".

### session-18 [MEDIUM] [CONFIRMED] Main.cpp:16076-16083, Project.h:549-562 - "Restore from backup" lists the backups of every song in the folder and restores them INTO the open song
- Steps: "Song" and "Song-v02" (Save New Version) share a folder and its Backups. In Song-v02 choose a backup of "Song"; Cmd+S: Song-v02 now holds the other version.
- Why: the menu takes "*.maxs" without looking at the title, and restoreBackup (f) uses the open file as the original. File > Open of the same backup does it right (baseOfCopy). The menu name is cut at the first "_", so "My_Song" shows as "My". "Restored backup ..." is shown even when restoreBackup returned false.
- Fix: list only names that begin with `project.getTitle() + "_"`, plus `project.getTitle() + "_previous"`; the label = the name without the date; `if (project.restoreBackup (f)) setStatus (...); else <could not open>`.

### session-19 [MEDIUM] [CONFIRMED] Main.cpp:14555-14565, Project.h:793 - Save as Template replaces a template of the same name without asking, takes an empty name, and says nothing when it fails
- Why: the box suggests the song's title ("Untitled"); saveAsTemplate writes straight over the file; an empty name gives a hidden file ".maxs" that no list shows ("Template saved"); no else for false. saveTrackTemplate (:5875) also replaces without asking.
- Fix: `name.trim()`, empty = keep the box open; `if (f.existsAsFile())` ask "Replace?"; else-branch "The template could not be saved".

### session-20 [MEDIUM] [CONFIRMED] WaveInput:132 with juce_File.cpp:851 - a project folder with # @ , ; or ^ in its name: recordings go into another folder
- Steps: a project in ".../Song #2/"; record: the take is in ".../Song 2/", a new folder beside it.
- Why: expandPatterns puts the whole path through File::createLegalPathName, which removes `"#@,;:<>*^|?`; getDestinationRecordingFile then creates that folder. With collecting on, the save copies the take once more; with it off the song needs the stray folder, and recovery (orphanedRecordings) does not look there. A track named "Lead / Dbl" makes a subfolder the same way.
- Fix: clean only the inserted names: `trackName = juce::File::createLegalFileName (track->getName())` (and editName), and return `s.trim()` without createLegalPathName.

### session-21 [MEDIUM] [CONFIRMED] Project.h:127-136, 1007-1034 - selecting another instrument during a MIDI recording leaves the keyboard on the old one afterwards
- Steps: record MIDI on "Piano", click "Bass" while recording, stop, play: Piano sounds although Bass is selected; clicking Bass again does nothing.
- Why: routeMidiTo sets `midiTarget = t->itemID` first; setTarget refuses while recording and its answer is dropped; later `midiTarget != at->itemID` is false, so it is never tried again. restartPlayback() also rebuilds the graph in the middle of the recording.
  Beside it: setTarget (move) makes a new destination without its `armed` mark, so selecting another instrument disarms the one that was armed for recording.
- Fix: at the top `if (edit->getTransport().isRecording()) return;` (midiTarget untouched), and when a recording ends call routeMidiTo for the selected track (TopBar's timer sees it). Carry the armed mark over only if the user armed it on the new track.

### session-22 [MEDIUM] [CONFIRMED] Main.cpp:17244 - Cmd+Q does nothing, without a word, while any window with a question or a dialog is open
- Steps: open Undo History, Action List, Import from Project, Comp takes or New from Template, press Cmd+Q (or shut the Mac down).
- Why: `if (getNumModalComponents() > 0) return;   // (already asking)`, but every showInWindow dialog and CallOutBox is modal, not only the save question. macOS is told "cancel", so a shutdown stops too.
- Fix: `closeAllDialogs(); ModalComponentManager::getInstance()->cancelAllModalComponents();` unless the open one is the save question (a flag set in confirmDiscard), then go on; for the save question bring it to the front.

### session-23 [MEDIUM] [CONFIRMED] Bridge.h:462-485 with tracktion_ExternalAutomatableParameter.h:296-299 - the Undo step for knobs of Intel plug-ins works only while the plug-in rests (the fix of 24 Dec is half done)
- Steps: play the song, turn a knob in an Intel plug-in's window, Cmd+Z.
- Why: while sound runs, readMoves() is called at the end of processBlock, on the audio thread; beginChangeGesture reaches parameterGestureChanged, which returns at once when it is not on the message thread. If the plug-in begins to play in the middle of a drag, the begin was counted and the end is lost.
- Fix: the audio thread only takes the values: push begin / end items into a small lock-free list (AbstractFifo) in BridgedPlugin, and the Editor's timerCallback sends them (it runs whenever the window is open).

### session-24 [LOW] [CONFIRMED] StartupWindow.h:500-506 - the Backups tab does not show the backups of songs never saved
- Why: it looks only beside the recent projects; "Unsaved Backups" (Music / Max Studio) is where backupDirForProject puts them, and that is just when they are needed. Fix: add `Settings::unsavedBackupDir().findChildFiles (...)` to `files`.

### session-25 [LOW] [CONFIRMED] StartupWindow.h:250, 345-351, 353-371, 124-131, 498 - small untruths of the Startup window
- "▶: hear its first 30 s" is written though no save makes that sound since 11 Nov (show it only when a card has audio). Return in the search field does not open the first card (the TextEditor keeps the key: set `search.onReturnKey = [this] { openCard (0); }`, `search.onEscapeKey` = clear).
  A .maxs dropped on the window is refused (accept it, act.open). A sample rate the device refuses stays shown (after setAudioDeviceSetup: `rate.setSelectedId ((int) device rate, dontSendNotification)`). Recent projects on a drive that is not there vanish without a word (show them grey, "not plugged in").
  Esc makes a new project (File > Startup Window with a song open: it asks to save) - Esc should be act.close.

### session-26 [LOW] [CONFIRMED] Main.cpp:5812, ChainClipboard.h:52-55, 138 - saving a track template, and copying plug-ins, still empties Redo
- Why: flushPluginStateToValueTree without flushWithoutUndo (the template one is new since f17d323). It can also add an Undo step that does nothing. Fix: `const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);` in saveTrackTemplateTo and in ChainClipboard's copy functions.

### session-27 [LOW] [CONFIRMED] Main.cpp:14494 - Safe Mode on a backup file: Cmd+S then saves into Backups
- Why: `project.openProjectSafe (f, f)` keeps the copy as the project's file; openProject handles copies (isCopy). It also has no isRendering check. Fix: in openProjectSafe `if (isCopy (f) && keepAs == f) keepAs = isNoProject (base) || base == f ? File() : base;`.

### session-28 [LOW] [CONFIRMED] Project.h:265-269 with tracktion_EditFileOperations.cpp:624-632 - a project file of 0 bytes opens as an empty song under its own name
- Steps: a drive pulled out while something wrote can leave a file of 0 bytes; open it: an empty arrange, no warning, and Cmd+S makes it final. (A damaged file that is not empty is refused, rightly.)
- Fix: in openProject after existsAsFile: `if (f.getSize() == 0) return false;`, and let openOrSay add "The file is empty. Its backups are in <folder>/Backups."

### session-29 [LOW] [CONFIRMED] Project.h:595, 82 - a failed save of one song makes the next clean quit look like a crash
- Why: lastSaveFailed is reset only by a later good save. "Don't Save", open another song, quit without a change: the lock stays, the next start says "closed unexpectedly". Fix: `lastSaveFailed = false;` in setEdit when the user gave the old song up (after onEditAboutToChange).

### session-30 [LOW] [CONFIRMED] Tools.h:308-326 - stretch marks stay old after the file was changed in the external editor (new since f17d323)
- Why: transientsWhenReady returns the cached hits by path only; sourceTransients compares the date, the paint path no longer does. Fix: `if (it != cache.end() && it->second.mod == f.getLastModificationTime()) return ...` (keep the date from a look once a second, not in every paint).

### session-31 [LOW] [PLAUSIBLE] Main.cpp:17248-17266 - a project double-clicked in the Finder while a question box is open
- Why: closeAllDialogs leaves AlertWindows open; "Save Track as Template" holds the old song's track (`keep`) and pressing Save then works on a track whose project is gone. Not proved that the box survives in every case. Fix: cancelAllModalComponents() in onEditAboutToChange, or answer "Finish the open question first".

### session-32 [GAP] [CONFIRMED] Project.h:438-449 - missing audio cannot be found again from inside the app
- The message names 8 files and says to put them back. No search in a folder, no "locate this file", no list of the clips; missing takes and samples are not mentioned at all. A renamed sample folder on T9 means every clip by hand. Every DAW he knows has it.
- Fix: the message gets [Find in a folder...]: search by file name (and length) under the chosen folder, on a worker, set the sources in one Undo step "Find missing audio"; the same in File > Find Missing Audio. missingMedia() also walks TAKES and the samplers.

### session-33 [GAP] [CONFIRMED] UndoHistory.h:114, Main.cpp:15588, 15672-15673 - the history cannot be used beside the work, and many lines say only "Change"
- launchAsync makes the window modal: the arrange behind it takes no click while it is open, although it is made "always on top" to be looked at beside it (he said the same of the performance meter in 0.1.6). Use showToolWindow.
- These commands give their step no name, so the engine's timer makes it ("" = "Change"), and two of them within 350 ms become ONE step: add track, delete track, mute / solo by key and in the header, next / previous take, explode takes, marker by key, stereo / mono, take reset, duplicate track, rename track, track on / off, add plug-in.
- Fix: `e.getUndoManager().beginNewTransaction ("Delete Track")` etc. at each of these places.

### session-34 [GAP] [CONFIRMED] Main.cpp:14504 - Save As always opens in the Projects folder
- For a song on T9 the chooser starts somewhere else, and he has to walk to the song's folder each time. Fix: start at `project.hasFile() ? project.getFile() : Settings::projectsDir().getChildFile (...)`.

# The changes since f17d323: verdict
Right and complete as read: recovery copy tied to its song (project-1, 6, 19, 20), copies from Recovered / Unsaved Backups / a moved Backups folder, template audio paths, "-v" versions, save without emptying Redo, takes in clipboard and import, beats in the clipboard, new tracks on paste, Clean Unused Audio with & and Cyrillic
names, Startup window asks before replacing (all but session-4), Finder open, Up / Down keys, Record pressed twice, a take kept on Quit, Glue / Bounce through HeardAlone, one Undo for Glue and Bounce, tempo points that hold, Slip, Paste Time in two parts, ripple, Step Rack Undo, FaderPort gesture, group balance, Track Manager copies,
DIM in the monitor, EQ solo off in renders, Rack removal, Max Guide's worker, Drum Kit's worker, browser search on a thread, comp cross-fades, Arranger joints and chords, render finishing off the window's thread, queue options, stretcher filling with takeOver, the second warp stretcher, the resampling way for plain clips.
Half done or new faults: session-14 (A / B), session-23 (Intel gestures), session-26 (template / chain flush), session-30 (stretch marks), session-4 (crash bar left out of main2-3's fix).

# Part 2 - inventory
Verdicts: ok = followed to its end, right; a number = the finding; np = not proved.

## Startup window
| element | what it does | verdict |
|---|---|---|
| New Project tile | new empty song with the settings below, asks first | session-4 (crash bar stays) |
| Cmd+N | the same | ok |
| Esc | the same | session-25 |
| Tempo (drag, type) | new.tempo 30-300 | ok |
| Signature | new.timeSig | ok |
| Key | new.key | ok |
| Start with | Empty / Beat starter / a template | ok |
| Sample rate | device rate at once | session-25 |
| Open tile, Cmd+O | the file chooser, asks first | ok |
| From Template tile | the cards window | ok |
| Drop place: audio, folders | new song, a track per file | ok |
| Drop place: .maxs | refused | session-25 |
| Tab Recent | existing files only | session-25 |
| Tab Templates | cards, click = new from it | ok |
| Tab Backups | beside recent projects, 40 newest | session-24 |
| Search | filters names | ok |
| Return in search | nothing | session-25 |
| Return in the window | first card | ok |
| Card click | open / from template, asks first | ok |
| Card right-click > Show in Finder | | ok |
| Card ▶ | old projects' 30 s | ok (hint: session-25) |
| Show all | all cards | ok |
| Wheel | rows | ok |
| Crash bar: Open the backup | newest state | session-4, session-5 |
| Crash bar: Open as saved | last project | session-4 |
| Crash bar: Safe mode | plug-ins out | session-4 |
| Change... (device) | Audio settings | ok |
| Show this window at startup | startup.mode | ok |
| Settings... | Settings | ok |
| Close button | goes on with the empty song | ok |

## New from Template
| element | what it does | verdict |
|---|---|---|
| Card click / hover | selects | ok |
| Double-click, Return, Create | makes it | session-1 (the template's ID) |
| Arrows | move the choice, scroll | ok |
| Wheel | scrolls | ok |
| Cancel, Esc | closes | ok |
| Remembered choice | newFromTemplateLast | ok |

## File menu and its dialogs
| element | what it does | verdict |
|---|---|---|
| New | asks, empty song | ok |
| New from Template | asks, cards | ok |
| Open | asks, chooser | ok |
| Startup Window | | session-4 |
| Open Recent (each) | asks, opens or says why not | ok |
| Save | background write, message on failure | session-16 |
| Save As | own folder, asks before replacing | session-8, 12, 34, 1 |
| Save New Version | next free -vNN | session-1 |
| Versions (each) | asks, opens | ok |
| Save as Template | | session-19 |
| Collect Media | copies into Audio | session-16 |
| Clean Unused Audio | lists, to the Trash | ok |
| Back Up Now | | session-17 |
| Restore from backup (each) | | session-18 |
| Show backups folder | | ok |
| Open in Safe Mode | | session-27 |
| Restore plug-ins taken out | back to their places, undoable | ok |
| Add to Render Queue (song, cycle) | saves, waits, adds | ok (a failed save is still added: np) |
| Save changes? Save | writes now, stays when it fails | session-15 |
| Save changes? Don't Save | goes on | session-29 |
| Save changes? Cancel, Esc | stays | ok |
| Quit, close button | asks; a render is waited for | session-22 |
| Finder double-click | asks, opens | session-31 |
| Two Finder files at once | the first of several is not found | np |

## Without a button
| element | what it does | verdict |
|---|---|---|
| Automatic backup | every N minutes, not in a render | session-17 |
| Recovery copy | 2 min, waits for the stop up to 3 | ok |
| Thinning of backups | newest N, hourly, daily | ok |
| _previous.maxs | the file before each save | ok (not on Save from the quit box) |
| Recovered/ copies | 20 kept | ok |
| "Recover session?" Restore | | session-5 |
| "Recover session?" Safe mode | | session-5 (same base) |
| "Recover session?" Start fresh | | session-4 |
| "Recordings found" | new tracks at bar 1, one Undo | ok |
| Project lock message | another Max Studio | ok |
| Missing files message | first 8 | session-32 |
| Second try for plug-ins | 0.5 s after opening | ok |
| Song's picture | from the work, 30 ms | ok |
| Drive gone: save | message, stays unsaved | ok |
| Drive gone: backup | | session-17 |
| Drive gone: recording | | session-7 |
| Read-only: recording | | session-2 |
| Read-only: save | message | ok |
| Read-only: Save As | | session-8 |
| Background jobs on a project change | dropped by editSerial | ok |
| 5 ms fades on new clips | not at cuts, not after Undo | ok |
| Solo takes its sends along | past Undo | ok |
| Idle tracks sleep | past Undo | ok |

## Track templates
| element | what it does | verdict |
|---|---|---|
| Save Track as Template | plug-ins, sends, no clips | session-19, 26 |
| Insert Track from Template | new IDs, one Undo | ok |
| Load onto a track | keeps name, clips; one Undo | ok |
| Show templates folder | | ok |

## Undo
| element | what it does | verdict |
|---|---|---|
| Undo, Redo (keys, menu, FaderPort, Komplete) | | session-6 |
| Undo / Redo in a plug-in window | only its own steps | ok |
| Undo History: open, close | | session-33 |
| Line click, Return | goes there | session-6 |
| Undo, Redo, Clear buttons | | session-6 (Undo, Redo); Clear asks nothing: ok |
| Steps kept 30-2000 | per project at opening | ok |
| Clips: move, trim, split, fade, slip, stretch | one named step | ok |
| Notes, velocities | one named step | ok |
| Faders, pan, sends by drag | one step per drag | ok |
| Track on / off | mark and state together | ok (no name: session-33) |
| Low Latency | | session-13 |
| Preset, reset, paste settings | whole state back | ok |
| A / B | | session-14 |
| Step Rack steps, length, swing | clips follow | ok |
| Pattern placed, added, cloned | placing: a step; the pattern itself: none | np |
| Collect on save | | session-16 |
| Max AI: Undo all | only when nothing came after | ok |
| Record arm | not in Undo, by design | ok |

## Recording
| element | what it does | verdict |
|---|---|---|
| Record button, R, controllers | starts; again = stop, take kept | session-2, 10 |
| Space while recording | stops, take kept | ok |
| Count-in button and menu (5) | none, 1-2 beats, 1-2 bars | ok |
| Pre-roll menu (4) | plays before, trims after | session-11 |
| Punch button and menu | only inside the cycle; both at once refused with a message | ok |
| Cycle recording | takes | session-9 |
| Cycle or its range changed while recording | | session-3 |
| Playhead moved while recording | stops, take kept | ok |
| Input changed while recording | refused by the engine; the strip shows the old one again | ok |
| R of the track recording now | its take ends there | ok |
| R of another track while recording | joins in | np (its error is not shown) |
| Track selected while recording | | session-21 |
| Track deleted, Undo while recording | | session-6 |
| New / Open / Quit while recording | becomes a clip first | ok |
| Next / Previous Take, Explode | file takes too | ok (names: session-33) |
| Comp: drag, click on a lane | | session-9 (double lane) |
| File name and folder | beside the project | session-20 |
| Bit depth | 16 / 24 / 32 | ok |
| Disk nearly full | said under 5 GB, stopped under 50 MB | ok |
| Capture MIDI | clip from what was played | ok |

# Not looked at
On a real Mac: nothing (no build, no drive pulled, no device). Read only in part: the changes in MaxVoicePlugin.h, SongRead.cpp / RackModule.cpp (maxdsp), RebuildSong.h, MatchReference.h, MaxAIKnowledge.h, MaxAIRebuild.h, MaxAIListen.h, ChannelStrip.h's end, the last part of RenderDialog.h / RenderQueue.h, MaxAI.h's drawing,
ClipRate users in the drawing code. Test hooks and self-tests were skipped.
