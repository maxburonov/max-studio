# Code read from zero - part "main" (snapshot /home/claude/wt/read)

Method: reading only. No program was written, nothing was built, run or heard. CONFIRMED = follows from the code read on both sides;
PLAUSIBLE = one step (named) was not checked. Line numbers are the snapshot's; Main.cpp = src/Main.cpp.
Count: 1 HIGH, 7 MEDIUM, 30 LOW, 1 GAP = 39. "Known" marks were added after the findings were written (see "Known before?").

## HIGH

### main-1 [HIGH] [PLAUSIBLE] RebuildSong.h:401-421 - Rebuild Song's "Drum Kit - my library" holds a track of the project over a background thread
- Steps: Rebuild Song with a drum stem on "Drum Kit - my library"; while it listens to the library, open another project.
- Why: `te::Track::Ptr keep (t)` goes into Thread::launch and into its callAsync. The window is closed (sp == nullptr, 415), but `keep` is let go only when the lambdas end, after its Edit is gone. The same kind of crash was fixed elsewhere by keeping IDs (Main.cpp:548-554 "released after that project was gone = crash"; the drumKit step, 14437). Not checked: that the crash really happens here (it was not run).
- Fix: capture `const auto id = t->itemID; const auto serial = project.editSerial;` instead of `keep`; in the callAsync `if (sp == nullptr || sp->project.editSerial != serial) return; auto* tr = te::findTrackForID (e, id); if (tr == nullptr) { sp->pendingFinish ("the track is gone"); return; }` then build on *tr.

## MEDIUM

### main-2 [MEDIUM] [CONFIRMED] Main.cpp:6413 - Bounce in Place of chosen clips also takes the clips between them that were not chosen
- Steps: three clips in a row on one track; select the first and the third; Bounce in Place with the original "mute" or "delete".
- Why: the range runs from the first to the last chosen clip, and `done2` takes every clip lying inside it. The middle clip is in the file and is muted / removed with the others.
- Fix: in the loop at 6413 add `project.getSelection().isSelected (c)` to the condition (read the selection into a list before the first render).

