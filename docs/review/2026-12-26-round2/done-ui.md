# Fixed - part "ui" (code-ui.md), branch fix-ui
Checked with the compiler's syntax check only (syn_wt.sh, Main.cpp with all headers); the app was not built or run, nothing here was heard or clicked.

number | state | what was changed | how to test by hand
---|---|---|---
1 | fixed | Fine tune goes to -49 .. 49 ct, so the whole part is never rounded up | drag past the end, go on moving, back to 0: the pitch is as before
2 | fixed | A reversed, warped, looped or tempo-following clip: the whole file is copied and the place in it stays (tempo-following too: its beats are counted over the whole file); rate from Tools::fileRate; the step is named "Open in external editor" | reverse a trimmed clip, open it in RX: it plays the same
3 | fixed | A level cut off by the fader's end is kept only when it was really cut; forgotten when several members moved at once (Undo, snapshot) or the track left the group | A, B in a group: A to -6, Undo, A to -1: B is at -1
4 | was fixed (midi-25), checked | Players::write keeps a split, trimmed or copied clip in its own span | split a Bass player, change a chord
5 | fixed | Cmd+click out of the selection: a track that is still selected leads | A B C selected, Cmd+click C, Shift+Delete: A and B go
6 | fixed | The plug-in opens on the press only in the inspector's strip and the master; in the mixer it waits for the release | drag a plug-in off a strip that is not selected
7 | fixed | The highest peak is the highest since the reset | a loud hit, then a quiet part: the number stays
8 | fixed | Playing: 0.4 s after a bar line (half a bar at most) still counts as on it; Rewind button and the ',' key | hold Rewind while playing
9 | fixed | A lower Follow choice takes off the key / the chords | Tempo + Key, then Tempo: the box stays, the pitch is 0. Parts cut at chord changes stay cut (Undo joins them)
10 | fixed | Follow (inspector), Follow tempo (audio editor), Read tempo & key, and the three Follow commands: an unknown file is read in the background, then one undo step | a new 5-minute file, Follow = Tempo: the window does not stop
11 | fixed (arrange; the editor was fixed by midi-17, checked) | The warped pieces are drawn at the marker times / the clip's rate | markers, then Option-drag the end
12 | was fixed (midi-6) for piano roll, audio editor, chord lane, checked; the Step Rack now | "Send to Arrange" starts on the signature's bar. The rack's numbers count its own beats (4 steps), unchanged | 3/4 song, playhead in bar 3
13 | fixed | The scroll is limited at every layout | scroll with a clip, then choose a track
14 | was fixed (midi-15), checked | |
15 | was fixed (midi-19), checked | |
16 | fixed | One removal routine (StretchMarkers::remove: pin, marker, helper anchors) in the arrange and the audio editor; warp goes on inside the undo step | Shift+W, Cmd+Z: Warp is off again
17 | fixed | Dropped audio / MIDI, a drawn, double-clicked or menu MIDI clip, clips dragged from another track and Paste: a frozen track refuses and says so | freeze a track, drop a file on it
18 | fixed | The mixer is made again when a folder gets or loses a plug-in | F3 open, first insert on a folder from the inspector
19 | fixed | Input monitoring looks the devices up at every use | change the buffer size with an audio track selected
20 | fixed | The setting was taken out (it did nothing) | Settings > Appearance > Windows
21 | fixed | No key: the LCD shows "-", the piano roll "no key set", Scale lock changes nothing, Chord Pads "No key set"; no key ticked in the LCD's menu. The engine's own pitch sequence stays C minor as before (Melodyne reads it) | new project
22 | fixed | Dropped under an open folder's own row (with a track shown in it): first inside the folder. Under an empty folder: after it, as before | drag a track onto the lower half of an open folder's header
23 | fixed | Only the last press waits for a render to end | Space twice during a freeze
24 | fixed | A marker moves by the distance the mouse went | take a long name at its end
25 | fixed (sections; chords were midi-34) | A new section ends where the next begins; one that runs there ends where the new one begins; two cannot begin at the same place (status line) | double-click 2 bars before a section
26 | fixed | "too short for LUFS" and the peak; the last part under 100 ms counts for the peak | select a one-shot kick
27 | fixed | The radar's angle counts all values since the reset; the phone page too | play over 5 minutes
28 | fixed | The bus's letter in the strip, its "more sends" list, the menu and the Routing window; AA .. AF after Z | a track that sends to bus 3 only: C everywhere
29 | fixed | The small folder strip redraws for name, colour, plug-in names and bypass | rename the folder in the arrange
30 | fixed | The file is opened only when the zoom needs its samples | open a big session
31 | fixed | An undo step "Project key from clip" | set it, Cmd+Z
32 | fixed | Zoom by how far the wheel went (the arrange's rule and its speed setting); sideways changes nothing | Magic Mouse, Cmd + swipe
33 | fixed | A click sets the tempo to 0.1 BPM | click in the tempo lane
34 | fixed | Taken out: Style::side and what only it used, the mixer's master branch, SettingsPanel's pages, OptionsPage, Backups (SettingsPanel::Appearance is used and stays), the tempo lane's signature strip, applyColour, fillWaveOutlinePath with its timing test, the inspector's chain and send cards with their tests, RegionInspector's own panel (its rows stay) | the inspector, the strip, the mixer and the master look as before
35 | fixed | Folder buses are rows of the Routing window: sends; the output is shown (their folder or the master), fixed as in the strip | Routing with a folder bus

Seen beside these, not changed: Main.cpp smartTempo, aiWhatIsThis and a clip dropped on the Signature lane still read an unknown file on the window's thread (Warp::analyse); Dialogs.h TempoMatch too.
