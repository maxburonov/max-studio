# done-c10 - the findings of code10-10.md (26 December 2026)

Checked: clang syntax check of Main.cpp with all headers on Linux (only SYN_END). c10-3 with the real functions and the real AutoFx engine in a small program: 4 locked FX, 4 found again after closing and opening (one of them moved by 40 ms), 4 kept after a change. c10-4 with the tester's program and the new rule: the start of a 7.9 s and a 7.8 s file is heard once per 8 s turn. Nothing was run in the app; MacKeys.mm (c10-19) can only be compiled on the Mac.

number | state | what was changed | test by hand
---|---|---|---
1 | done in main | - | -
2 | fixed | autoFxListen: a Cycle that does not hold the place is switched off for the preview and on again after it (stop, project change). A copy saved meanwhile opens with Cycle on (Project::dropLeftovers). A Cycle around the place stays on, as before | Cycle over other bars, Auto FX, Listen
3 | fixed | the locked FX and the removed places are kept in the AUTO FX folder and read back (by phrase and place, then name, then the nearest). Folders made before this fix do not hold them: there the locks stay lost | lock two FX, remove one, Create, open again, turn Density
4 | fixed | a loop goes round over its whole beats, silence after a file that is a little shorter | a 7.9 s loop at 120 BPM with In song
5 | fixed | a legal file name; stream, write and flush are checked; on failure no file, nothing muted, a status line | merge "Vox L/R" with another mono clip
6 | fixed | Tools::fileRate for reading, analysis and picture; new Tools::stopFollowing (ClipRate.h): speed, place, offset and loop stay as heard. The same fault also fixed in Max AI's clip "stretch" (Main.cpp) and in Max Guide's reading of clips. With a tempo change inside the clip the tempo at its start counts | a 100 BPM loop with Follow Tempo in a 120 BPM song, Grid to Audio
7 | fixed | the version before each repair is kept (sound, check, repair list, timbre); when the check finds as many or more false notes + crackles, it comes back, for the preview and the take. The feed says so. No take of the user is touched | Match on a difficult vocal, read the feed
8 | fixed | the saved Library page opens again; a folder opened in any way is remembered as a folder | choose Loops, restart
9 | fixed | markers, and "With the song", from where the clip is now, trimmed too | move the clip while Match is open, Open in Melodyne
10 | fixed | isVisible() in both places | close the panel while it thinks
11 | fixed | an error in a later round shows Undo all; a new request clears the row of the last one | -
12 | fixed | Stop marks the steps not begun "not run" | Stop in the middle of a long plan
13 | fixed | refreshKeeping() | Find similar on a big library, choose a row
14 | fixed | the row is chosen when the folder search is ready | search in a folder with One-shots
15 | fixed | the clicked place holds for the start, also when the sound is made anew for a new tempo | song plays, click in the middle of the preview's wave
16 | fixed | cleared in fxChanged() | open Auto FX again, Remove an FX
17 | fixed | turn, turnKey, turnAt removed | -
18 | fixed | during a render the release of touch, Rewind and Forward passes; a held Rewind / Forward does not move the playhead then | hold the fader, start a render, let go
19 | fixed | the picture is released; the fallback takes the rectangle only. Also released: the blur views of the glass windows (the same leak) | plug-in pictures and glass windows look as before
20 | fixed | MaxSamp::rootInName (-1 when there is none) | -
21 | fixed | balance and Max AI's "measure" use fileRate; a muted clip only when the track has no other (AI::mainClipOf, so also for naming tracks); the old Neural Engine error is cleared once the model is loaded | -

c5-4, c5-5, c4-13: other testers', not touched.
