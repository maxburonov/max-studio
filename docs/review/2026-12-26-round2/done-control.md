# done-control - what was changed (26 December 2026)
All 30 findings of control.md are fixed. Compiled whole (clang, Linux) and run on its own display; "run" = tried in the running program, "code" = compiled, not tried by hand
(a trackpad's small moves, momentum, pinch, a held key's repeat, playing and the controllers do not exist there). New file: src/Handling.h (included by Common.h).

number | state | tried | test by hand on the Mac
---|---|---|---
1 | fixed | run | click in an empty lane, Return: the playhead goes to the start, no M lights up
2 | fixed | run | playhead on a clip, A, pull the new edge
3 | fixed | run (mouse wheel) | swipe very slowly up / down; Cmd + swipe in the piano roll
4, 5 | fixed | code | a long swipe down, Cmd+Z while it still rolls: no zoom
6 | fixed | code | two fingers apart over the arrange, the piano roll, the audio editor
7 | fixed | code | play with Follow on, scroll away: the view stays; press Return: it follows again
8 | fixed | run (Home) | scroll away, stopped, Return
9 | fixed | code | select everything in a long song, Z
10 | fixed | run (without own heights) | make one track taller, Option + swipe: it stays the taller one
11 | fixed | run: clip, cycle, track order, notes; the others code | hold a clip, move it, Esc
12 | fixed | run (triangle) | open and close a folder quickly
13 | fixed | run (piano roll) | click a hand-played note with Snap on: it does not move
14 | fixed | run | click beside a fader's cap: nothing moves; pull it: it follows
15 | fixed | run (Shift from the start of a drag) | pull a fader, press Shift in the middle
16, 17, 18 | fixed | code | Max EQ: double-click a band that is off; swipe over a stepped knob
19, 20 | fixed | run (20) | pull a note to the right edge and hold
21, 23 | fixed | run | mixer: Left / Right; A
22 | fixed | code | hold R for two seconds: one recording
24, 26, 27 | fixed | code | W with nothing selected
25 | fixed | code | split, move the FaderPort's fader, Cmd+Z: only the fader goes back
28 | fixed | run | pull a fader, Cmd+Z: it goes back, Cmd+Shift+Z: forth
29 | fixed | run (mute) | M, Cmd+Z
30 | fixed | code | move a clip inside a folder, look at the folder's lane

Self-tests on this build: dragtest, fxundo, settingstest (failed=0), kktest (failed=0), logictest (failed=0), monkey seeds 11 and 23 (3000 steps each, 0 failed; seed 7, on the build before the last, failed 4 times only on the time stamp it now ignores).

## Questions for the user (not changed)
1. Wheel over a knob of our plug-ins with natural scrolling: fingers up turns it down; the round sliders of the program turn up. Same way everywhere?
2. Double-click on a send's knob: in the mixer it opens the number, in the inspector it sets 0 dB. Which one everywhere?
3. A click on the ruler puts the playhead exactly under the mouse, off the grid (the cycle and Move the playhead here are on it). Onto the grid when Snap is on?
4. Scroll in Play: the view cannot be moved by hand while playing. Should it wait as Follow does now?
5. Chord lane: Shift = whole beats, everywhere else Shift = off the grid.
