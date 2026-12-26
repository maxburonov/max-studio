# done-last - the last leftovers of the big test (branch fix-last, from 0.1.184)
Causes were read in the code first, then fixed. How it was checked: T = thread sanitizer program (/tmp/fl/t1.cpp: real Project and engine, hosted device, original against fixed engine), A = the real Main.cpp compiled -O0 with a test in it
(/tmp/fl/m.cpp, test.h; Xvfb, no sound device), C = read and compiled only. Nothing ran on a Mac.

| Number | State | What changed | By hand |
|---|---|---|---|
| app9-3 | fixed (T) | tracktion_AutomatableParameter: `readySourceList` (atomic), set when the list is complete. The audio thread only reads that one, only the message thread builds the list | play, draw the first volume point |
| app9-4 | fixed (T) | tracktion_VolumeAndPan: the parent folders are collected on the message thread with the VCA track, the audio thread walks that array | play, drag a track into and out of a folder: level as before |
| app9-5 | fixed (T) | tracktion_WaveInputDevice: the map's key is the Edit's address, not its two strings; the one read without the lock has it now | Save As with an input on |
| app9-6 | fixed (T) | tracktion_RenderManager: a finished job is let go only when the pool does not hold it any more | reverse a clip |
| app9-7 | fixed (C) | the hashes count in uint64 (treeHash, MaxLook, MaxSampler, and the same in ChannelEQ, MaxComp, MaxBreath, MaxModule, MaxRack, MaxVoice, TopBar, AudioEditor, Everyday, Main); same results | - |
| app7-5 | fixed (A) | Project::baseOfCopy: the song was renamed: the one file in the folder above with the ID of the backup's song. Two such files: not guessed, as before | copy a song's folder elsewhere, rename folder and file, remove the first, open a backup |
| app7-6 | fixed as a warning (A: the count; the box was not looked at) | Save as Template says "It uses N audio files of this song from where they are now". The audio is not copied | File > Save as Template |
| app7-7 | fixed (A) | Project::markSaved sends no change message; UiPulse is poked, the title reads the mark on its clock | big song, Cmd+S |
| app-8-8 | fixed (A) | Step Rack without a pattern: one line, and Clone / Send to Arrange / steps / Swing off | delete the only pattern, Undo |
| app-8-9 | fixed (A; Paste C) | a line for: stretch marker, External Editor 2, Add Clip FX, Learn My Sounds: Stop, an empty Quick Action, a wrong tempo ("93,5" = 93.5), Paste Plug-ins with nothing copied. Split said it already with a track selected. Cmd-drag on an audio lane: not a fault, it is the rubber band that adds to the selection (arrange-17) | type "abc" as tempo |
| app-8-10 | fixed (A) | ">>" at the end of the toolbar, the rest as a menu with keys and ticks; no button is squeezed | window at 1280 px |
| app-8-11 | fixed (A; Mouse Actions C) | Routing: two lines. Piano Roll: the title gives way. Mouse Actions: column 20 px wider, "Nothing Special" / "Standard: nothing special" | Routing window; F7 at 1280 px |
| app-8-12 | fixed (C) | the menu opens under the signature | click 4/4 |
| app-8-13 | fixed (A) | an editor open and less than 60 px left: the global lanes fold until it closes; said when they are switched on meanwhile | 1280 x 760, F7 |
| app-8-14 | fixed (A) | Project::dropGoneClips after Undo / Redo, in Undo History too | Cmd-drag a region, Cmd+Z |
| app-8-15 | fixed (C) | Quick FX is not always on top while a tool window or dialog of ours is active | Ctrl+F, then Rebuild Song |
| app-8-16 | fixed (A; menus C) | the one sign, capitals, "notes copied", no bare headings for a bus folder, tooltips ask the key map (UI::withKey). The actions keep their numbers, old macro steps still find them | give the Mixer another key, look at its tooltip |
| ideas-B: trim to 0.0 s | fixed (A) | held edge: at least one grid step with Snap, else 0.05 s; a clip shorter than that is not made longer. A clip under 24 px wide: a drag from its end is a time range, its middle moves it | whole song in view, drag from a clip's edge |
| ideas-B: Loop + edge on two clips | fixed (A) | a looping clip stops where the next selected clip of its track begins; the last one goes on | two loops in a row, pull the end |
| ideas-B: two questions | fixed (A: one after the other; the menu's two entries were not clicked) | the audio's question comes when the MIDI's is answered or closed | drop 2 WAV + a MIDI file with parts |
| ideas-B: other tempo | fixed (A) | status line once per drop: "The audio sounds like 127 BPM, the song is at 140: left as it is". From the name, or heard plainly (several files: two must agree); half / double count as the same; voices by their name not. Nothing is changed | drop a 127 loop with "follow" off, or long stems |
| ideas-A 4: Match, several clips | fixed as a warning (A) | status line "Only 1 of 7 selected clips is tuned - for all: Glue Clips first", and in the window under the name "Only this one of 7 clips is tuned" | select 3 pieces, Match to Reference |

## Measured
| What | Before | After |
|---|---|---|
| T, first automation points, 60 s, 57 rounds: reports about the source list | 27 | 0 |
| T, tracks in and out of a folder, 60 s, about 600 rounds: reports about the parent | 7 | 0 |
| T, Save As, 60 s, about 890 times, inputs on: reports about the project reference | 4 | 0 |
| T, reversed clips, 40 s, 48 / 53 rounds: reports in the job's handleMessage | 2 | 0 |
| T, levels: no folder, folder -6, inside one at -4, inner at -10, out, out, Undo | -12.04 -18.04 -23.65 -29.14 -22.04 -12.04 -22.04 dB | the same |
| A, 100 tracks, 1800 clips: longest single stop after a save (4 saves each; "before" = the old message sent by hand in the same program, -O0) | 187 - 348 ms | 2.8 - 5.9 ms |
| A, toolbar buttons behind ">>" at 1280 / 1600 / 2400 px | (lost without a sign) | 10 / 7 / 0 |
| A, 1280 x 760, piano roll open: room for tracks (toolbar shown) | 0 (app-8-13, not measured again) | 133 px |
| A, piano roll at 1280: button Notes | 10 px (app-8-11) | 70 px |
| A, a 2 - 6 s clip trimmed onto its start (Snap 1/4 at 120) / Snap off | 0.01 s by the code | 0.5 s / 0.05 s |
| A, tempo heard on made-up drums of 90, 123, 126.5, 127, 128, 140 BPM | - | the same numbers; a made-up pad, noise and phrases: nothing said |
| A, Action List numbers of the old table | - | 121 kept, 0 moved (Auto FX is a command now) |
In the reversed-clip run 12 files were not valid when they were looked at, in both programs (the test's own look, not followed up). Reports of other kinds that stay with the fixes: 1 (automation), 3 (folder), 0 (Save As), 2 (reversed clips); only the first was opened (AudioFileCache, the file mapper: known noise, app-9.md).

## Seen on the way, NOT changed
- A backup opened from File > Open (and by the code a recovery copy too) is marked "edited" at first and loses the mark within 0.4 s: `edit->markAsChanged()` is taken back by the engine's own timer after loading (tracktion_Edit.cpp, changeResetterTimer).
  Closing it then does not ask. Seen for a backup of a song that was not renamed too, so not from these changes. Proposal: `changed.sinceSave = true` in restoreBackup, openProject, openRecovery and openProjectSafe.
- Clips under 12 px wide are still only moved, never ranged: else small hits could not be moved at all.

## To read before the merge
- Project.h markSaved: a view that was only right because every save built it again would now show it. None was found (listeners: arrange, mixer, main window, UiPulse).
- tracktion_VolumeAndPan.cpp: the plug-in holds references to its folders until the graph goes, as it already does to its track.
- Arrange.h: zoneAt (narrow clips), leastLength, loopRoom, dropFiles / dropAudio. Warp.h tempoStrength: tested on made-up sounds only, not on his stems; files over 45 s are now listened to in the background (first 90 s).
