# code10-4 - mixer, inspector, automation lane, meters (snapshot 0.1.178, 7cbe7df)
Tester 4 of ten. Method: every line of the 13 files read, the callers in Main.cpp / Arrange.h / Project.h / Stream.h / QuickFX.h followed where they meet them, the merged fixes read as a diff against 6f9c423.
Proof of every MEDIUM: small programs /tmp/c10-4/p.cpp and p2.cpp. They compile the SHIPPED lines (cut out with sed) over small stand-ins for the engine's classes. The app itself was not run, so nothing here was seen on the screen.
Counts: HIGH 0, MEDIUM 7, LOW 13.

## MEDIUM

### c4-1 [MEDIUM] [CONFIRMED] Inspector.h:166-172, 337-346 - a MIDI clip's Velocity and Transpose flatten the notes for good at the ends of the range
- Steps: MIDI clip with velocities 60 / 100 / 120, inspector Velocity: drag to +64 and, in the same drag, back to 0. The row says 0, the notes are 60 / 63 / 63. Transpose the same: chord 96 / 100 / 103 to +36 and back = 91 / 91 / 91 (measured, p.cpp 1).
- Why: each note is clamped alone at every step of the drag, while the offset is stored as if the whole move was made. code-21 fixed exactly this for the Clip Pitch command (Main.cpp:13157-13160); the inspector's own row was left. A click with - and + does it too.
- Fix, Transpose: before the note loop take the clip's lowest / highest note, `mv = jlimit (-lowest, 127 - highest, mv)`, and store `cur + mv` in maxTranspose (not v). Same lines as Main.cpp:13157-13160; best one function for both.
- Fix, Velocity: the same with 1 .. 127 (`d = jlimit (1 - softest, 127 - loudest, d)`, store `cur + d`). An empty clip: skip both limits.

### c4-2 [MEDIUM] [CONFIRMED] Main.cpp:398, Arrange.h:408, ChannelStrip.h (mouseUp) - in the mixer a plain click no longer gets out of a multi-selection
- Steps: Cmd-click three strips, then a plain click on one of the three. All three stay selected (p.cpp 3), so its M, S, R and fader go on changing all three.
- Why: arrange-8 changed FinderSel::clickTrack: a press on one of several selected tracks keeps them, and the RELEASE makes it the only one. That release lives only in TrackHeader::mouseUp (Arrange.h:1558). mixer-26 sends the mixer's clicks through the same clickTrack, and ChannelStrip::mouseUp has no such part. Only a click on an unselected strip ends it.
- Fix: strips are not dragged together, so decide at the press. Main.cpp:398: `[this] (te::Track& t, const ModifierKeys& m) { if (! m.isShiftDown() && ! m.isCommandDown()) project.getSelection().selectOnly (&t); FinderSel::clickTrack (project, arrange.view, t, m); }`. Faders and M / S / R are children of the strip: their clicks do not come here, the gang stays.

### c4-3 [MEDIUM] [CONFIRMED] Routing.h:44 (FaderGang::begin) against GroupLinker - a group loses its balance when two of its members are among the selected tracks
- Steps: group B = B1, B2, B3. Select B1, B2 and an ungrouped track, drag that track's fader 6 dB down: B1 and B2 -6.0, B3 0.0 (p2.cpp). With only B1 selected all three go to -6.0.
- Why: the gang (mixer-26) moves both members in one tick; the linker reads "more than one of the group moved" as a change from outside (undo, snapshot) and mirrors nothing. M / S on the same selection do take the whole group (clickedWith withGroups).
- Fix: in begin() take one member per foreign group, the linker moves the rest: `std::set<int> seen;` and in the loop `const int h = Groups::groupOf (*x); if (h != 0 && (h == g || ! seen.insert (h).second)) continue;`.

