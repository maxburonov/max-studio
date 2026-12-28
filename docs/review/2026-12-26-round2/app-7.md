# app-7 - long project life (0.1.183)
1 HIGH, 3 MEDIUM, 7 LOW. All CONFIRMED by running unless a line says otherwise. Linux, no audio device, no third-party plug-ins on this machine (those of old projects stay "not loaded"). Nothing ran on a Mac.
How: `/tmp/app7/a`, a program made of the real Main.cpp (compiled -O0) plus the build's own objects: the real window, commands, Project, import, collect. And the built app itself (`ms`, 1600 x 1000) by mouse and keys.
Scenarios are in `/tmp/app7/a.cpp` (`bash sc.sh <name>`), their output in `o_<name>.log`. Times from `a` are slower than the real build; those from the built app are marked so.

## Findings
### app7-1 [HIGH] Project.h:561 (leaveHeavyProject) - opening another project crashes the app when the open one has a third-party plug-in in it
- Steps (built app): open "Pourquoi tu mens" (his song, saved about 0.1.164; Pro-Q 4, Nexus ...), File > Open Recent > another project. The app is gone. The same with New from Template (Project.h:1193).
- Proof: built app 1 of 1 by mouse, `crash-1798291554.txt`: ~VolumeAndPanPlugin <- leaveHeavyProject <- openProject <- openOrSay. In `a`: 5 of 5 (4 x opening after that song, 1 more in a run of its own), New from Template 1 of 1. valgrind: 10397 errors, the first in ~VolumeAndPanPlugin called from leaveHeavyProject.
- Why: `for (auto* pl : te::getAllPlugins (*edit, true)) if (...) { newProject (false); return; }`. getAllPlugins gives an array that holds a reference to every plug-in, and the loop keeps it. newProject deletes the Edit; the plug-ins die after it, when the function returns, and use the deleted Edit.
  In the code since 0.1.165 (9eb7a22, 23 December). In valgrind it runs through, so it depends on what the freed memory holds: on a Mac it may not crash every time.
- What is lost: "Save changes?" was asked before, so saved work is safe. The new project does not open, and the next start says "did not close normally".
- Fix: decide first, let the array go, then close:
  `bool heavy = false; for (auto* pl : te::getAllPlugins (*edit, true)) heavy = heavy || dynamic_cast<te::ExternalPlugin*> (pl) != nullptr; if (heavy) newProject (false);`
  Tried from outside (the same loop, then newProject, then openProject): 4 of 4 without a crash.

### app7-2 [MEDIUM] Project.h:1224 (backupDirForProject) - the project's folder is renamed or moved while the song is open: the automatic backup makes the old folder again, and from then on Cmd+S saves into it and says "Saved"
- Steps: open Song/Song.maxs, rename the folder "Song" in the Finder, go on working.
- What happens: 1) Cmd+S: "Save failed" - right. 2) The next automatic backup (or Back Up Now) makes "Song/Backups". 3) Cmd+S: no box, status "Saved", not "edited" any more; the file is in the new, empty "Song", all 4 audio files missing. The renamed song does not have the change. If only a backup came before the first Cmd+S, there is no warning at all.
- Proof: o_moved.log (gain -5 dB: in the old place yes, in "Song renamed" no; the file in the old place opened: missing 4).
- Why: `d.createDirectory()` also makes the missing parent folders. previousOf and copyInto are safe (they need the file).
- Fix: `if (hasFile()) { const auto home = file.getParentDirectory(); if (home.isDirectory()) { ...as now... } } return Settings::unsavedBackupDir();`. Better still on a Mac: when the folder is gone, say "The project's folder was moved or renamed" and offer Save As / show where it is.
- A drive that is pulled out: the backup fails and says so (below). On a Mac /Volumes belongs to the system, so the folder cannot come back there; to be tried by hand.

### app7-3 [MEDIUM] MaxComp.h:255, MaxVerb.h:564, MaxGBus.h:49, ChannelEQ.h:925, MaxBreath.h:39, MaxRemix.h:293, MaxGlow.h:44, MaxAType.h:63, MaxSampler.h:361, MaxTape.h:43 - our plug-ins use freed memory every time they are destroyed
- Steps: close a project (or lose a removed plug-in from the Undo list) with our plug-ins in it.
- Proof: valgrind, one track with our 14 plug-ins, New Project: 210 invalid reads (3 places, all in ValueTree::removeListener from ~AutomatableParameter). With the parameters let go before the plug-in is destroyed: 0. A project with 3 Max Compressors: 27. No crash was seen from it in 60 Save As / open rounds; it is a possible cause of a rare one, not a proved one.
- Why: `notifyListenersOfDeletion(); for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();` - the first line already empties the parameter list (Plugin::selectableAboutToBeDeleted -> deleteAutomatableParameters), so the loop does nothing. The CachedValues go first, then the parameters take their listener off them.
- Fix: the two lines the other way round, in all ten files. Not built: the order was tried from outside. Which of the ten make the 210 was not separated (Max Compressor is proved alone); in ChannelEQ and MaxVerb the order of the members may already save it. TransientPlugin is right (it uses its own pointers).

