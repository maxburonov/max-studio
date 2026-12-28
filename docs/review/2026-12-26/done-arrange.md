# done-arrange - the findings of arrange.md, and midi-1 (26 December 2026)

Checked: clang syntax check of Main.cpp with all headers (only SYN_END). The snap rule of arrange-11 also in a small program: in 4/4 it gives the same lines as before for the grids 1 bar to 1/16, and the right bars in 6/8 and 3/4. Nothing was run in the app.

number | state | what was changed | test by hand
---|---|---|---
1 | fixed | Duplicate Track and Copy of tracks take the Melodyne archive of every clip inside (Session.h clipsInside, FinderSel::duplicateTracks, MaxClipboard::copyTracks) | duplicate a track with a Melodyne clip, compare both
2 | fixed | one function dropMarquee clears the range on screen and in the project; called by a press on a clip or a header, arrows, Select All / Following / the Select items, Deselect All, after a paste | draw a range, click another clip, Delete: the clip goes
3 | fixed | a MIDI slip to the left stops at the clip's own first note (per clip) | Option + drag a MIDI clip's notes to the left
4 = midi-1 | fixed in all four places | one rule TrackHelpers::giveInputForArm: an instrument gets the MIDI inputs, never audio; an audio track the first audio input WITHOUT taking it from another track; nothing there: a status line. In the header R also selects the instrument | keyboard on instrument A, press R on instrument B, record
5 | fixed | Follow turns the page to at most 10 % of the width before the playhead | zoom in to 1 s, play with Follow
6 | fixed | dragStartH set first; the triangle and the colour column start no drag | click a folder's triangle with a shaking hand
7 | fixed | the 5 ms joins are folded back before each comp edit (old slivers go too); the window also finds the whole run of a crossfaded comp when opened again | Comp Takes: drag, then click pieces, look at the lane
8 | fixed | a press on one of several selected tracks keeps them; the release without a drag selects the one | Cmd + click three headers, drag one
9 | fixed | Delete, Duplicate, Move to / Out of folder, icon: the selected tracks; keys M, S, Shift+Delete too, one undo step | select five tracks, M, then Shift+Delete, Undo
10 | fixed | Delete (with Ripple), Split, Reverse of the clip menu work on the selection; Split greyed when the playhead is in none | select five clips, right-click > Delete
11 | fixed | ArrangeView::nearestLine / stepAt / barOf: every snap named in the finding, the drawn grid, the slip keys and the nudge | 6/8 project, grid 1 bar, drag a clip
12 | fixed | gesture begin / end for the header's volume and pan, the mixer fader, ParamKnob (HeldParam) | Touch, play, let the fader go: writing stops at once
13 | fixed | fade names: Fast start (convex), Slow start (concave), also for a crossfade | right-click a fade-in
14 | fixed | heights, closed folders, zoom, start, scroll kept in the project (written right before each save, no undo, no "unsaved" mark), read when another project is shown | close folders, save, open again
15 | fixed | Arranger::closeTime / openTime: sections and chords go with Cut Section, Insert Silence, Paste / Duplicate Time; the pasted range's chords come along | sections + chords, Cut Section, Undo
16 | fixed | a click on a beat that has a tempo takes that one; no change under 3 px; the point moves from where it is; the menu item is greyed there. A plain click elsewhere still adds a point: click or double-click is his decision | click near bar 1 in the Tempo lane
17 | fixed | Cmd + drag draws MIDI on instruments only | Cmd + drag on a vocal track: rubber band
18 | fixed | folder: its first audio track; none or nothing selected: a new track; Paste here greyed without clips | select a folder, Cmd+V
19 | fixed | layers off: paste, Cmd+D, drops, the Move / Shuffle items and the nudge cut what is under them | layers off, paste over a clip
20 | fixed | with 2 | draw a range, click it away, Render > selection
21 | fixed | Z goes back only for the same range still on the screen; else it zooms to the new one and keeps the first way back | Z on clip A, select B, Z, Z
22 | fixed | the loop of a MIDI clip is stretched with its notes | loop on, Option + drag the end
23 | fixed | the wheel goes to the "+" | many tracks, wheel down
24 | fixed | drops over the ruler / global lanes hit no hidden track; never before the visible part | drop a file on the Markers lane
25 | fixed | no automation lane or item for folders | right-click a folder
26 | fixed | the lane shows "Key..." when none was set, nothing ticked. The top bar and the piano roll have their own "Cm" default, not touched | new project
27 | fixed | a section something is dropped into is split in two | drop a Break into a Verse
28 | fixed | Cancel on a new marker removes it and its undo step | double-click in Markers, Escape
29 | fixed | an existing crossfade changes from the length it has; outwards longer, inwards shorter | pull a 500 ms crossfade
30 | fixed | status line without an input; the tooltip says it holds for the input | I on a track without an input
31 | fixed | W: all take one state | four takes, W
32 | fixed | Select All, Following and the Select items leave out hidden tracks | hide a track, Cmd+A
33 | fixed | the name field holds the track's ID, not the header; deleted once | rename, open another project meanwhile
34 | fixed | a range drawn in a clip's band goes over the tracks between (over 12 px up / down); a closed folder stands for its tracks | drag the band down over the stems, Delete
35 | fixed | the lanes scroll while a clip move, trim, stretch, range, rubber band, MIDI draw, the cycle or a header drag is held at the edge; drags count from the time at the press | drag a clip to the right edge and hold
36 | fixed | four actions: Nudge Clips Left / Right by a grid step and by 10 ms, at the end of the action list, no keys given | give them keys, nudge
37 | fixed | a box where a dragged file lands; "2 files skipped: not audio or MIDI" | drag a file over the tracks
38 | fixed, but one lane a track | right-click on a point: Value..., Delete; Option + drag beside the points = a range; a drag of the line in a range moves its points; Delete, Cut, Copy, Paste on them. Several lanes a track need a new design of the track; scaling is not in it | Option + drag on the line, drag it up, Delete, Undo
39 | fixed | a MIDI clip without a loop (not a Step Rack pattern) can be pulled out to the left; notes and controllers move with it, one undo step | trim the left edge outwards, Undo
40 | fixed | a section's ends can be dragged to the bars, up to the neighbour; bars counted by the real signatures | drag a section's edge
41 | fixed | stopped: the playhead goes to the end of the pasted clips; setting "Pasting clips moves the playhead to their end", on | Cmd+V twice
42 | fixed | the header's volume shows dB while dragged, folders too | drag it
43 | fixed | frozen track: a press selects only and says so; the clip commands and the Move / Trim items stop with the same line | freeze, drag a clip
44 | fixed | the automation lane compares the curve's content | move a point, Cmd+Z
45 | fixed | the item opens the external editor | right-click > Open in ...