### main-3 [MEDIUM] [CONFIRMED] Main.cpp:6557, 12027, 383 - saving while an Auto FX or Match preview plays stores a muted track
- Steps: Match to Reference > "With the song" (the vocal's track is muted for the preview); an automatic backup, a recovery copy or Cmd+S is written meanwhile; the program closes without another save, or that copy is opened later.
- Why: the mute is written into the project's own state (`state.setProperty (mute, true, nullptr)`), and `onBeforeWrite` (383) only stores the view. The reopened song has a silent vocal (or AUTO FX folder).
- Fix: in onBeforeWrite set `autoFxMutedFolder`'s mute to false, and set it back after the write (a matching onAfterWrite); or call autoFxStopListening() there for Cmd+S.

### main-4 [MEDIUM] [CONFIRMED] Main.cpp:14634-14635; RebuildSong.h:279 - Mute and solo made by Max AI and Rebuild Song are not in Undo
- Steps: "mute everything but the vocal", then "Undo all": the panel says "the project is as it was", the tracks stay muted. When they were the only steps it says "Other changes came after it". Rebuild Song, then Undo: the new tracks go, the original stems stay muted, so the song is silent there.
- Why: `t->setMute / setSolo`: a track's mute is bound with a null undo manager (tracktion_AudioTrack.cpp:111, FolderTrack.cpp:17).
- Fix: `t->state.setProperty (te::IDs::mute, onOff(), &project.getEdit().getUndoManager())`, the same with solo, as unmuteAll does (16541-16542).

### main-5 [MEDIUM] [CONFIRMED] Main.cpp:12115 - the matched take is written with 24 bits: a 32-bit float recording over 0 dB is clipped, also outside the matched part
- Why: the file is a copy of the whole recording ("the rest bit for bit"), but the bit depth is fixed at 24. Settings allow 32-bit float recording.
- Fix: `r->usesFloatingPointData ? 32 : jmax (24, (int) r->bitsPerSample)`, as the stem writer does (12300).

### main-6 [MEDIUM] [CONFIRMED] AutoFxDialog.h:1264 - loading one of my Auto FX presets forgets the song's key
- Steps: a project with its key set; Auto FX > My presets > any preset.
- Why: `settings = fromVar (...)`: toVar / fromVar (119-150) do not carry keyTonic / keyMinor, so keyTonic becomes -1 ("found in the vocal"). The constructor (276) and line 552 put the key back, this place does not. The harmonies then follow a key guessed from the vocal.
- Fix: after 1264: `if (source != nullptr) { settings.keyTonic = source->key.tonic; settings.keyMinor = source->key.minor; }`.

### main-7 [MEDIUM] [CONFIRMED] RebuildSong.h:278-280, 370-373 - when a later clip of a stem fails to convert, the original stem is muted or deleted all the same
- Steps: a stem cut in three clips, "Delete" for the original; the third clip gives no notes. The part ends early and the whole stem is gone.
- Why: only the first clip's job stops its group (`i == 0`); a failure of clips 2..n leaves a note in the status line.
- Fix: put a group with any failed clip into a second set and skip its "Delete" / "Mute" job ("the original stays: clip 3 was not converted").

### main-8 [MEDIUM] [CONFIRMED] Main.cpp:5791-5802 - Export MIDI leaves out pedal, controllers, pitch bend, aftertouch and sysex without a word
- Why: only notes are written; glueMidi carries them. Also LOW: a tempo ramp becomes a step; the old file is deleted first and a write failure is reported as "No MIDI notes to export" (5809-5823).
- Fix: write the sequence's controller events at the same beats as the notes; write to a temporary file, then move; two different messages. Known: midi-12.

## LOW

### main-9 [LOW] [CONFIRMED] Main.cpp:12020-12028 - Match "With the song": the vocal's AUTO FX keep playing, though the comment says both are quiet
- Why: 12027 sets autoFxMutedFolder to the vocal's track, so autoFxListen (6554) no longer looks for the AUTO FX folder. Also `v->editStart` is from when the window opened.
- Fix: a list of muted tracks instead of one pointer; ask the clip for its present start.
### main-10 [LOW] [CONFIRMED] MaxAI.h:1215-1224, 1291 - after a change, a question to Max AI (Key or Offline brain) breaks "Undo all"
- Why: an answer with no steps still replaces `planTitle`, and the bar with "Undo all" stays from the earlier change. undo() looks for the new name and says "Other changes came after it", which is false.
- Fix: set planTitle only when `! pending.empty()`.
### main-11 [LOW] [CONFIRMED] MaxAI.h:886, 831 - the brain can be switched while a request runs
- Why: send() reads brain() again each round. From "Key" to "Plan" in the middle: startLive() sends only the request, what was looked at and done is lost, and a second undo step begins. Fix: ignore the switch while busy, or keep the brain in ask().
### main-12 [LOW] [CONFIRMED] Main.cpp:15787 - "Max AI: Clear the Conversation" while it works resets the panel, but the top bar goes on showing "working". Fix: refuse while busy, or call host().state (visible, false).
### main-13 [LOW] [CONFIRMED] GridToAudio.h:293 - Grid to Audio deletes every tempo change after the recording
- Why: removeTemposBetween (…, 1.0e7). A song with a tempo map after the clip loses it; the message does not say so (Undo brings it back). Fix: remove only up to the last line and set the earlier tempo again there; or say "N later tempo changes were removed".
### main-14 [LOW] [CONFIRMED] MaxAISong.h:50-57 - Max AI reads a reversed stem forwards and ignores the clip's gain (GridToAudio.h:62 and AIGen.h:754 do count them). Fix: a `reversed` and a `gain` in ClipBit, used in readStem.
### main-15 [LOW] [CONFIRMED] MaxAIRebuild.h:104-106, MaxAISong.h:172, AIGen.h:448-457 - a looped MIDI clip is read as one pass
- Why: getSequence() without the repeats: "notes", checkPart and the song structure see silence in the later passes. Fix: getSequenceLooped() for looping clips, as Export MIDI does (5791).
### main-16 [LOW] [CONFIRMED] Main.cpp:15596 - Choose External Editors: Cancel loses the editor. Fix: set only on a result. Known: code-22.
### main-17 [LOW] [CONFIRMED] Main.cpp:17589 - the Editors button is lit by the piano roll or the Step Rack, not by the audio editor (the command's tick, 15935, counts piano and audio editor). Fix: `pianoVisible || audioEdVisible`. A rest of commands-16.
### main-18 [LOW] [CONFIRMED] Main.cpp:13516-13551 - the "Learn ... (temporary)" track is an ordinary track of the project: a save or backup while it learns stores it, and nothing removes it on opening. Fix: mark it (`maxTemporary`) and remove marked tracks on load.
### main-19 [LOW] [CONFIRMED] Main.cpp:15534, 13127 - Strip Silence, Normalize, Reverse, Warp, Quantize and others work on a frozen track and nothing is heard. Fix: the frozenClips() question the other clip commands have (16116). Known: arrange-43.
### main-20 [LOW] [CONFIRMED] Main.cpp:12875-12884 - slipping a MIDI clip's contents moves the notes and leaves pedal and controllers. Fix: move the controller events by the same beats.
### main-21 [LOW] [PLAUSIBLE] Main.cpp:15427, 16154-16178 - Cut Section, Insert Silence, Paste Time and Duplicate Time do not stop a recording first (Undo, Delete Track and Cycle do). Not checked: what the engine does then. Fix: stopRecordingFirst().
### main-22 [LOW] [PLAUSIBLE] Main.cpp:14535-14550 - Max AI "compare": when the render cannot start (null) the step never ends and tracks switched on for it stay so ("listen" asks, 13952). Fix: the same check for both renders.
### main-23 [LOW] [PLAUSIBLE] Main.cpp:8410, 18130-18132 - detached background threads use the engine and are not waited for at quit. Fix: count and wait. Known: code-18.
### main-24 [LOW] [CONFIRMED] Main.cpp:13622 - a plug-in with no presets is searched on the disk again at every Max AI look, on the message thread. Fix: ask the time stamp, not `kept.second.empty()`.
### main-25 [LOW] [CONFIRMED] Main.cpp:7656-7668 - F7 with the audio editor open and nothing to open shows both editors. Fix: close the audio editor first.
### main-26 [LOW] [CONFIRMED] Main.cpp:6901 - Auto FX files are 24-bit: an effect over 0 dB is clipped. Fix: 32-bit float.
### main-27 [LOW] [CONFIRMED] Main.cpp:7163, AutoFxDialog.h:449-464 - "Another one here" tries up to 40 times on the message thread, and says nothing when none fits. Fix: a background job, and a message.
### main-28 [LOW] [CONFIRMED] MediaBrowser.h:1282, 1297 - a preview started with the song repeats for ever after the song stops, with Loop off
- Why: setLooping (true) at the start; keepWithSong only clears `withSong`. Fix: at 1297, when q < 0: `readerSource->setLooping (loopB.getToggleState());`.
### main-29 [LOW] [CONFIRMED] BrowserPreview.h:36 - after a time signature change (4/4 to 6/8) the preview starts at the wrong place: all beats before are counted with the present denominator. Fix: sum quarters signature by signature.
### main-30 [LOW] [CONFIRMED] SettingsCore.h:194 - "Reset all" deletes the Claude API key; resetting a page keeps it. Fix: the same exception. Known: code-19.
### main-31 [LOW] [CONFIRMED] SettingsCatalogue.h:441 - "Settings exported" also when the file could not be written. Fix: ask exportTo's result.
### main-32 [LOW] [CONFIRMED] SettingsCatalogue.h:227 - the help names "Options > Channel EQ"; the menu is View > More options > Channel EQ. Fix: the text.
### main-33 [LOW] [CONFIRMED] StartupWindow.h:534-550 - every letter typed in the search starts a thread that reads up to 40 projects; older ones go on to the end. Fix: a shared atomic generation, asked in the loop.
### main-34 [LOW] [CONFIRMED] Stream.h:718 - with the spectrum frozen, the peak labels go on moving. Fix: use the snapshot's peaks.
### main-35 [LOW] [PLAUSIBLE] Stream.h:435-447 - one silent connection holds up the phone stream's door for 3 s, and sendAll has no time limit. Fix: a short waitUntilReady, and a limit on writing.
### main-36 [LOW] [PLAUSIBLE] MatchReference.h:48, 374 - the chosen reference is a raw te::Track* kept while the window is open. The window is modal, so only a background job or Undo from elsewhere could remove the track. Fix: keep its itemID.
### main-37 [LOW] [PLAUSIBLE] NeuralModels.h:421-428 - audio for the note reading goes from 48 to 22.05 kHz by straight lines without a filter, so highs fold into the notes. Not measured. Fix: the filtered way of readStereo (540).
### main-38 [LOW] [CONFIRMED] PeakFiles.h:76, BrowserIndex.h:221, PerfLog.h:33, NeuralModels.h:56, 66 - these write to ~/Library/Max Studio, not ~/Library/Application Support/Max Studio as the comments and the button say. Fix: Settings::appDataDir(), moving the old folder once.

(Also seen, LOW PLAUSIBLE, one line: bridge/BridgeMain.cpp:366-369 cuts an Intel plug-in's MIDI longer than 3 bytes (sysex) to 3 bytes and sends it; :355-358 passes the dry signal undelayed on bypass - whether the host uses that flag was not settled.)

## GAP

### main-39 [GAP] [CONFIRMED] Main.cpp:18130 - quitting while a stem split or another long job runs asks nothing; the work is lost. Fix: one question, "Stem Splitter is still working - quit?".

## Known before? (compared after writing, by their finding lines and by searching for each subject; the other reports were not read in full)
- Known: main-8 = midi-12; main-16 = code-22; main-19 = arrange-43; main-23 = code-18; main-30 = code-19.
- Partly known: main-4 has the cause of mixer-17 and render-settings-15 (fixed there, left here); main-17 is a rest of commands-16; main-7 comes with the tools-37 fix.
- Not found in the other reports: the rest. The snapshot may be behind fixes still being made.

## Files read
Main.cpp, 18188 lines: the MainWindow / MainComponent / app class, commands, Max AI steps. READ 1-801, 5660-7679, 7860-8661, 11535-18188. SKIPPED as test code: 802-5659 (MAXSTUDIO_SHOT hooks), 7680-7859 (monkey test), 8662-11534 (runSelfTest).
Read in full (lines, what for):
- MacKeys.mm 210 - keys from plug-in windows. The only .mm of ours; the others under tracktion_engine are third-party and were not read.
- MediaBrowser.h 1466 - file browser; BrowserPreview.h 169 - preview in key / tempo; BrowserIndex.h 382 - library search
- StartupWindow.h 623 - project start window
- SettingsWindow.h 945, SettingsCatalogue.h 607, SettingsCore.h 316 - settings window, list, store; AudioDevicePanel.h 292 - audio device
- Stream.h 1048 - phone stream and spectrum window
- RebuildSong.h 507 - stems to instruments; MatchReference.h 1513 - vocal tuned to a reference; AutoFxDialog.h 1623 - Auto FX window; StemSplitUI.h 249 - Stem Splitter window
- Neural.h 554, NeuralModels.h 563 - neural models and their files
- MaxAI.h 1620 - panel and brains; MaxAIBridge.h 372 - Claude Code session and tools; MaxAIKnowledge.h 273 - its text; MaxAIListen.h 207 - measuring; MaxAIRebuild.h 204 - groove and notes; MaxAISong.h 262 - song reading, sound picking
- AI.h 320 - what a track is; AIGen.h 782 - beat, chords, bass, melody, form, balance; GridToAudio.h 818 - grid onto a recording
- PerfLog.h 606 - performance log; PeakFiles.h 296 - waveform peaks
- bridge/BridgeMain.cpp 704, BridgeProtocol.h 271, BridgeShm.h 101, Vst2Host.h 442, Vst2Clean.h 157 - the Intel plug-in helper
No file of the part is unfinished.
