# Fixed: code-main.md (fixer "main", branch fix-main, 2026-12-26)

Method: read and changed in the code, checked by the syntax check (syn_wt.sh, Main.cpp) only. Nothing was run, built or heard.
number | state | what was changed | by hand

- main-1 | fixed | RebuildSong.h: the new track by its id and the project's serial over the thread, not Track::Ptr | Rebuild with "Drum Kit - my library", open another project while it listens: no crash
- main-2 | fixed | Bounce in Place takes only the chosen clips (into the file, and to mute / delete) | 3 clips, choose 1 and 3, bounce with "mute": 2 stays on and is not in the file
- main-3 | fixed, another way | a track muted for a preview is marked (maxPreviewMute); any copy written meanwhile opens with it on (Project::dropLeftovers; also Safe Mode and Import from Project). The live mute is not touched by a save, so the preview goes on | Match > With the song, Cmd+S, quit without saving, open: the vocal is on
- main-4 | fixed | Max AI's mute / solo (Rebuild Song uses them too) go through the undo manager | "mute the drums", Undo all: the drums are on
- main-5 | fixed | the matched take: 32-bit float for a float recording, else 24 or more | Match on a 32-bit float take: Get Info says 32 bit
- main-6 | fixed | an Auto FX preset keeps the song's key | key set, load a preset: harmonies in the key
- main-7 | fixed | a stem with any clip not converted keeps its original; the status line says so | a stem in 3 clips, one of them noise, "Delete": the stem stays
- main-8 | fixed (the rest of midi-12) | controllers were in already. Tempo ramps as steps every quarter beat; written to a temporary file first; "could not be written" is its own message. Left out: sysex (belongs to one device, not to the music) | export over an existing file into a locked folder: the old file stays, the message names it
- main-9 | fixed | a list of muted tracks: the vocal and its AUTO FX; the clip's present start | Match > With the song on a vocal with AUTO FX: only the matched voice
- main-10 | fixed | "Undo all" looks for the last change's own step (undoTitle), in all three brains | a change, then a question, then Undo all: undone
- main-11 | fixed | one brain for a whole request; a switch counts from the next one | switch while it works: it ends as it began
- main-12 | fixed | Clear the Conversation is refused while it works | -
- main-13 | fixed | later tempo changes stay on their bars and the song's own tempo goes on after the recording; those that fall inside the new grid (or all, when a short first bar is made) go, and the note says how many | tempo change at bar 40, Grid to Audio on a clip in bars 1-8: bar 40 still changes
- main-14 | fixed | stems are read reversed and with the clip gain when the clip is | -
- main-15 | fixed | one helper (TrackHelpers::heardNotes) for notes, checkPart and the song structure: every pass of a loop | loop a MIDI clip 4 times, ask Max AI for its notes: 4 passes
- main-16 | left to the code fixer | code-22, done in fix-code | -
- main-17 | fixed | the Editors button: piano roll or audio editor, as the menu's tick | open the audio editor: lit; the Step Rack alone: not
- main-18 | fixed | the "Learn" track is marked (maxTemporary); a copy with it opens without it | save while it learns, quit, open: no such track
- main-19 | fixed | the audio commands of the Item menu (one place: forSelectedAudio) and Quantize ask frozenClips() | freeze, Normalize: "unfreeze it to edit"
- main-20 | fixed | controllers and sysex slip with the notes (one that would go before the clip's beat 0 stops there) | slip a clip with pedal
- main-21 | fixed | Cut Section, Insert Silence, Paste Time, Duplicate Time: "Stop the recording first" | -
- main-22 | fixed | compare: a render that cannot start ends the step, and the tracks go back to muted | -
- main-23 | left to the code fixer | code-18, done in fix-code | -
- main-24 | fixed | "no presets" is kept for a minute, too | -
- main-25 | fixed | F7 closes the audio editor first | audio editor open, no MIDI: F7 shows the piano roll alone
- main-26 | fixed | Auto FX files: 32-bit float | -
- main-27 | fixed | looked for in the background, in the window and in the clip's menu; "no other FX fits there" in both | right-click an FX > Another FX here: the window stays free
- main-28 | fixed | the song stopped: the preview ends with its turn when Loop is off | -
- main-29 | fixed | quarters added up signature by signature | 4/4 then 6/8, preview a loop in the 6/8: on the beat
- main-30 | left to the code fixer | code-19, done in fix-code | -
- main-31 | fixed | "could not be written to ..." | export to a locked folder
- main-32 | fixed | View > More options > Channel EQ | -
- main-33 | fixed | an older reading stops at the next file, also when the window closes | -
- main-34 | fixed | the peak labels come from the snapshot | Spectrum > Freeze: labels stand still
- main-35 | fixed | a silent connection waits beside the door (3 s, then dropped); a write has a limit of 1.5 s without progress, 3 s in all | two phones: the page opens at once. Needs real phones
- main-36 | fixed | the reference by its id | -
- main-37 | fixed | the 4th-order low-pass of readStereo before 22.05 kHz. Audio to MIDI can find slightly other notes than before; not measured | Audio to MIDI on a bright vocal
- main-38 | fixed | Peaks, similar.cache, perf.log, startup.log, Models: Application Support / Max Studio; the old ones are moved once, nothing is deleted. Left on purpose: the custom track icons (TrackIcons.h) - see below | without the T9: "Show in Finder" shows perf.log
- main-39 | fixed | one question when a background job is older than 3 s ("Keep Working" / "Quit") | start a stem split, Cmd+Q

Beside the numbers: bridge/BridgeMain.cpp sends no cut sysex any more (it is dropped, as on the way in). Its bypass flag is never set by the host: not a fault.

Left: the custom icons folder stays in ~/Library/Max Studio/Icons : a track stores the picture's full path (Arrange.h, "custom:" + path), so moving them would take the icons away from his projects.
