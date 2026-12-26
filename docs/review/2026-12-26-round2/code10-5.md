# code10-5 - projects, clipboard, import, render, settings, startup, stream, peaks, dialogs (snapshot 0.1.178)
0 HIGH, 11 MEDIUM (5 CONFIRMED, 6 PLAUSIBLE), 5 LOW. No way was found by which a save, a backup, Save As or a restore overwrites or deletes a good project file.
Proof program: /tmp/c5/t.cpp, linked with the engine's own objects of the 0.1.178 build (Linux). It calls the engine; lines of the app were copied into it where said. The app itself was not run.
CONFIRMED = the fault was seen in that program. PLAUSIBLE = proved from the lines only, not reproduced.

## Findings
### c5-1 [MEDIUM] [CONFIRMED] tracktion_TemporaryFileManager.cpp:184 / :291 - a take of an unsaved song on a track named "temp" or "preview" (or "temp_...", small letters) is deleted at the next quit
- Steps: new song not saved yet, a track named "temp" (small letters), record. The file is <Temporary>/temp_Take_1.wav (the project has no name for the engine, so "%edit%_" falls away). The app crashes, or the song is saved with "Collect audio" off; the next normal quit of any song deletes the take.
- Why: an untitled song's recordings lie in the engine's Temporary folder itself. ~Engine calls cleanUp(): "temp_*" is always deleted, "preview_*" when no such project item exists; "comp_*", "clip_*", "proxy_*", "freeze_*", "render_*" after 60 days, or after 1 day when the folder is over 750 MB / 1000 files.
- Seen: Vox_ / Temp_ / comp_Take_1.wav stayed; temp_Take_1.wav and preview_Take_1.wav were deleted by cleanUp().
- Not with "Collect audio" on (default) once the song is saved: the take is copied first.
- Fix: in cleanUp(), before deleteEditPreviewsNotInUse: `tempFiles.removeIf ([this] (const juce::File& f) { return f.getParentDirectory() == tempDir && f.getFileName().contains ("_Take_"); });` Better also: record untitled songs into a folder of their own (Music / Max Studio / Unsaved Recordings), which nothing cleans.