### app7-4 [MEDIUM] Project.h:1532, 1533, 163-188; Main.cpp:18690 - a second Max Studio beside a running one says "did not close normally", and when it quits it deletes the crash protection of the first
- Steps: the app runs with a song; start another copy (an older / newer build beside it).
- What happens: "Recover session?" (s5.png), though nothing crashed; Restore would open the first one's recovery copy. Start fresh, Quit: session.lock and recovery.maxs are gone while the first one still runs. If the first one crashes now, nothing is offered until it writes its next copy, and without the lock not even then.
- Proof: built app twice, by mouse: `lock and recovery copy gone, the first one still runs`.
- Why: both use one session.lock, which is empty; moreThanOneInstanceAllowed is true (needed by the scanner). The Mac stops a second start of the same app by itself, not of another copy of it.
- Fix: write the process number into session.lock. At the start: number alive and not ours = another one is running, no crash question, and this run neither writes nor deletes recovery.maxs / session.lock (or uses names with its own number).

### app7-5 [LOW] Project.h:481 (baseOfCopy) - backups of a song that was renamed in the Finder open without their audio
- Steps: folder "Song" copied or moved elsewhere, then folder and file renamed ("Hit/Hit.maxs"); open Hit/Backups/Song_....maxs; the first folder is not there any more.
- What happens: audio missing (o_backups.log, FAIL line). Hit.maxs itself is whole. Not renamed, only moved: works.
- Fix: in baseOfCopy, for a copy in "Backups" whose named project is not beside it: when base's own folder is not there, return `copy.getParentDirectory().getSiblingFile (base.getFileName())` - only its folder counts for the audio. Then Cmd+S must not write that name without asking: open it untitled.

### app7-6 [LOW] Project.h:1164 (saveAsTemplate) - a template plays the audio of the song it was made from
- Steps: Save as Template, then move or delete the song's folder, New from Template.
- What happens: 4 of 4 files missing (3 clips and the kick of the Step Rack; o_templ.log). While the song is there all is well, and saving the new song copies the audio.
- Fix: copy the sampler sounds and clips into "Templates/<name> Audio" when the template is saved, or say in the dialog: "It uses 4 audio files of this song".

### app7-7 [LOW] Project.h:2049 (markSaved) - in a big project every Cmd+S stops the screen for about 0.28 s, and the log says 8 - 11 ms
- Proof, built app, 101 tracks, 1880 clips: "SAVE save: the screen held 8 / 8 / 11 ms", and right after each "SCREEN stopped 287 / 282 / 265 ms". In `a`: tidyPeaks 5, write 12 - 17, the messages after it 375 - 513 ms; sendChangeMessage alone 381 - 416 ms.
- Why: markSaved sends the change message that makes every view build itself again; only the "edited" mark has changed.
- Fix: a message of its own for "saved / not saved" (window title, status), not sendChangeMessage. The sound is not stopped by it as far as the code shows; not heard here.

### app7-8 [LOW] Project.h:502 (loadLive) - an XML file that is no project opens as an empty song
- Steps: a file `<NOTES a="1"/>` named .maxs, File > Open. The open song is closed, an empty one with that file's name is there, no word; Cmd+S would write over it. Half a file, text, 0 bytes, binary: said, and the open song stays - right (o_broken.log).
- Fix: in loadLive (and restoreBackup, openProjectSafe, openRecovery): `if (! state.hasType (te::IDs::EDIT)) return false`.

### app7-9 [LOW] MissingAudio.h:56 - an audio file of 0 bytes is not "missing"
- Steps: a clip's file is 0 bytes (a broken copy). The song opens without a word, Find Missing Audio says every file is there (o_broken.log: missing 0).
- Fix: `existsAsFile() && getSize() > 0` there and at :127.

