# control - the handling of the whole program (round 2, 26 December 2026)

Files and lines are those of the state before the fixes (commit 8ef9b51). "seen" = the fault was seen in the running program (Linux build of 0.1.176, own display,
xdotool); "code" = read in the code to its end. What a trackpad sends (moves of 1/512 a pixel, momentum, pinch) cannot be produced on Linux: those are from the code
of JUCE's Mac window (juce_NSViewComponentPeer_mac.mm, redirectMouseWheel) and still have to be felt on the Mac.

## Findings
### control-1 [HIGH] [seen] Main.cpp:576, 738; JUCE Component::grabKeyboardFocusInternal - after a click the keyboard sits on some button: Return presses it
- Steps: click in an empty lane, press Return. Expected: the playhead goes to the start. It muted the first track of the list (the M of its header). Click a track's M, press Return: mute off again instead of Go to Start.
- Why: a component that wants no keyboard gives it to the first child of its parents that does: buttons do. JUCE's Button takes Return, ComboBox the arrows, Viewport the arrows, before the window's shortcuts are asked. The same after a name field closes.
- Fix: one listener (Handling.h KeyHome): in the main window and the mixer's own window a button, a menu box or a scrolling panel hands the keyboard back to the window or editor it sits in. Lists and text fields keep it; dialogs are not touched.
### control-2 [HIGH] [seen] Arrange.h:5049 - the playhead line lies over the clips and takes the press within 4 px
- Steps: put the playhead on a clip, A (split), pull the new edge. The playhead moves, the clip is not trimmed. A click on the line alone moved the playhead by up to 4 px, off the grid; the next split was off the grid.
- Fix: a clip's edge (9 px) and the automation lane go first; the line is moved from where it is and only by a real drag (4 px). The view scrolls when it is pulled past the edge, also from the ruler.
### control-3 [MEDIUM] [code] Arrange.h:5385, PianoRoll.h:416, AudioEditor.h:321, AutoFxDialog.h:622, SmartInspector.h:261, ChannelRack.h:172, NewFromTemplate.h:87, GridToAudio.h:524 - the wheel counted per event
- Why: vertical scrolling was cut to whole pixels move by move (a slow swipe did nothing). In the piano roll every tiny move of a trackpad was a 15 % zoom step or a whole step of the note height, and a sideways move zoomed out. The audio editor and Auto FX took the weaker direction. Grid to Audio went the other way round than the arrange.
- Fix: Wheel::Pixels keeps the rest; one zoom law everywhere (exp, by the setting Zoom speed), at the mouse; the piano roll obeys the setting "Mouse wheel: Zoom" and scrolls by the picture, not by 8 beats.
### control-4 [MEDIUM] [code] Arrange.h:5333, PianoRoll.h:416 - a swipe up / down drifts sideways: the direction was chosen anew for every move. Fix: Wheel::Swipe keeps it until the hand really turns.
### control-5 [MEDIUM] [code] same places - the momentum of a swipe took the keys pressed later: swipe, then Cmd+Z = a zoom jump. Fix: momentum keeps the keys of the swipe.
### control-6 [GAP] [code] Arrange.h, PianoRoll.h, AudioEditor.h - two fingers apart / together did nothing (only Grid to Audio knew it). Fix: time zoom at the mouse in all three.
### control-7 [HIGH] [code] Arrange.h:5110, PianoRoll.h:1153 - playing with Follow on, the user could not look anywhere else: the view was pulled back at once, also under a trim or a fade; the piano roll turned its pages with Follow off too
- Fix: scrolled or zoomed away = the view stays, until the playhead is in it again, the song stops, or a key moves the playhead (one status line says so). No page turns while the mouse holds something. The piano roll obeys Follow.
### control-8 [MEDIUM] [code] Main.cpp:15106, 15122, 15254, 11498, 11512, 12714, ControlSurface.h, KompleteKontrol.h - Return, End, markers, bars, grid lines, Tab, Left / Right and the controllers moved the playhead or picked a clip out of sight. Fix: the view goes there when it does not show (playing with Follow off it stays).
### control-9 [MEDIUM] [code] Arrange.h:5560 - Zoom to Selection had other limits (2 - 4000 px/s) than all other zooms (0.5 - 2000): a long song did not fit, and after a close zoom the next touch of the wheel jumped out to half. Fix: one limit.
### control-10 [MEDIUM] [code] Arrange.h:5349, 5530, 5732 - every vertical zoom threw away the heights of tracks made taller by hand, and Option + wheel jumped from a tall view down to 220 px. Fix: they keep their ratio (also through the smallest and tallest size); double-click on the slider still makes all equal.
### control-11 [GAP] [code] Arrange.h, Automation.h, PianoRoll.h, TempoTrack.h, ChordTrack.h, Arranger.h, GlobalTracks.h, AudioEditor.h - no drag could be given up: Esc closed a plug-in window instead, and Cmd+Z or Delete in the middle of a drag changed the project under the mouse (slipped MIDI notes are held by raw pointers there: PLAUSIBLE crash)
- Fix: HeldDrag (Handling.h). Esc puts everything back without an undo step: moving, trimming, slipping, stretching, fades, crossfades, stretch markers, take envelopes, ranges, the rubber band, a drawn MIDI clip, the cycle, track order and height, automation, tempo, chords, sections, markers, notes. Until the mouse is let go only play, record, zoom, snap, grid, click and Follow work by key.
### control-12 [LOW] [code] Arrange.h:1465, 1509, 1512 - opening and closing a folder quickly asked for a name; the resize zone (8 px) was larger than its cursor (6 px), and a click there changed the height. Fixed.
### control-13 [HIGH] [code] PianoRoll.h:347, Arrange.h:2972, 4166, Automation.h:393, AudioEditor.h:293, GlobalTracks.h:106, ChordTrack.h:505 - no threshold: a click with 1 px of shake moved the thing
- A note played by hand off the grid went onto the grid by being selected, or to the next pitch; a stretch marker onto the grid; an automation or envelope point to the mouse; a marker taken at the end of its name jumped by the length of the name.
- Fix: 4 px, the same everywhere (reallyDragged), and points and markers are held where they were taken. An automation point pulled straight up or down keeps its time. Markers: Shift is off the grid too (as clips), Cmd as before.
### control-14 [HIGH] [seen] Arrange.h:1136, ChannelStrip.h (fader), Panels.h:11 - a fader jumps to the mouse
- Steps: take the cap at its upper edge, or click in the slot beside it: the level changes at once, for every selected track.
- Fix: relative (the cap follows the mouse 1:1 from where it stands). Double-click = 0 dB, Option + click, typing: as before. The track header's volume and pan now use the same mouse table as the mixer.
### control-15 [MEDIUM] [code] MaxModule.h:241 and every plug-in of ours, SmartInspector.h, Inspector.h, PluginWindow.h, TopBar.h - Shift (fine) pressed or let go in the middle of a drag made the value jump (it was counted from the press); faders and send knobs had no Shift at all. Fix: FineDrag counts move by move; Shift = a fifth of the way on every fader, knob and number; Cmd too on faders and pans.
### control-16 [MEDIUM] [code] ChannelEQ.h:1649, 1671, 1713 - a press on an EQ point moved it under the mouse and switched a band that is off on, so a double-click could never switch it on; Shift was not fine there. Fixed.
### control-17 [LOW] [code] ChannelEQ.h:1750 - the arrow keys on a band had no undo step of their own. Fixed.
### control-18 [MEDIUM] [code] MaxGBus.h:325, MaxComp.h:548, MaxRack.h:1131, PluginWindow.h:608 - stepped knobs, the rack's list and Mix took a whole step for every tiny move of a trackpad; momentum went on turning after the fingers had left. Fix: Wheel::Steps, no turning by momentum.
### control-19 [LOW] [code] AudioEditor.h:289 - a click on the audio editor's ruler did nothing (in the piano roll and the arrange it moves the playhead). Fixed.
### control-20 [GAP] [code] PianoRoll.h:319 - notes or the lasso held at the edge did not scroll. Fixed as in the arrange.
### control-21 [MEDIUM] [code] Main.cpp:16184 - Left / Right in the mixer chose clips of the hidden arrange (and Delete, W ... then meant them). Fix: strip to strip; Up / Down no longer stop at folders that have no strip.
### control-22 [HIGH] [code] Main.cpp:15901, 594 - a key held a little too long repeats: R started the recording and stopped it again, M, S, W, F3 went on and off, A split again and again, Esc closed every plug-in window. Fix: only moving, zooming, gain / pitch steps, Undo, Duplicate go on. In a plug-in's own text field Cmd+Z takes back the typing.
### control-23 [MEDIUM] [code] Main.cpp:15887 - A, W, Cmd+D, Cmd+J, the gain and pitch keys changed clips while the mixer or the step rack covered them (only Delete and Cut were guarded). Fixed, with a status line.
### control-24 [LOW] [code] Main.cpp - W, Cmd+D, Delete, Cmd+X, F1 and Open in Editor did nothing without a word when nothing was selected. Status lines.
### control-25 [MEDIUM] [code] ControlSurface.h:110, KompleteKontrol.h:350 - a move of the FaderPort's fader or knob, or of a keyboard's knob, went into the undo step before it: Undo also took back the split made before. Fix: one move = one step.
### control-26 [LOW] [code] Inspector.h:186 - a number opened to type in and left again was set to its shown rounding. Fixed. The fields of the inspector and the top bar are deleted once, whatever closes them.
### control-27 [LOW] [code] GlobalTracks.h:67 - the hint of the Markers lane named Option+M; the key is Cmd+Option+M. Fixed. A right-click on the arrange bar's switches or the tempo no longer acts as a left click.
### control-28 [HIGH] [seen] tracktion_AutomatableParameter.cpp:1244 - Undo of a fader, a pan or any plug-in knob of the engine's own kind did nothing to the sound
- Steps: move a track's fader, Cmd+Z. The Undo History shows the step "Fader" taken back; the fader stays where it is. The project's data has the old level, the sound the new one: saved and opened again, the song plays the old level.
- Why: Undo writes the project's data; the parameter only tells its listeners and keeps its own value (our own plug-ins read it again themselves, the faders and pans do not).
- Fix: during Undo / Redo the parameter takes the value from the data.
### control-29 [MEDIUM] [seen] Project.h:159, 168, Common.h:1916, ControlSurface.h, KompleteKontrol.h, Panels.h, ChannelRack.h - Cmd+Z after a mute or solo of one track left it on and took back what was done before it (setMute / setSolo write past the undo manager; only the case of several tracks went through it). Fix: TrackSwitch, one named step everywhere.
### control-30 [LOW] [seen] Arrange.h:4662 - a folder's small picture of its clips stayed as it was after a move, an Esc or Undo inside it. Fixed.

## After the merge with main (26 December, 03:30)
- One fine-drag rule everywhere (FineDrag); the "Shift changed" lines of the plug-in fixer are gone, his MaxUndo / MaxWheel, knob rules and windows stay. Knobs added since then (A-Type, Max Voice wheel) do not turn by momentum either.
- The audio editor's new range: Esc in the drag gives it up, it scrolls at the edge; its ruler moves the playhead and follows the drag.
- Mute and solo: Project::toggleMute / toggleSolo is the one way (buttons, M / S, step rack, folder strip, FaderPort, Komplete Kontrol); inside them TrackSwitch. Exclusive solo and Recall Mix Snapshot go into the same undo step.
- Undo of a parameter: the version of plugins-1 is kept (it leaves a parameter alone while its automation moves it).