### c4-4 [MEDIUM] [CONFIRMED] ChannelStrip.h:347-348 with foldSlots (mixer-39) - the master's FX button puts a new plug-in into the middle of a folded chain
- Steps: low window, so the master shows 4 rows; 7 plug-ins on it. The rows are P1 P2 P3 "+4 more". FX, choose a plug-in: P1 P2 P3 NEW P4 P5 P6 P7 (p.cpp 2). The tooltip says "to the next free slot".
- Why: the folded last row has `plugin == nullptr`, the button takes it for a free one. Its own search also ignores the rule of nextSlot (the last plug-in, the limiter, stays last).
- Fix: replace the two lines by `const int next = TrackHelpers::nextSlot (project.getEdit(), isMaster ? nullptr : currentTrack.get());` (as "Add a plugin..." in the row's own menu does), after a check of project.getEditPtr().

### c4-5 [MEDIUM] [CONFIRMED] Dash.h:192-198 - opening the big meters draws minutes of loudness that were never measured
- Steps: play 3 minutes with the big meter window closed, then open it. The radar and "last 60 s" are full with one flat value: 1800 of 1800 points are the loudness of this moment (p.cpp 6). A phone that connects gets the same.
- Why: lm.seconds runs on with the master strip, the history only with a watcher; the while loop fills the whole gap with the present short-term value.
- Fix: `const bool gap = lm.seconds - lastSecs > 1.0;` before the loop and push `gap ? -100.0f : (...)`. The radar already skips values under -99; let the "last 60 s" path start a new sub-path there as well.

### c4-6 [MEDIUM] [CONFIRMED] Dash.h:83, 125-132 - "Pause" in the big meters and on the phone does nothing while "Follow play" is on (the default)
- Steps: playing, press Pause: paused = 1, at the next tick (33 ms) 0 (p.cpp 5). While stopped, Start is undone the same way.
- Why: follow() writes `paused = ! pl` at every tick, not only when Play / Stop changes. The other side: "Follow play" switched off while stopped leaves paused = true, and the master strip's Integrated then stands still in the next Play until Start is pressed in the big window.
- Fix: in follow(): `if (pl != wasPlaying) { if (pl) resetLoudness(); LoudnessMeter::get().paused = ! pl; } wasPlaying = pl;`, with wasPlaying's first value taken so that a stopped start still pauses (`std::optional<bool>`), and in command ("follow:0") set `lm.paused = false`.

### c4-7 [MEDIUM] [CONFIRMED] TrackManager.h:180 - the R and FREEZE heads can only switch on when the first row is a folder
- Steps: Track Manager, a folder is the first row (a drum folder), nothing selected. Click the head R: all tracks armed. Click again: still armed (p.cpp 4). FREEZE: everything is frozen and the head never unfreezes. The same for a selection whose first row is a folder, and for a record-safe first track with R.
- Why: `v = ! get (first)`; for a folder get() is always false in these columns, so v is always true.
- Fix: for cRec / cFreeze take the first target that has the column: `auto* ref = targets.getFirst().get(); if (col == cRec || col == cFreeze) for (auto& t : targets) if (auto* at = dynamic_cast<te::AudioTrack*> (t.get()); at != nullptr && ! (col == cRec && RecSafe::is (*at))) { ref = t.get(); break; }`.

## LOW (by reading the lines, no program)

### c4-8 [LOW] [CONFIRMED] ChannelStrip.h (setTrack, meterOf), Panels.h:241, Main.cpp:17867 - a plain (VCA) folder with an insert gets a strip whose fader and pan do nothing
- Plain folders come only from older or imported projects: every place in the app makes a bus. Its first insert makes isSubmixFolder() true, but it still has no Volume & Pan plug-in. So volumeOf() is nullptr, bindVolume is not called, and the full strip (in the mixer since ui-18, in the inspector since mixer-38) shows an unbound fader and pan. The small strip before worked on the VCA.
- meterOf() then adds a level meter without an undo step. That alone keeps isSubmixFolder() true: removing the insert or Undo does not make the folder plain again, though the ui-18 comment says so. The inspector also keeps the small strip until another track is selected (selectedTrackID did not change).
- Fix: in insertAtSlot, for a FolderTrack without a volume plug-in, add VolumeAndPanPlugin in the same undo step and give it the VCA's level (then the VCA to 0 dB). Fill meterOf only when getVolumePlugin() is there.
### c4-9 [LOW] [CONFIRMED] ChannelStrip.h (toggleMasterMute) - Unmute can bring back an old level
- M at -3 dB (kept as maxPreMuteDb), then the fader pulled up by hand to -10 dB, later down to -inf: M now jumps to -3 dB. The kept level is only removed by M itself. Fix: in the master's fader.onValueChange, when the level is over -90 dB and the property is there, remove it.
### c4-10 [LOW] [CONFIRMED] Loudness.h:28-73, 123 - the true peak goes on while the measurement is held
- `paused` holds Integrated, LRA, maxima and time; truePeakRun is still raised. After Stop, a note on the keyboard changes the song's True peak and PLR. Fix: make paused atomic, and raise truePeakRun in process() only when it is not set (tpCh, the bars, goes on).
### c4-11 [LOW] [CONFIRMED] ChannelStrip.h (layoutConsole) - a low strip whose rows are exactly full has no way to add
- Rows are cut down to what fits. When the number of plug-ins (or sends) then equals the rows, nothing is folded and no "+" row is left, so the strip offers no place for one more. Fix: fold when `slots.getLast().first >= last.slot` and the rows were cut down; for sends `total >= sendRows` in that case ("+1 more" has "Add ...").
### c4-12 [LOW] [CONFIRMED] Panels.h:172-178 - the row names on the mixer's left stay at the old heights
- A send or plug-in that needs a new row moves the rows on all strips (layoutConsole from the timer), but nobody repaints MixerView, which draws "Sends", "Audio FX". Fix: a static hook called at the end of layoutConsole when laidRows changed, and MixerView repaints its left column.
### c4-13 [LOW] [CONFIRMED] ChannelStrip.h (showAddSendMenu) - a bus is offered a send to itself
- The engine drops the loop, so the send stands there at 0 dB and is silent. "Send to" in Buses::showSendMenu and the Routing window both refuse the track's own return; this menu tests sends only. Fix: the same AuxReturnPlugin test in the `already` loop.
### c4-14 [LOW] [CONFIRMED] ChannelStrip.h (consoleRows) - the folder buses are not counted for the common rows
- Only getAudioTracks is asked. A folder bus with more plug-ins or sends than any track gets "+n more", or no free row, while there would be room. Fix: getAllTracks, audio tracks and submix folders.
### c4-15 [LOW] [CONFIRMED] TrackManager.h (Rows::mouseDown) - a right-click changes the cell
- Mute, On, Freeze ... are switched by a right-click or Ctrl-click; mixer-2 took this out of the inspector. Fix: `if (e.mods.isPopupMenu()) return;` for every column but Input and Output.
### c4-16 [LOW] [CONFIRMED] Panels.h (FolderStrip::paint, tooltips) - the strip of a plain folder says "FOLDER BUS"
- Since mixer-38 a bus never gets this strip; a plain folder has no sum and its pan is off. Fix: "FOLDER", tooltips "The folder's level (scales the tracks in it)".
### c4-17 [LOW] [CONFIRMED] ChannelStrip.h (itemDropped, copy) - a copy of a plug-in switched off by "Bypass all" carries the mark along
- The copied state keeps maxBypassAll: the other strip's power button is lit as bypassed, and its first click switches on instead of off. Fix: remove maxBypassAll (and maxLLBypassed, with enabled set back to true) from `v` with the ID.
### c4-18 [LOW] [CONFIRMED] Inspector.h (begin) - changes of a track stand in the Undo History as "Clip: Volume", "Clip: Pan", "Clip: Group"
- begin() writes "Clip: " for the track's rows too. Fix: the prefix only when `clips` is not empty.
### c4-19 [LOW] [CONFIRMED] Automation.h (AutoRange::pin) - a range on a bent segment changes the line outside it
- The points at the ends are added with curve 0. In a segment with a bend (Fast start / Fast end) the part before the range keeps the bend over a shorter stretch, the part after it becomes straight, though the text says "the line outside it untouched". Fix: when the segment that is cut has a curve, add a few points (every 1/16 of it) with the values it had, before the ends are set.
### c4-20 [LOW] [PLAUSIBLE] TrackManager.h (showInputMenu, pick) - an input that is gone when it is picked means "No input"
- The device is looked up again by name; not found, `wanted` stays nullptr and Inputs::set takes every input off all chosen rows. Needs a device that vanishes while the menu is open. Fix: `if (wanted == nullptr && name.isNotEmpty()) { lastError = name + " is not there any more"; refresh(); return; }`.

## Files read (wt/read/src)
| file | lines | for |
|---|---|---|
| ChannelStrip.h | 2519 / 2519 | meters, knobs, the strip of the mixer, the inspector and the master |
| Panels.h | 333 / 333 | plain folder strip, the mixer |
| Routing.h | 576 / 576 | groups, fader gang, inputs, buses, routing window |
| Session.h | 1133 / 1133 | stretch modes, plug-in list, track helpers, patterns, factory kit |
| Dash.h | 519 / 519 | big meters: data and drawing |
| Automation.h | 718 / 718 | lane, ranges, last touched, take envelopes |
| SmartInspector.h | 965 / 965 | the inspector |
| Inspector.h | 421 / 421 | the rows behind it |
| TrackManager.h | 450 / 450 | track table |
| Loudness.h | 617 / 617 | BS.1770 meter, scope, spectrum |
| Reference.h | 179 / 179 | A / B |
| Plugins.h | 199 / 199 | monitor and transient plug-ins |
| ViewPanels.h | 399 / 399 | Quick Controls, toolbar |

## Against the older reports
Searched by keyword in 2026-12-24, 2026-12-26 and round 2, after the reading. c4-1 is the half of code-21 that was left. c4-2 comes from arrange-8 + mixer-26, c4-3 from mixer-26, c4-4 from mixer-39, c4-8 from ui-18 + mixer-38, c4-9 from mixer-10. c4-13: mixer.md lists the case as "silent, no crash, ok"; new is only that the two other places refuse it. c4-5, c4-6 and c4-7 were there before the merge and found nowhere.