### c5-2 [MEDIUM] [CONFIRMED] RenderDialog.h:1349 + tracktion_Edit.cpp:804 - two fixes against each other: with Low Latency on, "Master effects" off still renders the slow master plug-ins
- Steps: Low Latency on (it takes the master limiter out), Render > Master mix, "Master effects" off. The limiter is in the file.
- Why: masterOff switches off only plug-ins that are enabled; those that Low Latency took out are not, so they are not in its list. Then ScopedRenderStatus (sound-9) switches every "maxLLBypassed" plug-in ON for the render.
- Seen: inside ScopedRenderStatus the marked master plug-in is enabled=1, the other one 0 (the masterOff loop copied).
- Fix: in masterOff also take the mark away: for each master plug-in that is not VolumeAndPan and has maxLLBypassed: remember its state, `removeProperty ("maxLLBypassed", nullptr)`; `~Off` sets the mark again (it runs after the render's scope). Bounce in Place without the track's effects uses the same pattern (Main.cpp:6504): the same change there.

### c5-3 [MEDIUM] [CONFIRMED] MissingAudio.h:32, Project.h:575, :606 - a Step Rack sound that was collected or found again is still said to be missing
- Steps: Step Rack channel with a sample from another drive, save (collected into Audio/), open the project without that drive: "1 audio file this project uses was not found ... silent", but it plays. Find Missing Audio lists it too.
- Why: the track keeps a second copy of the path (IDs::sample, "maxSample"). collectMedia and relinkSamplerMedia go through eachSamplerFile, which changes only the sampler's SOUND; MissingAudio::collect looks at both. done-code.md asked for this check; it was not done.
- Seen: SOUND at an existing file, maxSample at a gone one: collect (its lines copied) reports the gone one.
- Fix: in eachSamplerFile's SamplerPlugin callback, for index 0: `if (auto* t = sp->getOwnerTrack(); t != nullptr && t->state.hasProperty (IDs::sample)) t->state.setProperty (IDs::sample, to.getFullPathName(), nullptr);`. For projects saved already: MissingAudio::collect skips IDs::sample when the track has a sampler with a SOUND.

### c5-4 [MEDIUM] [CONFIRMED] ChainClipboard.h:20 - "which project is this copy from" is told by the Edit's address, and the next project can get the same address
- Steps: Copy routing (or plug-ins with a side-chain) in song A, open song B, Paste routing. B is taken for A: sends keep A's bus numbers, the output and the keys go to whatever track has that number in B.
- Why: projectToken = session + address of the Edit. openProject frees A (leaveHeavyProject) before B is made. Project.h:1382 says it itself: "a new Edit can be made at the old one's address". MaxClipboard already uses file path / editSerial.
- Seen: A, then an empty edit, then B: the same address 3 times of 3 (Linux; the Mac's allocator was not tried).
- Fix: a serial instead of the address: `static inline uint64 serial` in LiveEdit, raised where Project does ++editSerial; projectToken returns session + ":" + serial.

### c5-5 [MEDIUM] [CONFIRMED] Dialogs.h:289 - "Open in external editor" on a full drive points the clip to a cut-off copy
- Steps: little room on the project's drive, open a long clip in RX. The copy ends in the middle, the clip plays it, silent from there on; nothing is said. (The original file is untouched, Undo brings it back.)
- Why: the result of wr->writeFromAudioReader (...) is not looked at. The same function returns without a word when the source cannot be read or the copy cannot be made.
- Seen (file size limit instead of a full drive): 480000 samples asked, the writer returned false, 245760 were readable.
- Fix: `const bool ok = wr->writeFromAudioReader (*reader, s0, n); wr.reset(); if (! ok) { copy.deleteFile(); <message "no room for the copy">; return; }` before the clip is touched; a message at the other returns too.

### c5-6 [MEDIUM] [PLAUSIBLE] Main.cpp:17682 + Project.h:770, :1451 - Cmd+S, then at once Quit / Open while the write is still going: a failed write is noticed too late, the work is gone
- Steps: a slow or full drive, Cmd+S, straight away Cmd+Q (or open another song). No "Save changes?" comes.
- Why: writeInBackground marks the song saved when its state is copied; hasChanged() is false until the write's callback says it failed. confirmDiscard does not wait. Quit: only the recovery copy is left (up to 2-5 minutes old, or none). Another song: setEdit clears lastSaveFailed, and the callback finds `target == file` false.
- Fix: in confirmDiscard before hasChanged(): `project.waitForWrites(); if (project.lastSaveFailed.load()) project.getEdit().markAsChanged();` (with a file only).

### c5-7 [MEDIUM] [PLAUSIBLE] Main.cpp:6347-6356 - after "Save" in "Save changes?" work done while the audio is still being copied can be thrown away
- Steps: quit or open another song > Save; many files are copied in the background (a panel in the corner, the window works). Meanwhile start a recording. When the copying ends the app quits / the other song opens with the recording running: the take is on the disk but in no project.
- Why: while recording (or rendering) n stays 0, so finishCollect (write = false) calls then() without saving, though changedMeanwhile is true. The same without a recording when no clip was re-pointed.
- Fix: `if (someoneWaits && e.getTransport().isRecording()) e.getTransport().stop (false, false);` before changedMeanwhile is read, and the write condition `(n > 0 && (someoneWaits || ! changedMeanwhile)) || (someoneWaits && changedMeanwhile)`.

### c5-8 [MEDIUM] [PLAUSIBLE] Main.cpp:6103 / 6137, UnusedAudio.h:69 - Clean Unused Audio does not know the Undo list, and does not look again before it moves the files
- Steps: delete a clip whose file is older than 24 h, Clean Unused Audio, Move to Trash, Undo: the clip is back, silent. The same when Undo is pressed while the search runs in the background.
- Why: only edit.state is read, once, before the search. The dialog says "used by no project file". (The files are in the Trash and can be put back.)
- Fix: before moveToTrash collect the state's strings again and drop the files named there; say in the dialog "Undo cannot bring back clips that use them", or clear the Undo list after the move.

### c5-9 [MEDIUM] [PLAUSIBLE] Project.h:1265, :1399 - a MIDI input switched off in Settings comes back on by itself
- Steps: Settings > MIDI > MIDI inputs, switch one off ("switch one off to ignore it"). Change the buffer, plug in an interface, or restart: it is on again.
- Why: enableAllMidiInputs() calls setEnabled (true) on every input, from the constructor and from every message of the audio device manager. (Not reproduced: the Linux build has no MIDI devices.)
- Fix: MidiInputsPanel keeps the names switched off in Settings ("midi.off", one per line); enableAllMidiInputs does `mi->setEnabled (! off.contains (mi->getName()))`.

### c5-10 [MEDIUM] [PLAUSIBLE] RenderQueue.h:207, Main.cpp:15943, 17280, 17281, RenderDialog.h:1163, :1505 - a save that failed is not noticed, the queue renders the old song
- Steps: the project's drive is full, change something, Render all (or Add to Queue). The old file is rendered and says "Done".
- Why: project.save() returns true as soon as the write is queued; `if (! ok)` can never be true for a failed write. waitForWrites() follows, but lastSaveFailed is not read.
- Fix: after waitForWrites(): `const bool ok = queued && ! project.lastSaveFailed.load();` (a small Project::saveAndWait() for all six places).

### c5-11 [MEDIUM] [PLAUSIBLE] RenderQueue.h:262 - an MP3 / M4A of the queue that could not be encoded says "Done"
- Why: renderPiece then returns the WAV it kept, with the reason in lastError. The Render window shows it ("Could not encode ..."); the queue looks only at out.existsAsFile() and drops err.
- Fix: `if (err.startsWith ("Could not encode")) status = "Failed: not encoded, kept as " + out.getFileName();` before the "Done" line.

### c5-12 [LOW] [PLAUSIBLE] Project.h:1033 - a template's card shows no picture, or old facts
- saveAsTemplate writes edit.state without putPreview: none for a song that was never reopened, else the facts of the file as it was when opened (tempo, key, tracks). Fix: `putPreview (tree, takePreview (true, true));` before createXml.

### c5-13 [LOW] [PLAUSIBLE] ImportProject.h:101 - a recent project that is not there (drive away) loads as an empty one: "0 BPM, 4/4, 0 tracks"
- te::loadEditFromFile gives a new empty state for a missing or 0-byte file. Fix: at the start of load(): `if (! f.existsAsFile() || f.getSize() == 0) { sourceState = {}; info = "This project is not there (is its drive plugged in?)"; rebuildShown(); repaint(); return; }`.

### c5-14 [LOW] [PLAUSIBLE] ImportProject.h:102 - after a project that could not be read, the old rows' "Add" button stays on
- The early return calls list.updateContent() but not updateAddButton(); a click imports nothing and closes the window. Fix: rebuildShown() there.

### c5-15 [LOW] [PLAUSIBLE] ImportProject.h:323 - importing from a project folder that was moved: its sampler sounds stay silent
- Opening such a project relinks samplers to its Audio folder (relinkSamplerMedia); the import only makes clip and take paths whole. Fix: in absolutise(), for SOUND sources and Max Sampler "file" properties that do not exist, take base's Audio/<name> when it is there.

### c5-16 [LOW] [PLAUSIBLE] Main.cpp:16450 - Save New Version that fails opens the Save As window without saying why
- Fix: when the project has a file, saySaveFailed() instead of saveAsDialog().

## Files read, every line, to the end
| file | lines | what it is for |
|---|---|---|
| Project.h | 2171 | engine and open song: open, save, backups, recovery, lock, solo sends, idle tracks |
| Clipboard.h | 536 | tracks and clips between projects |
| ChainClipboard.h | 216 | plug-in chain and routing of a track, copy / paste |
| ImportProject.h | 362 | tracks from another project |
| RenderDialog.h | 1826 | Render window, the render itself, MP3, finishing |
| RenderQueue.h | 314 | the queue |
| SettingsCore.h | 321 | settings store |
| SettingsCatalogue.h | 616 | list of settings |
| SettingsWindow.h | 955 | Settings window, palette, MIDI inputs, latency |
| AudioDevicePanel.h | 294 | audio device page |
| StartupWindow.h | 629 | Startup window |
| NewFromTemplate.h | 202 | template cards |
| Stream.h | 1079 | master to phones, Master meters window |
| MissingAudio.h | 226 | find missing audio |
| UnusedAudio.h | 125 | clean unused audio |
| PeakFiles.h | 296 | waveform peak files |
| PerfLog.h | 607 | performance log |
| JobProgress.h | 258 | progress panels |
| Dialogs.h | 798 | tool windows, clip properties, external editor, Tempo Match, controllers |
Seams read in part: Main.cpp (file actions, confirmDiscard, collect, clean / find audio, startup, crash, quit), Session.h (Low Latency, DirectOut, copyClipState), Resample.h, the engine's Edit load, temp files, recording names, SamplerPlugin.

## Compared with the older reports
Only searched by keyword (2026-12-24, 2026-12-26, round2), after my own reading: none of these is in them. c5-2 is new between the fixes of render-settings-11 and sound-9; c5-3 is the open point at the end of done-code.md; c5-4 is left from the 2026-12-24 token fix.
