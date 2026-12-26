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

## The user's five answers, built in (26 December 2026; code: compiled, not tried by hand)
answer | what was changed | test by hand on the Mac
---|---|---
Wheel over a knob | Wheel::turn (Handling.h), the rule of the program's own sliders, in every plug-in of ours, the rack and Mix: fingers up = up, also with natural scrolling; stepped knobs too; Shift is fine in Max G-Bus as well | swipe up over a knob of Max EQ, then over a round slider: both go up
A send | mixer strip and inspector strip are one code (ChannelStrip.h): one click on the knob or the number opens the typed value after the double-click time, double-click or Option-click = 0 dB, a drag of 4 px turns it; one undo step each; tooltip | click, double-click and pull a send, Cmd+Z after each
Ruler | ArrangeView::playheadAt: on the grid with Snap on, Cmd or Shift = exactly under the mouse. Arrange ruler and its menu, the playhead line itself, clicks in the marker / signature / chord / section lanes, the rulers of the piano roll and the audio editor. Cmd is free on the cycle too. Row in Settings > mouse actions | click between two lines; the same with Cmd
Scroll in Play | a scroll by hand while playing holds the view. The playhead comes back in from the left: it walks to the middle and the song glides on; it is in the right half when the swipe ends (0.4 s): the view comes to it softly. A stop, or a key that moves the playhead, lets go at once. A zoom stays around the playhead | play, swipe far away, swipe back
Chord lane | whole beats, Shift = off the grid (at least 1/8 beat long) | pull the edge of a chord, then with Shift

Also: the tempo lane, the cycle and the inspector's numbers start a drag at the same 4 px as everything else; a double-click in the markers lane with Shift is off the grid.
Not changed: in the Routing window a click on a send's level still removes the send (undoable); its level is typed from the right-click menu. In the lanes "Clicking in the arrange moves the playhead" and "Play from here" stay exactly under the mouse. The keyboard shortcut sheet lists only keys: nothing in it named these.
