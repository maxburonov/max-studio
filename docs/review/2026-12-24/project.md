Read in full: src/Project.h 1-1756, Common.h 1-1941, Bridge.h 1-923, bridge/BridgeMain.cpp 1-696, BridgeProtocol.h, BridgeShm.h, Vst2Clean.h, Vst2Host.h, PerfLog.h 1-602, Everyday.h, PeakFiles.h, BrowserIndex.h, MediaBrowser.h 1-1209, StartupWindow.h 1-580, NewFromTemplate.h, ImportProject.h, PluginWindow.h 1-1306, Plugins.h, UnusedAudio.h, MidiImport.h; followed into Main.cpp (save / open / recovery / quit), Clipboard.h, the engine (SourceFileReference, ExternalPlugin, PluginNode, Renderer, WaveInputDevice) and JUCE (UndoManager, XmlElement, plug-in formats). Only looked over: drawing code (look and feel, palettes, icons, cards). Nothing was built or run: "CONFIRMED" = followed through the code, not reproduced.

## HIGH

### project-1 [HIGH] [CONFIRMED] Project.h:832 - after a crash in a song started from a template, Restore opens it AS the template: Cmd+S overwrites the template
- Steps: New from Template > work without saving > a backup or recovery copy is written > crash > Restore (or Safe mode) > Cmd+S.
- Why: `newFromTemplate` loads with the template as base (767 -> 239 `makeEdit (.., f)` -> `editRef`). Every copy stores that path as `maxBaseFile` (532). `recoveryProject()` (818-823) only leaves out files in the temp folder, so it returns `Templates/X.maxs`; `openRecovery` (832, 835) makes it the project's file. Main.cpp:16261 and 16426 (safe mode) do the same. `save()` then writes the song over the template, with no question.
- Also: takes recorded before the first save go into the Templates folder (WaveInputDevice.cpp:90-107 uses the base file's folder).
- Fix: in `recoveryProject()` return `File()` when `b.isAChildOf (Settings::templatesDir())`. Better too: use the temp "untitled.maxs" as the base of a project made from a template (see project-7 for its clips).

### project-2 [HIGH] [CONFIRMED] Bridge.h:426 - in a render an Intel plug-in that is late for ONE block can be killed at once and bypassed for the rest of the file
- Steps: render a song with an Intel plug-in and other plug-ins; the Intel one keeps up for at least 200 blocks (about 2 s at 512), then one block takes longer.
- Why: the loop allows 200 tries, meant as 200 x 20 ms = 4 s. `waitDone` (BridgeShm.h:81-91) returns at once when the "done" semaphore has a count left. The helper posts one per wake (BridgeMain.cpp:378); the host takes one only when it has to wait, so every block that was ready in time leaves one behind. With 200 left, all tries are used up in well under a millisecond, `outAvail() < n` is still true, and `markHung` (429, 510-515) sends SIGKILL. The dry signal passes from there on. `prepare` drains the count, but only at the start of the render.
- Check on the Mac: "HUNG ... at render block" in bridge.log.
- Fix: wait by the clock: `const auto end = Time::getMillisecondCounter() + 4000; while (shm->outAvail() < n && connection.isAlive() && Time::getMillisecondCounter() < end) channel.waitDone (20);`

## MEDIUM

### project-3 [MEDIUM] [CONFIRMED] UnusedAudio.h:72 - Clean Unused Audio does not see files with "&" or non-ASCII names in other versions and backups, and offers them for the Trash
- Steps: a take "Вокал 1.wav" or "Lead & Dbl.wav" is used only by Song-v01 or a backup, not by the open version, and is older than 24 h > Clean Unused Audio > Move to Trash.
- Why: the other project files are searched as raw text. JUCE writes "&" as `&amp;` and every non-ASCII character as `&#1042;` (juce_XmlElement.cpp:216-255), so `text.contains (name)` is false. The open project is read from the tree and is right. The dialog says no version and no backup uses them.
- Fix: parse each file (`parseXML` + `ValueTree::fromXml`) and use `collectStrings`; or also search for the escaped form. A file that cannot be parsed: treat every candidate as used.

### project-4 [MEDIUM] [CONFIRMED] bridge/Vst2Host.h:285 - Intel VST2 plug-ins never get the song's tempo or position (always 120 BPM, bar 1, stopped)
- Steps: an Intel VST2 delay or tremolo set to tempo sync, in a song that is not 120 BPM.
- Why: `updateTime` (402-419) fills the plug-in's time from `position`, set only by `setTransport`, which nobody calls. BridgeMain.cpp:491 sets a playhead, but `Vst2Instance` never reads `getPlayHead()`. VST3 and AU are right.
- Fix: at the start of `updateTime`: `if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) position = *p;`

### project-5 [MEDIUM] [CONFIRMED] Bridge.h:424 - Intel plug-ins are never told that a render is offline
- Steps: render with an Intel plug-in that works in the background or has an offline mode.
- Why: the engine calls `setNonRealtime (true)` on our `BridgedPlugin` and prepares it, but nothing passes it on: `SharedBlock::nonRealtime` (BridgeProtocol.h:147) is neither written nor read, and the `prepare` message has no such field. The plug-in in the helper runs in real-time mode faster than real time - the state that Renderer.cpp:18-23 records as the cause of crackle and late tracks. Which of his plug-ins are affected: not known.
- Fix: write `shm->nonRealtime = isNonRealtime()` before the prepare request; in the helper's `prepare` case call `proc->setNonRealtime (...)` before `prepareToPlay`.

### project-6 [MEDIUM] [CONFIRMED] Project.h:686 - after Save As, Save New Version or a change of project, the recovery copy of the previous file stays and is offered after a crash
- Steps: work in Song (recovery copy written) > Save New Version (Song-v02) > crash before the next copy (2 minutes; longer if nothing changes) > Restore.
- Why: only `writeInBackground` deletes the recovery copy after a save (552). `saveAs`, `saveBlocking` and `setEdit` do not. `bestRecoverySource` (885-895) finds a copy newer than Song.maxs and offers it: an older state than Song-v02, tied to Song.maxs, so Cmd+S overwrites the old version. After a change from project A to B it offers A.
- Fix: delete `recoveryFile()` after a successful `writeTo (.., true, ..)`, and in `openProject` / `newProject` / `newFromTemplate` once the new project is in place.

### project-7 [MEDIUM] [CONFIRMED] Project.h:746 - a template saved from a song that has audio clips opens with those clips silent, without a word
- Steps: a saved song with audio in its folder > Save as Template > New from Template.
- Why: the clips' paths are written relative to the song ("Audio/x.wav"; Collect is on by default). `newFromTemplate` resolves them from the Templates folder, and it does not call `warnMissingMedia`.
- Fix: in `saveAsTemplate` write a copy of the state with absolute clip and take paths; call `warnMissingMedia()` in `newFromTemplate`.

### project-8 [MEDIUM] [CONFIRMED] Project.h:317 - copies from "Recovered" and "Unsaved Backups" open with their audio missing, and Cmd+S writes into the copy
- Steps: after a crash choose Start fresh, later File > Open > Recovered/recovery_....maxs or Unsaved Backups/Untitled_....maxs.
- Why: only a parent folder named exactly "Backups" is opened against its `maxBaseFile`. These two folders are opened as ordinary projects, so relative paths are looked for beside the copy. `openProjectSafe` (443) has the same test.
- Fix: one `isCopy (f)` for all three folders; for these two open against `baseFileOf` and keep the project untitled when the base is the temp file or a template.

### project-9 [MEDIUM] [CONFIRMED] Project.h:320 - a backup from a project folder that was copied or moved opens against the OLD place
- Steps: copy the project folder to another drive in Finder; there open Backups/Song_....maxs (File > Open, or the Startup window's Backups tab); Cmd+S.
- Why: `maxBaseFile` is the absolute path at the time of the backup. If the old folder still exists, the original project is overwritten. If it is gone, the backup opens as a project inside Backups: audio missing, and the save goes there. File > Restore backup is right (it uses the open project).
- Fix: first try `f.getParentDirectory().getSiblingFile (base.getFileName())`, then `base`.

### project-10 [MEDIUM] [CONFIRMED] PluginWindow.h:168 - the greyed Undo / Redo buttons in a plug-in's window still work, and undo the last change of the whole project
- Steps: move a clip > open an EQ window > click the grey Undo (its tip: "this plugin's changes only"): the clip moves back.
- Why: `enabledFn` is read only when painting (376, 440); `onClick` calls `undo()` without a test. The same two items in the "..." menu (877-878) are really disabled.
- Fix: `if (undoIsOurs (false)) ...undo();` and the same for redo.

### project-11 [MEDIUM] [CONFIRMED] PluginWindow.h:779 - Undo after loading a preset (also Reset, Randomize) takes a step but the plug-in keeps the new sound
- Steps: load a saved preset in a VST3 / AU window > Undo.
- Why: a transaction "<plug-in>: preset" is opened, and the only thing in it that Undo can put back is the stored `state` text (ExternalPlugin.cpp:1146). On Undo that text goes back, but `ExternalPlugin::valueTreePropertyChanged` (2227) handles only the bus layout: the instance never gets the old state. The next save writes the new sound again. A / B and Paste settings write the state the same way.
- Fix: an UndoableAction holding the state before and after, whose undo / redo calls `setStateInformation` (like `PluginParamUndo::Change`).

### project-12 [MEDIUM] [CONFIRMED] Common.h:1304 - click a fader's dB value and press Return without typing: the level drops by its own value
- Steps: fader at -6.0 > click the number > Return: the fader goes to -12.0. The same for sends, pan and width with a negative value. Typing "-6" also changes by -6, while the box says "-6 = set".
- Why: `askValue` puts the current text into the field and `parseValueEdit` reads a leading "-" as a change (ChannelStrip.h:1167-1170, 1323-1326). The self-test (Main.cpp:8641) expects a change, the hint promises a set.
- Fix: in `askValue` do nothing when the text is unchanged. Which rule "-6" follows is the user's choice; then make the hint and the code agree.

### project-13 [MEDIUM] [CONFIRMED] Project.h:876 - a backup, recovery copy or save can empty Redo and add an undo step that does nothing
- Steps: change a third-party plug-in, undo a few steps to compare, wait for the recovery copy (2 minutes) or press Cmd+S > Redo is gone.
- Why: `flushState` writes each plug-in's state with the edit's UndoManager (ExternalPlugin.cpp:1119-1148). When a state text differs from the stored one, `UndoManager::perform` takes the redo steps away (juce_UndoManager.cpp:160). If a new transaction was due, the state change becomes a step of its own. It happens only when some plug-in's state differs; how often in his projects: not measured.
- Fix: flush without undo for saves (a flag on the edit that makes `flushPluginStateToValueTree` / `flushBusesLayoutToValueTree` use a null UndoManager).

### project-14 [MEDIUM] [CONFIRMED] Bridge.h:461 - knobs turned in an Intel effect's window while stopped do not mark the project as changed: Quit does not ask
- Steps: open a saved project, leave it stopped for a few seconds, turn a knob in an Intel compressor's window, Cmd+Q.
- Why: the helper's knob moves are read only in `processBlock`. With "Rest plug-ins while stopped" (on by default) the engine does not call a quiet effect (PluginNode.cpp:242-268), so `fromBridge` -> `markAsChanged` never runs and `hasChanged()` is false. If anything else was changed, the save asks the plug-in for its state and the setting is kept.
- Fix: read `paramsToHost` on the message thread (the editor's 60 Hz timer) while the plug-in is resting, with one reader at a time; or have the helper send a "changed" message.

### project-15 [MEDIUM] [CONFIRMED] ImportProject.h:320 - tracks imported from another project lose their other takes, and everything imported from a backup is silent
- Steps: (a) import a vocal track with takes / comp lanes, switch the take; (b) choose a file from a Backups folder as the source.
- Why: `absolutise` rewrites only an AUDIOCLIP's own `source`; the children of TAKES keep paths relative to the other project. Paths are made from the chosen file's folder, which for a backup is Backups itself, not `maxBaseFile`.
- Fix: rewrite `source` in the children of TAKES too, and use the folder of `Project::baseFileOf (sourceState)` for a copy.

### project-16 [MEDIUM] [CONFIRMED] MediaBrowser.h:374 - shortcuts to folders on a drive that is not plugged in are deleted for good at the next change of any shortcut
- Steps: shortcuts on T9 > start without T9 > add, rename, move or remove any shortcut > plug T9 in: its shortcuts are gone.
- Why: `buildPlaces` leaves out folders that are not there, and `saveShortcuts` (408-414) writes only what is in the list.
- Fix: keep the missing ones in the list (greyed), or have `saveShortcuts` add back the stored lines whose folder is missing.

### project-17 [MEDIUM] [CONFIRMED] MediaBrowser.h:587 - the browser reads the disk and analyses sound on the window's thread
- Steps: (a) Locations > a drive, type in the search box; (b) step with the arrow keys through loops up to 45 s not heard before.
- Why: (a) `refresh()` walks up to 40 000 files after each pause in typing; (b) `select()` runs tempo / key analysis, a peak read and a loudness measurement of the whole file (1104-1115) before the preview starts. The time was not measured; perf.log would show it.
- Fix: do both on a background thread and drop the result when a newer search or selection has started.

### project-18 [MEDIUM] [SUSPECT] bridge/BridgeMain.cpp:333 - an Intel instrument with more than 16 outputs is given a buffer with too few channels
- Steps: load an Intel AU / VST3 sampler with more than 8 stereo outputs.
- Why: all buses are switched on (489), the channel counts are cut to 16 (496-497) and the buffer has only that many, but JUCE's hosts ask for a pointer to every channel of every bus (juce_AudioUnitPluginFormatImpl.h `processAudio`; juce_VST3Common.h:1059): it reads past the channel list. The helper may crash (bypassed). Would settle it: loading such an instrument and reading bridge.log.
- Fix: size `buffer` by the plug-in's real channel counts and copy only the first 16.

## LOW

### project-19 [LOW] [CONFIRMED] Project.h:712 - after a failed save, a successful Save As still counts as failed
- Steps: a save fails (drive gone) > Save As elsewhere works > quit > next start says "closed unexpectedly".
- Why: `saveAs` never clears `lastSaveFailed`, so the destructor (82) keeps the lock and the old recovery copy.
- Fix: `lastSaveFailed = false;` after a successful `saveAs`.

### project-20 [LOW] [CONFIRMED] Project.h:614 - a project saved soon after opening gets the previous project's picture on its Startup card
- Steps: work in A > open B > Cmd+S.
- Why: `lastPicture` is not cleared in `setEdit`, and `save()` uses it whenever it is valid.
- Fix: `lastPicture = {};` in `setEdit`.

### project-21 [LOW] [CONFIRMED] StartupWindow.h:318 - "Show all" shows cards below the window's edge that cannot be reached
- Steps: more than 9 recent projects or backups > Show all.
- Why: `layoutCards` places every card, but there is no scrolling and the window has a fixed size: row 4 is cut by the footer, later rows are outside (the Backups tab lists up to 40).
- Fix: a mouse-wheel offset as in NewFromTemplate.h:87.

### project-22 [LOW] [CONFIRMED] MediaBrowser.h:388 - the browser's "This project" place and the search index do not follow the open project
- Steps: start with an empty project, open a song, look for "This project".
- Why: `buildPlaces()` runs only in the constructor and after a change of the shortcuts; the browser lives as long as the main window.
- Fix: call it when the project's file changes.

### project-23 [LOW] [CONFIRMED] bridge/BridgeMain.cpp:311 - pausing the helper's audio thread has a gap: a plug-in can be asked for its state while it processes
- Steps: a save during playback, at the exact moment a block starts.
- Why: the audio thread reads `paused` and only then sets `inProcess`; `pauseAudio` (398-402) can run between the two and see both as free.
- Fix: set `inProcess = true` first, then test `paused` (and clear it again if paused).

### project-24 [LOW] [CONFIRMED] bridge/BridgeMain.cpp:659 - a knob move in an Intel plug-in's window makes no undo step: Cmd+Z undoes the edit before it
- Steps: move a clip, turn a knob in an Intel plug-in, Cmd+Z: the clip moves back.
- Why: `PluginParamUndo` works from gesture begin / end; the helper's `parameterGestureChanged` is empty and `fromBridge` sends none.
- Fix: carry begin / end over the ring as two special items.

### project-25 [LOW] [CONFIRMED] Project.h:735 - Save New Version of a project whose name is only digits: "808" becomes "808-v809"
- Steps: a project named 808 > Save New Version.
- Why: `fromLastOccurrenceOf` returns the whole text when "-v" is not in it, so the name itself is taken as the version number.
- Fix: test `name.contains ("-v")` first.
