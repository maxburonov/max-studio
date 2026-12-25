# tools - what was done (branch fix-tools)

Checked: clang syntax check of the whole app (clean), maxdsp tests (134 cases, all pass; one added for the drums in several stems). The app itself was not built or run: everything below still has to be seen and heard on the Mac.

number | state | what was changed | by hand
---|---|---|---
render-settings-4 | fixed | Stem Splitter: a clip that is stretched, transposed, looped, reversed, warped, has gain, pan or clip effects is rendered as it sounds first (Glue's render); a plain clip is read from its file | stretch a loop, split it: the stems fit the original
1 | fixed | plug-in values are compared as numbers with their sign; kHz / Hz, s / ms and fractions brought to one unit; exact text first | ask Max AI for "+6 dB" on an EQ band, then "release 100 ms"
2 | fixed | the undo list is kept when work ends, not when the panel opens or closes | plan, close the panel, move a clip, open, Undo all: it refuses
3 | fixed | track numbers mean the list the brain was sent; deleting needs the whole name | "delete tracks 3 and 4"
4 | fixed | writePart / notes with bars take out only the notes that start in them (a looped clip is cut at the range); the result says what went | write a bass, then bars 9-12 again
5 | fixed | read at the file's rate, band-limited conversion to 44.1 kHz and back, Instrumental = the untouched source minus the vocals; over 0 dBFS written as float. Measured on sines 1 - 18 kHz, 48 -> 44.1 -> 48: level within 0.001 dB, the rest under -80 dB | split a 48 kHz clip: the stems are 48 kHz and as bright as the source
6 | fixed | mode and marks are kept in the AUTO FX folder; one made before has its FX locked; a lock counts in By hand | By hand, marks, Create, open again, one more mark
7 | fixed | Stop is drawn while it works and stops thinking, rounds, steps and sessions | ask, press the red button while it thinks
8 | fixed | a new request starts with no results of the last one | API key: two requests in a row
9 | fixed | Offline: louder / quieter, left / right, "ga" = to; "everything but" refused; only chips it knows | brain Offline, each chip
10 | fixed | tempo, key, balance ... are a "Project" row, so the Undo bar is there | "make a first balance"
11 | fixed | the beat is one undo step, nothing is touched without channels; settings changed by a plan go back with Undo all | a beat, Undo all
12 | fixed | Stop reaches Learn my sounds, the MIDI conversion and the stems | "learn the sounds of ...", Stop
13 | fixed | a command that is not available fails with a reason | ask for Glue with nothing selected
14 | fixed | the step "stems" ends when the stems are placed, or with the reason why not | "split this and add a beat"
15 | fixed | readSong takes 2/4 too | a 2/4 project, "rebuild"
16 | fixed | kick, snare, clap, hat, tom, cymbal ... are drums, all of them are added up; muted clips left out. "shaker" goes with percussion, not drums | split drums, "rebuild"
17 | fixed | no room in front: one bar is put in before the whole project | alignStems with a stem at 0
18 | fixed | the picked sound takes the place of the instrument; the result says so | pickSound on a Nexus track
19 | fixed | the times are divided by the clip's speed | groove of a stretched loop
20 | fixed | Return opens the folder | hear a sound, arrow to a folder, Return
21 | fixed | MIDI files go on the selected instrument track, else a new one | double-click a .mid
22 | fixed | index made again when the browser opens (older than 2 min), when a render / bounce adds a file, when a drive comes; "Refresh" in the place menu | bounce with the browser open, search for it
23 | fixed | the search works in Recent and Find similar | type there
24 | fixed | the list is made again when the lengths are read, the row stays | a folder, Loops
25 | fixed | full count, up to 20 000 rows shown | category Loops
26 | fixed | the effect goes on the selected folder; with nothing selected a line says so | select a bus, double-click an effect
27 | fixed | Quick FX reloads its list when it opens; the browser asks the shared list | scan a plug-in, open Quick FX
28 | fixed | the menu says what it does on the instrument tab | right-click a tile
29 | fixed | an instrument with the Master selected gets a new track | Quick Actions > Instruments with the Master
30 | fixed | it asks, then every format is scanned at once | Plugin manager > Clear and rescan
31 | fixed | the box is empty after Stop or a failed read | Match, Stop, pick the same again
32 | fixed | closing does not wait; an ordered take still lands on the clip. A running render is not cut short, it ends in the background | Render, Esc
33 | fixed | the dice are gone; the job says its real step; length and time instead of FRAMES | watch a match
34 | fixed | 7 rows and a scroll bar; listening in the background. Leaving a track out = "Keep as audio" (no extra tick) | 12 stems
35 | fixed | each stem on its own track at 0, no question | drop stems on the window
36 | fixed | no instrument: the original stays | an instrument that does not load
37 | fixed | every clip of the stem onto the one new track; groove reads all clips, the kit the longest | a stem in 3 clips
38 | fixed | the clip is muted, not the track | split one of two clips
39 | fixed | the folder stays with its mix, only the FX clips are replaced; clip fades and pan are kept in the sound | mix the bus, open again, Create
40 | fixed | both lists scroll | 8 recipes
41 | fixed | menu: another FX, remove, lock | right-click an FX
42 | fixed | the clip's own length is used | cut a loop to 4 bars, Tempo Match
43 | fixed | Cancel changes nothing; the line says when old parts were replaced (Undo; no question box) | Find the parts, Cancel
44 | fixed | a long file called beat / break / top is listened to; a full mix stays as it is | drop "... Beat.wav"
45 | fixed | the window follows automation, Undo, MIDI, presets | draw a lane, play
46 | fixed | the page stays | right-click a location
47 | fixed | Back goes to the last folder; "Show in its folder" selects the file | Library, Back
48 | fixed | capitals can be changed, a taken name is said, both warn when the project uses the file; Favorites and Recent follow | rename kick to Kick
49 | fixed | read-ahead of 32768 samples on its own thread | preview from the T9
50 | fixed | nothing marked = nothing inserted; the first hit is marked | open Quick FX, Return
51 | fixed | it makes the voice again | the switch in Match
52 | fixed | no microphone | -
53 | fixed | the last line names the rest | balance of many tracks, Details
54 | fixed | one bar is one bar; an unknown track is an error | listen bar 5 to 5
55 | fixed | the two lines corrected, Max Guide added | -
56 | fixed | +0.6 for a sound word in the name or category | findPreset "pad"
57 | fixed | "not set" | a project with no key
58 | fixed | Hold shows and switches the filter itself | preset Lo-fi Drop
59 | fixed | the date line is not counted; a crash says "stopped at ..." | Plugin Lab request
60 | fixed | both folders are looked in; dft.bin is copied beside the model when needed | split with and without the T9
61 | fixed | Return applies | Tempo Match, Return
62 | fixed | watchers start when a project is opened (every 3 s) | save in the editor after opening again
63 | fixed | the window closes at once; the work uses a copy of the tempo | Cancel during "making..."
64 | fixed | "In song": loops at the project's tempo and key, in time with the running song; MIDI files are heard (plain tone, built-in kit) | play the song, click a loop
65 | fixed | instruments, effects and presets can be dragged onto tracks, strips and slots | drag Max EQ onto a slot
66 | fixed | click = jump, on a mark 1 s before it, arrows = next / last mark, "With the song" | click a mark, then With the song
67 | fixed | double-click = type the tempo; a name the length does not bear out is marked unsure | Tempo Match
68 | fixed | double-click resets, right-click types | the knobs of Auto FX
69 | fixed | held pads, Gate and the XY pad's filter are written while automation writing is on. Notes C1-G1 are not (they can be recorded as MIDI) | Write on, play, hold Reverse

Also: naming the selected tracks no longer renames all of them when the selected ones were deleted meanwhile.