### app7-10 [LOW] Main.cpp:15750 (doSave) - "Saved" stands in the status line while the save has failed
- Proof: without the folder, and on a full drive: box "Save failed", status "Saved" (o_moved.log, o_full.log). The box is right and the song stays "edited".
- Fix: set the status in the end of the write (project.save's callback, ok), not when it is queued.

### app7-11 [LOW] Project.h:1559 (guardHolders) - the guard against a held track does not cover its plug-ins
- When something still holds a track after its project went, the track is kept alive on purpose. A Max Verb on it still has its timer (MaxVerb.h:783), which reads the deleted Edit: crash. Found because my own program held a track; no part of the app was found holding one (14 plug-ins, 0 / 4 / 8 / 14 on a track, windows open: none held).
- Fix: in the guard, for every held track, also stop such timers, or in MaxVerb's timerCallback return when the plug-in's track is not in a living Edit (LiveEdit::current).

## Measured
- 101 tracks (60 audio, 20 MIDI, 10 buses, 10 folders, master), 120 of our plug-ins, 60 sends, 1800 clips, 6000 notes. Built app: opened in 385 ms, 184 MB; after saves and duplicates 204 MB.
- About 10,700 edits by script (select, split, undo, redo, gain, mute, fader, duplicate, delete, save, backup; 36 rounds, 1800 -> 3240 clips), in minutes, not two hours: memory 258 -> 263 MB (own memory), file 1396 -> 2270 KB. No command became slower with the size, mean ms first / last round: split 42 / 10, undo 33 / 9, gain 21 / 4, duplicate 33 / 9, delete 49 / 25, fader 5 / 2 (the first round ran beside other testers' compiles).
  Saved, opened: the same project, nothing missing.
- Opened 8 times in a row: 310 MB each time, nothing held. 60 x Save As between two folders + open: 27 MB own memory each time, temporary files 441 all along, audio not copied twice (4 files).
- Undo reaches 100 steps back; "all clips louder" 40 times left 24 steps, 3.3 million units; why not 40 was not looked for.
- Monkey, built app, seeds 71 and 72, 2500 steps each: 0 failed. FILETEST: 9 of 9.

## What was tried
| Element | Result |
|---|---|
| Save, Save As, reopen, 100 tracks | ok; app7-7 |
| 12 x Save New Version; names -v9, -v099, -v2-v, Cyrillic, quotes and & | ok (v099 -> v100, all open whole; the first opening adds empty MODIFIERASSIGNMENTS nodes to the plug-ins, nothing else) |
| Save As to another folder, then the first folder gone | ok, stands alone; Undo after it keeps the audio |
| Back Up Now, twice in a second, opened from Backups, whole folder copied elsewhere | ok; app7-5 |
| Backups thinned out: 400 half-hourly ones | 58 kept, as written in the code |
| Backup folder / project folder renamed while open | app7-2 |
| Drive gone while playing: play, stop, save, backup, close | said each time, the song stays open and "edited", the recovery copy has the change |
| Another empty drive under the old name | Cmd+S writes the song there, the audio is not there (not said) |
| Full drive: save, backup, Save As, New Version, then room again | ok: old file untouched, "previous" copy whole, no half files, saved when there is room. Status text: app7-10 |
| kill -9 with a newer recovery copy and a take not in the song | ok: recovered against its own song, the take offered back on a new track, Cmd+S goes to the song |
| Template: save, new, save the new song (its own audio, its own ID) | ok; app7-6, app7-1 |
| Import from Project: whole song with sends, twice, from a backup in a moved folder, from a moved song, from the open song itself | ok: one Undo, Redo the same, buses renumbered, nothing missing after the source went |
| Broken files: half, cut end, text, 0 bytes, binary | said; app7-8, app7-9 |
| Old files: "Pourquoi tu mens" (834 clips, 23 December) and 4 recovery copies of 23, 24 and 26 December | what was loaded is what the file holds (added: the new tempo-offset mark, once a volume that stood at its default); opened - saved - opened the same but for the ID, the view and the paths. Two copies of 25 December: one only opened, one not reached (app7-1 came first) |
| Projects opened over one another at random moments (3 x 60) | no crash (no third-party plug-ins there) |

## Not reached
- Files made by 0.1.169 itself, or older ones than 23 December: none on this machine but the above; what tester 6 did with single plug-in states was not repeated. How old projects sound was not measured here.
- With third-party plug-ins really loaded: opening time, memory, Safe mode, "Restore plug-ins". A read-only file (this machine writes everything as root). Clean Unused Audio (it keeps everything younger than a day). A real two-hour session, recording while the drive goes.

## By hand on the Mac
1. app7-1: open a song with a third-party plug-in, then another one from Open Recent; five times. Then New from Template.
2. app7-2: open a song from T9, rename its folder in the Finder, File > Back Up Now, Cmd+S: where did it go?
3. T9 pulled out while a song plays, Cmd+S, plugged in again, Cmd+S: saved, the audio plays.
4. Two builds of the app side by side: does the second one ask about a crash?
