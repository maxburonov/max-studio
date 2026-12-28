# The big test 0.1.177 - mixer / routing / master / inspector

Read line by line: ChannelStrip.h, ChannelRack.h, Routing.h, Panels.h, Dash.h, Glass.h, TrackManager.h, Inspector.h, SmartInspector.h, Loudness.h, MasterTap.h, Reference.h, ViewPanels.h, PerformanceView.h, ChainClipboard.h, Session.h.
Followed from there: parts of Common.h, MouseActions.h, Plugins.h (Monitor), Project.h (selection, SoloSends, IdleTracks, makeBus, changed flag), Main.cpp (strip wiring, commands, Max AI sends), Arrange.h (track header), ControlSurface.h, and the engine's
EditNodeBuilder, AuxSendNode, ReturnNode, TrackMutingNode, AudioTrack, FolderTrack, VolumeAndPan, InputDevice, Edit. Nothing was run on a Mac: CONFIRMED means proved from the code; the arithmetic of mixer-2 and mixer-15 was also run in a small program.

# Part 1 - findings

## HIGH

### mixer-1 [HIGH] [CONFIRMED] src/ChannelStrip.h:279-286 - Scrolling the mixer with the trackpad moves faders and pans
- Steps: open the mixer with more tracks than fit, put the mouse over a fader or pan knob, scroll sideways with two fingers. The fader under the mouse moves instead of the mixer. In a group the whole group moves.
- Why: the strip's `fader` and `pan` are JUCE sliders with the wheel on (`scrollWheelEnabled = true`, juce_Slider.cpp:1350). `mouseWheelMove` (1139) takes deltaX when it is larger than deltaY, sets the value and returns true, so the Viewport never gets the scroll. The arrange header switches it off for this reason (Arrange.h:968-969, "it never turns these"); no strip does. The master strip, the strip under the inspector and `FolderStrip` (Panels.h:11-24) have the same fault.
- Fix: in the ChannelStrip constructor `fader.setScrollWheelEnabled (false); pan.setScrollWheelEnabled (false);`, the same two lines in the FolderStrip constructor.

### mixer-2 [HIGH] [CONFIRMED] src/SmartInspector.h:133-135, 337-343 - A click on the word or the number of a slider row jumps the value to its end: Gain +24 dB, Volume +6 dB
- Steps: select a clip, click the number at the right of "Gain" (to type it): the clip goes to +24 dB. Click the word "Gain": -100 dB. Volume of a track: number = +12 asked, the fader stops at +6 dB; word = -60 dB. Pan: hard right / hard left. While playing this is a blast.
- Why: `mouseDown` tests the whole row (`it.r.contains (pos)`), then `setFromSlider` clamps x to the ends of `valueR`, which is only 56 px of a 216 px row (236 px column; 68 px at the widest). Computed: x = 206 gives Volume 12, Gain 24, Pan 100; x = 30 gives -60, -100, -100. A right-click does it as well. The same 56 px carry 72 dB (1.3 dB per px) and 124 dB (2.2 dB per px), so a wanted value can hardly be set.
- Fix: in `case Item::ctl` first `if (e.mods.isPopupMenu()) return;`. For `it.slider`: only when `it.valueR.expanded (6, 6).contains (pos)` start the drag, and drag relative to the start value (Shift = fine). A click right of `valueR` opens `UI::askValue` with the row's value (see mixer-24). A click on the word does nothing. Volume range in Inspector.h:596: `-60, 6`.

### mixer-3 [HIGH] [CONFIRMED] src/Project.h:1448-1470 - A reverb / delay bus that only a folder bus sends to is put to sleep: no reverb, also in the render
- Steps: mixer, strip of a folder bus, empty send slot, "New reverb bus". Stop for a second or two. Play: the reverb is silent. The rendered file has none either.
- Why: `IdleTracks::handleAsyncUpdate` collects bus numbers only from `awake`, a set of audio tracks (`te::getAudioTracks`). Sends on a `FolderTrack` are never looked at. The bus has no clip, input or awake sender, so `process` becomes false (1478-1483) and EditNodeBuilder skips it (`if (! at->isProcessing (true))`), live and offline. "Idle tracks sleep" is on by default (SettingsCatalogue.h:395).
- Fix: before the `for (bool grew...)` loop build `std::set<int> folderBuses` from every enabled AuxSendPlugin on the pluginList of each `te::getTracksOfType<te::FolderTrack> (edit, true)`; start `buses` with it in each round.

### mixer-4 [HIGH] [CONFIRMED] src/Plugins.h:46-76 with tracktion_EditNodeBuilder.cpp:1971-1979 - LUFS, true peak, spectrum, phase and the phone stream are measured before the master fader
- Steps: play, pull the master fader down 10 dB. The Peak read-out falls; Short-term, Integrated, True peak and the big "Master meters" window stay the same. At +3 dB the true peak shown is 3 dB lower than the file that is delivered.
- Why: MonitorPlugin is the last plug-in of the master list, but the engine adds the master volume after that list. All meters are fed from MonitorPlugin; only the peak meter (`masterLevels`) is after the fader. Two more effects: "Level match" (Reference.h:106) matches the reference to the level before the fader, so at -6 dB the reference plays 6 dB louder than the mix; phones hear the mix without the master fader.
- Fix: in our engine copy: in `createPluginNodeForList` skip a plug-in of type "MaxMonitor" when the list is the master list; in `createMasterPluginsNode`, after `masterVolPlugin`, find it in the list and add `node = createNodeForPlugin (*monitor, nullptr, std::move (node), params)`. In a render it already does nothing. Test: master at -10 dB, LUFS falls by 10.0.

## MEDIUM

### mixer-5 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:2694-2718 (also Main.cpp:12128) - A new bus can take a bus number that is already in use
- Steps: let Max AI make a return ("add a reverb send"), then "New delay bus" on a strip. Both returns are on bus A: every send to the delay also feeds the reverb and the other way round.
- Why: `newBus` and `makeTrackABus` look for the first bus without a NAME. Max AI's return (Main.cpp:14165-14174) sets the number but no name. Imported or pasted returns without a name do the same. With all 32 names taken `newBus` goes on with bus 32.
- Fix: one helper `int freeBus (te::Edit&)`: the first of 0..31 with no name and with no AuxReturnPlugin / AuxSendPlugin using it (-1: none, say so). Use it in newBus, makeTrackABus and NewTracksPanel; call `setAuxBusName` in the Max AI path.

### mixer-6 [MEDIUM] [CONFIRMED] src/Project.h:1322-1336 - Solo loses the reverb of a folder bus
- Steps: a folder bus sends to a reverb bus. Solo the folder, or a track in it: the reverb is gone.
- Why: `SoloSends` calls `addSendsOf` only for audio tracks; the folder's own sends are not collected, so the reverb bus is not solo-safe.
- Fix: also `for (auto* f : te::getTracksOfType<te::FolderTrack> (edit, true)) if (f->isSolo (true)) addSendsOf (*f);`, and add the sends of the folders put into `keep`.

### mixer-7 [MEDIUM] [CONFIRMED] src/Arrange.h:1869, ChannelStrip.h:2365, TrackManager.h:260, ControlSurface.h:314 - Arming a track without an input takes the input away from the track that had it
- Steps: two tracks with "No input". Press R on the first (it gets input 1), then R on the second: the first is disarmed and shows "No input" again. Track Manager, column R with several rows: only the last one stays armed.
- Why: `setTarget (id, true, ...)`: `true` = move, the engine removes every other target of that input (tracktion_InputDevice.cpp:107). The input box itself uses `false`.
- Fix: `false` in these four calls.

### mixer-8 [MEDIUM] [CONFIRMED] src/SmartInspector.h:733, src/ControlSurface.h:305 - Record safe does not protect against the inspector's R and the FaderPort
- Steps: Cmd-click R on a finished vocal (record safe). Press R in the inspector or Arm on the FaderPort: the track is armed.
- Why: `FaderPortDriver::toggleArm` has no `RecSafe` check; only the header, the strip and the Track Manager do.
- Fix: first line of `toggleArm`: `if (RecSafe::is (at)) return;`. In the chip: `if (! RecSafe::intercept (*a)) FaderPortDriver::toggleArm (...)`.

### mixer-9 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:396, 388, 533-534, Routing.h:11 - A comment, a group or a meter mode does not count as a change: closing loses it without a question
- Steps: save, write a comment on a strip (or set Group A), quit. No question; next time it is gone. No recovery copy or backup is due either.
- Why: they are written with a null undo manager. `Edit::markAsChanged` comes from the undo manager and from mute / solo only (tracktion_Edit.cpp:53, 140); `Project::hasChanged` / `noteChanges` rely on that flag.
- Fix: call `project.getEdit().markAsChanged()` after these writes; better: write group and meter mode with `&edit.getUndoManager()`.

### mixer-10 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:422, 2378-2391 - Master mute: the button can lie, and after reopening the fader's level is lost
- Steps: (a) master at -4 dB, M, save, close, open, M: the fader comes back at 0 dB, not -4. (b) M, then Undo, or raise the fader, or open another project: M stays lit while the master sounds.
- Why: mute is `vp->muteOrUnmute()`: it sets the fader to -100 dB and keeps the old level only in a member (`lastVolumeBeforeMute = 0.0f`), never saved. `refreshButtons` updates M only when `track()` is not null; the master's M is set only in its own onClick. A project saved muted opens with M unlit.
- Fix: keep the level in the master volume's state (`maxPreMuteDb`, with the undo manager) and restore from it; in `timerCallback` for the master set `muteB` from `volume->getVolumeDb() < -90.0f`.

### mixer-11 [MEDIUM] [CONFIRMED] src/Routing.h:42-60 - A group stops working while a fader automation of one of its tracks plays
- Steps: tracks A and B in group A, volume automation on A. Play and move B's fader, or press M / S on B: the others do not follow. The difference stays after Stop.
- Why: a member whose automation moves counts in `movedInGroup`; together with the moved one that is 2, "the change came from outside", and the change is skipped while `last` is already updated.
- Fix: count a level change only when `! vp->volParam->isAutomationActive()`; count mute and solo apart from the level.

### mixer-12 [MEDIUM] [CONFIRMED] src/Routing.h:82 with Project.h:1301-1305 - Solo on a grouped track switches itself off when "Exclusive solo" is on
- Steps: Settings > Mixing > Exclusive solo on, two tracks in one group, Solo on the first: a moment later neither is soloed.
- Why: the linker solos the second; the exclusive-solo listener un-solos the first; the next tick mirrors that and un-solos the second.
- Fix: in SoloSends skip a track whose `Groups::groupOf` equals that of the newly soloed one (not 0). Routing.h comes after Project.h, so read the "maxGroup" property of the track directly.

### mixer-13 [MEDIUM] [CONFIRMED] src/Routing.h:38 with ChannelStrip.h:363, 546-550 - The Group box on a folder bus does nothing
- Steps: put a folder bus and a track in Group A, move either fader: nothing follows.
- Why: the strip shows the box for a folder bus, but GroupLinker goes through `te::getAudioTracks` only.
- Fix: a list of `te::Track*`: audio tracks plus submix folders, with `ChannelStrip::volumeOf`-style access. Until then `groupBox.setVisible (! bus)`.

### mixer-14 [MEDIUM] [CONFIRMED] src/Routing.h:92-100, Main.cpp:15515 - The Routing window cannot scroll: with many tracks or buses the rest cannot be reached
- Steps: 60 tracks, open Routing: 32 rows fit in its largest starting size (900 px); 60 need 1660 px. More than about 9 buses run off the right side.
- Why: RoutingMatrix is put into the window without a Viewport; `setSize` caps at 1200 x 900. The help line is drawn over the rows at the bottom.
- Fix: wrap it as PerformanceWindowContent does (a Viewport with both bars) and give the matrix its full size in `refresh()`; draw the head row and the help line outside the scrolled part.

### mixer-15 [MEDIUM] [CONFIRMED] src/Session.h:579-581 - A plug-in cannot be put in front of the first one: "Move to slot 1" lands in slot 2
- Steps: A, B, C in slots 1-3. Drag C onto slot 1, or right-click C > Move to slot > Slot 1. Result: A, C, B. The same for a new plug-in picked for a used slot.
- Why: `insertAtSlot` looks for the first plug-in with a slot GREATER than the wanted one, so it always goes behind the one that is there.
- Fix: `if (s.first >= slot)`. `fxSlots` then moves the others down by one (its `jmax (s, next)`).

### mixer-16 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:1108-1114 - Changing the input disarms the track; while recording the box shows an input that is not set
- Steps: (a) arm, then pick another input: R goes out, the take is not recorded. (b) while recording pick another input: the box shows the new one, the old one goes on recording.
- Why: (a) `removeTarget` + `setTarget` makes a new destination with `armed` = false. (b) the engine refuses ("Can't change tracks whilst recording is active"), the result is ignored, and `refreshInputs` returns early because its key has not changed.
- Fix: remember `isRecordingEnabled` before and set it on the new input; `inputsKey = 0;` before the last `refreshInputs()`, and say why it was refused.

### mixer-17 [MEDIUM] [CONFIRMED] src/Main.cpp:15727-15737, src/TrackManager.h:116-117, 136, 156 - "Unmute All", "Unsolo All" and a whole M / S column cannot be undone, and Undo then takes back something else
- Steps: a mix with 12 muted tracks, Unmute All by mistake, Cmd+Z: the mutes stay off and the last real edit is undone.
- Why: the engine binds mute and solo with a null undo manager (tracktion_AudioTrack.cpp:109-111); the "Unmute All" / "Track Manager" transaction stays empty.
- Fix: in these commands write `t->state.setProperty (te::IDs::mute, v, &um)` (and `solo`) instead of setMute / setSolo.

### mixer-18 [MEDIUM] [CONFIRMED] src/Project.h:1749, src/Routing.h:106, 134, ChannelStrip.h:2664 - Deleted buses stay in the send menu and in Routing, and a renamed bus keeps its old name there
- Steps: delete the Reverb Bus track: "A  Reverb Bus" is still offered, a send to it is silent. Rename a bus track: Routing still shows the old name (cut at 20 letters). A return without a name has no column in Routing at all.
- Why: `setAuxBusName` is written when a bus is made and never again; the menu and Routing list the names, not the returns.
- Fix: list the buses that have a return on a track (plus those that a send uses, marked "no return"); show `sendTargetName`. Same helper for both places.

### mixer-19 [MEDIUM] [CONFIRMED] src/Session.h:588-592 - A "Pre-FX (dry)" send becomes wet when the first plug-in is added
- Steps: a track without plug-ins, a send set to Pre-FX, then add a compressor: the send now takes the compressed sound; the menu says "Pre-fader".
- Why: with no effects `insertAtSlot` starts at index 0 and goes only past the instrument and the return, so the plug-in lands before the send. Where a send taps is worked out from its place, nothing remembers what was chosen.
- Fix: keep the choice on the send (`maxTap`, set in moveSend / addSend) and in the loop at 590 also step past sends with `maxTap` = 2.

### mixer-20 [MEDIUM] [CONFIRMED] src/Reference.h:20, 107-108 - The reference (B) ignores Dim and Mono
- Steps: Dim on, switch to Reference: it plays 20 dB louder than the dimmed mix. Mono on: the mix is mono, the reference stereo.
- Why: the reference plays through its own device callback; `MonitorPlugin::dimGain` / `mono` act only on the mix.
- Fix: multiply the gain at 108 by `MonitorPlugin::dimGain.load()`, call `sendChangeMessage` from Dim or let the 20 Hz timer do it (it does). Mono: wrap the source in a small AudioSource that sums when `MonitorPlugin::mono` is on.

### mixer-21 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:1830-1836, src/Loudness.h:110-117 - Integrated, Range, True peak and Time on the master strip run on for ever and have no reset there
- Steps: play a verse, stop, play the chorus, solo a track for a while. "Integrated" is the average of all of it since the project was opened.
- Why: `reset()` is called when a project opens and by MasterDash. "Follow play" works only while the big meter window or a phone is looking (Dash.h:87-107). The strip has no Reset, and does not say where it is.
- Fix: a click on the LUFS numbers = menu "Reset measurement"; run the follow-play rule from the master strip's timer as well when MasterDash has no watcher.

### mixer-22 [MEDIUM] [CONFIRMED] src/ChannelRack.h:195-238, 285 - Step Rack: with many channels the rows run over the detail panel and cannot be scrolled
- Steps: 14 channels in a 700 px high arrange. The last rows are drawn over "Selected channel" and its knobs or fall below the window.
- Why: `rackArea` is capped, but all rows are painted and hit-tested at `gridTop + row * 44`; there is no Viewport and no clip.
- Fix: a scroll offset (wheel) in `rowY`, painting and hits clipped to `rackArea`.

## GAP

### mixer-23 [GAP] [CONFIRMED] tracktion_AuxSendNode.cpp:20-45, src/Project.h:1289 - Solo on a reverb / delay bus gives silence
- Steps: solo the Reverb Bus to hear only the reverb. Nothing.
- Why: the sending tracks are not audible then, and their sends are cut with them (`shouldTrackBeAudible` and `shouldTrackContentsBeProcessed` are both false). He knows from Logic that a soloed aux is heard with what feeds it.
- Fix: while a track with an AuxReturn is soloed, let the send's gain function count a send to that bus as open even when its track is silenced by solo only (not when it is muted). Needs `callInputWhileMuted` for those tracks.

### mixer-24 [GAP] [CONFIRMED] src/SmartInspector.h:110-137 - No value can be typed in the inspector
- Why: the old inspector typed on Cmd-click (Inspector.h:125, 139); the new one has no such way: Gain, Transpose, Fine tune, Delay, Fades, Volume, Pan only by drag, + and -. "Fade in 350 ms" is 70 clicks.
- Fix: a click on the number opens `UI::askValue` with `UI::parseValueEdit (text, get(), min, max)` (together with mixer-2).

### mixer-25 [GAP] [CONFIRMED] src/ChannelStrip.h:2095, 1239-1267 - In the mixer the pan can neither be read nor typed
- Why: `cPanLcd` is emptied in `layoutConsole` and never placed, so `askPanValue` cannot be reached. The value shows only in the bubble while the knob turns.
- Fix: show `panText()` under the knob, set `cPanLcd` to it; add "Type a value..." to `showPanMenu`.

### mixer-26 [GAP] [CONFIRMED] src/ChannelStrip.h:309-311, Arrange.h:931-933, Main.cpp:15635-15636 - Mute, solo, arm and fader ignore the selection
- Steps: select six tracks, press M on one of them, or the M key: one track is muted. The action list calls the key "for selected tracks" (Main.cpp:16290). In the mixer Cmd / Shift-click selects nothing extra (Panels.h:242).
- Fix: when the track is in `project.getSelection()`, set all selected tracks to the clicked one's new state; in MixerView use the arrange's click rule.

### mixer-27 [GAP] [CONFIRMED] src/Panels.h:254-258 - The mixer does not come to the selected track, and a strip has no menu and no rename
- Why: a selection only recolours the strips; nothing scrolls the Viewport. A double-click on the name does nothing, a right-click on the name only selects.
- Fix: in `changeListenerCallback` scroll the selected strip into view; double-click on `cNameRow` = rename, right-click = the track header's menu.

### mixer-28 [GAP] [CONFIRMED] src/ChannelStrip.h:2634-2645 - A send can only change its tap or be removed
- Why: no on / off, no other destination, no "go to the bus", no copy. The strip draws a switched-off send in grey (762), but nothing in the visible UI can switch it. The inspector's send rows, which could, are off (`chainCards = false`).
- Fix: add "On" (ticked), "Send to" (the bus list, sets `busNumber`), "Show the bus" (`project.selectTrack`), "Type the level...".

### mixer-29 [GAP] [CONFIRMED] src/PerformanceView.h:55-81 - Performance leaves out folder buses and the master
- Steps: the heaviest plug-ins sit on a bus and the master: the table does not show them, and "waits for" is worked out without the buses' delay.
- Fix: go through `te::getAllTracks` (audio and submix folders) and add a "Master" row from `getMasterPluginList()`.

## LOW

### mixer-30 [LOW] [CONFIRMED] src/ChannelStrip.h:1049-1053, 1856 - The master's "L ... R ..." peaks are always the same number
- Why: `peakText (int)` ignores the channel and prints `getPeakDb()`, the louder of the two. Fix: give LevelMeter `getPeakDb (int ch)` and use it.

### mixer-31 [LOW] [CONFIRMED] src/ChannelStrip.h:1337, 1376, SmartInspector.h:159, Routing.h:201, Inspector.h:596-599 - "-inf" on a send, and on the inspector's Volume, is really -60 dB
- Why: the values are clamped to -60, and `dbToString` prints -60 as "-inf"; typing "-inf = off" gives -60 as well. Fix: at the lower end call `setGainDb (-100.0f)` / `setVolumeDb (-100.0f)`; lower limit -100 for the typed send.

### mixer-32 [LOW] [CONFIRMED] src/ChannelStrip.h:1311-1328 - A double-click on the send knob does not open the box to type the level
- Why: the comment promises it; the second click falls through to the drag branch, because the box needs `getNumberOfClicks() == 1`. Fix: `== 2` inside the knob area opens the same box.

### mixer-33 [LOW] [CONFIRMED] src/Routing.h:178-210, 247 - Routing: a right-click deletes a send, and new sends ignore the settings
- Why: `mouseDown` does not look at `isPopupMenu`, and the release without a drag removes. `addSend` always makes -12 dB post-fader, not Settings > Mixing > Sends. Fix: right-click = the strip's send menu; one shared `addSend`.

### mixer-34 [LOW] [CONFIRMED] src/Session.h:606, 627 - Undo of a plug-in move leaves the new slot number
- Steps: A, B, C in slots 1-3, move A to slot 5, Undo: the order is right, but they stand in slots 5, 6, 7 with four empty ones above. Why: `maxSlot` is written with a null undo manager. Fix: pass `&edit.getUndoManager()` in both places.

### mixer-35 [LOW] [CONFIRMED] src/TrackManager.h:133, 187, 204 - Track Manager: Output changes one row only, and an error stays for ever
- Why: the foot line says "on a selected row, every selected row", but `showOutputMenu` gets one track. `lastError` is never cleared, so one failed freeze hides the help until the window is closed. Input can be read but not chosen. Fix: loop over the selected rows; clear `lastError` at the start of clickCell / clickHead.

### mixer-36 [LOW] [CONFIRMED] src/ChannelRack.h:242, 366, 70-76 - Step Rack promises what it does not do
- Why: "Drag a sample here": the class has no drop target. "+ Sample or plugin" opens only a sample chooser. Many patterns push "+ New pattern", Clone and the length box off the row. A pattern's rename (536), new and cloned patterns have no undo. Fix: add FileDragAndDropTarget calling `addRackChannel`, name the button "+ Sample", wrap or scroll the chips.

### mixer-37 [LOW] [CONFIRMED] src/ChannelStrip.h:2613-2619, src/ChainClipboard.h:108-116, 182 - A pre-fader send reads (and is pasted) as Pre-FX while the inserts are bypassed; pasted sends come in reverse order
- Why: the tap counts only plug-ins that are on. "Bypass all", then Copy routing, pastes it before the inserts. Each send of a paste goes in at the same index. Fix: do not look at `isEnabled()` (or the stored tap of mixer-19); paste each tap's sends last to first.

### mixer-38 [LOW] [CONFIRMED] src/Panels.h:59-60, 105-112 - The folder strip under the inspector shows 6 plug-ins at most, and sends as "plug-ins"
- Why: the 7th and later cannot be opened there; `inserts()` leaves out only the fader and meter, so an Aux Send stands in the list and a click opens its engine window. Fix: use `TrackHelpers::fxSlots`; simply show the ChannelStrip there, which has handled folder buses since 293.

### mixer-39 [LOW] [CONFIRMED] src/ChannelStrip.h:2065, 2155-2192 - Plug-ins after slot 16 and sends that do not fit are not shown
- Why: `consoleRows` stops at 16 / 12 rows, and rows without room get no height; there is no scroll and no sign that more exist. Under the inspector the sends go first. Fix: no upper limit in the count, the wheel scrolls the slot area, "+3 more" on the last row.

### mixer-40 [LOW] [CONFIRMED] src/ViewPanels.h:31-52, 60, 134 - Quick Controls is old after a plug-in is added or removed, and says "No track selected" for a bus or the master
- Why: `refresh` runs only when the selection changes; `selectedAudioTrack()` is null for folders. Fix: listen to the plug-in list, or compare it on a slow timer; use `volumeOf` for folder buses.

### mixer-41 [LOW] [CONFIRMED] src/ChannelStrip.h:404, Dash.h:44 - Two loudness targets that do not know each other
- Steps: the strip's target -9, the big meter window still judges against its own preset (-14). Why: `loud.target` and `dash.preset` are separate. Fix: one setting for both.

### mixer-42 [LOW] [CONFIRMED] src/Reference.h:35-38, ChannelStrip.h:1519 - A reference file that cannot be read is ignored without a word
- Fix: when `load` returns false show "Cannot read <name>". The reference is also one for all projects (Settings), not saved with the song.

### mixer-43 [LOW] [CONFIRMED] src/ViewPanels.h:151, 227 - Removing the last toolbar button brings all default buttons back at the next start
- Why: an empty list is saved as "", which `load` reads as "nothing saved". Fix: test `containsKey ("toolbarItems")`.

### mixer-44 [LOW] [CONFIRMED] src/ChannelStrip.h:289-290, 2095 - Texts that never show
- Why: `dbLabel` lets no mouse through, so its tooltip ("Click: type the level") cannot appear, and in the mixer it is hidden. The delay-compensation box (`cDlyBox`) has no place, yet it is worked out every second for every strip. Fix: return the level text from `ChannelStrip::getTooltip` over `cLevelLcd` / `dbLabel`; show the box or drop the work.

# Part 2 - inventory

## Channel strip (mixer, and under the inspector)
| Element | What it does | Verdict |
|---|---|---|
| Fader drag | level, one undo step, follows undo / automation at 8 Hz | ok |
| Fader double-click, Option-click | 0 dB | ok |
| Fader wheel | moves the level | mixer-1 |
| Fader mouse table (fine, zero, nothing) | as chosen | ok (fine is not reset on a cancelled drag: not proved) |
| dB box, click left half | type the level | ok |
| Peak box, double-click | resets the peak | ok |
| Pan drag, Option / double-click | pan, centre | ok |
| Pan wheel | moves the pan | mixer-1 |
| Pan read-out / typing | not there | mixer-25 |
| Pan menu: Balance, Stereo pan, Dual pan | pan mode, undoable, saved | ok |
| Pan menu: Right channel pan | typed -100..100 | ok |
| Pan menu: Width, Width back | typed, reset | ok |
| M | mute | ok, selection: mixer-26 |
| S | solo, Option = solo safe | ok, mixer-6, mixer-12, mixer-23, mixer-26 |
| R | arm, Cmd = record safe | mixer-7 |
| I | monitoring on / auto (of the device, so for every track on that input) | ok, engine limit |
| Phase | polarity, undoable | ok |
| Input box | picks the input | mixer-16 |
| Output button and menu | master / track, no circles | ok (no hardware outputs offered) |
| Automation mode | read / touch / latch / write | ok |
| Group box | A-H | mixer-9, 11, 12, 13 |
| Comment | text on the track (tall windows only) | mixer-9 |
| Bypass all | all effects off, back only the same ones | ok |
| Instrument row | open / menu | ok |
| Insert slot, empty click | plug-in search for that slot | mixer-15 for a used slot |
| Insert slot click | opens | ok |
| Insert slot Shift-click | bypass | ok |
| Insert slot Option-click | delete, window closed first | ok |
| Insert slot drag / Cmd-drag | move / copy | mixer-15, mixer-34 |
| Slot menu: Open, Generic controls, Reload | as named | ok |
| Slot menu: Bypass, Remove | as named | ok |
| Slot menu: Side Chain | source track; folder buses not offered | ok |
| Slot menu: Move to slot | 1-16 | mixer-15 |
| Slots beyond 16 | - | mixer-39 |
| Send slot, empty | menu: buses, Send to track, new buses | mixer-5, mixer-18 |
| Send to its own bus | the engine drops a loop: silent, no crash | ok |
| Send knob drag, Option-click | level, 0 dB | mixer-31 |
| Send knob double-click | nothing | mixer-32 |
| Send name, right half click | type the level | mixer-31 |
| Send name, left half drag | level | ok |
| Send menu: Post / Pre-fader / Pre-FX / Remove | tap | mixer-19, 28, 37 |
| Meter right-click: Peak, RMS, Reset peak | per track, saved | mixer-9 |
| Name row | shows the name, selects | mixer-27 |
| Tooltips | slots | mixer-44 |

## Mixer window
| Element | What it does | Verdict |
|---|---|---|
| Horizontal scroll | bar ok, wheel over a control | mixer-1 |
| Row names on the left | line up with the strips | ok |
| Folder bus strips | full strip | mixer-3, 6, 13 |
| Plain (VCA) folder | no strip; its level only under the inspector | not proved whether wanted |
| Selected strip | lit | mixer-27 |
| Strips after add / delete / move / hide | rebuilt, others kept | ok |
| Own window | moves the mixer, back on close, size kept | ok |

## Master strip
| Element | What it does | Verdict |
|---|---|---|
| Fader, dB label, pan, pan menu | as on a track | mixer-1 |
| M | mute through the fader | mixer-10 |
| Mono, Phase, Dim | heard only, not rendered | ok, reference: mixer-20 |
| Stream | opens the stream window, lit while on | mixer-4 |
| Slots, FX button, Bypass all | as on a track | mixer-15 |
| "1 / 2 Out" | text only | ok |
| Target box | goal for the colours | mixer-41 |
| LUFS numbers, bars, true peak, range, time | read-outs | mixer-4, mixer-21 |
| Spectrum, phase scope | read-outs | mixer-4 |
| Double-click spectrum / LUFS | big meters | ok |
| L / R peak text | - | mixer-30 |
| AB, Mix, Reference | switches; no file = chooser | mixer-20 |
| Level match | on / off | mixer-4 |
| Ref menu: Choose, Remove | file | mixer-42 |
| Click = select the master | outline, Quick FX goes there | ok |

## Folder strip (under the inspector)
| Element | What it does | Verdict |
|---|---|---|
| Fader with number box | level, undo step | mixer-1 |
| Pan | off for a VCA folder | mixer-1 |
| M, S | the folder | ok |
| Slots: click, menu Bypass / Remove, + insert | up to 6 | mixer-38 |

## Inspector: track, bus, master
| Element | What it does | Verdict |
|---|---|---|
| M, S chips | mute, solo (Option = solo safe not here) | ok |
| R chip | arm | mixer-8 |
| Phase, Auto chips | polarity, automation lane | ok |
| Volume, Pan sliders | - | mixer-2, 24, 31 |
| Double-click a value | default | ok |
| Group | menu | mixer-9 |
| Input monitoring Auto / On / Off | of the device | ok |
| Instrument, Output, Tempo, Signature, Length, Tracks rows | text | ok |
| A folder bus selected | an empty "Track" section; its values are in the strip | ok |
| Open Auto FX, Freeze, Bounce Track, From / Save as Template | commands on the track; "Freeze" also says Freeze when frozen | ok |
| Wheel | scrolls the inspector | ok |

## Inspector: clip
| Element | What it does | Verdict |
|---|---|---|
| Mute, Loop, Reverse chips | all selected clips | ok |
| Gain slider | - | mixer-2 |
| Q-Strength slider | same slider | mixer-2 |
| Transpose, Fine tune, Delay, Velocity: drag, -, + | all selected clips | mixer-24 |
| Fade in / out and curves | clamped to the clip | mixer-24 |
| Channels, Follow, Quantize | choice | ok |
| Loudness, peak | measured in the background | ok |
| Read tempo & key | reads on the window's thread (short stop) | not proved how long |
| File, Format, Notes, Range, Velocity, Chords rows | text | ok |
| Buttons (Auto FX, Stem Split, Chords, Tempo, Bounce, Comp, Editor, Piano Roll, To Chord Track, Properties) | select the clip, run the command | ok up to the command |
| Chain and send rows of the inspector | switched off (`chainCards`) | not shown |
| Old region inspector (own rows, typing) | hidden | not shown |

## Routing window
| Element | What it does | Verdict |
|---|---|---|
| Window, list of tracks / buses | follows changes | mixer-14, mixer-18 |
| Output cell | menu, no circles | ok |
| Empty cell click | adds a send | mixer-33 |
| Send cell click | removes it | right-click too: mixer-33 |
| Send cell drag | level | mixer-31 |
| "return" cell | nothing | ok |

## Track Manager
| Element | What it does | Verdict |
|---|---|---|
| Filter, All / Audio / Instrument / Bus | list | ok |
| Name click, Cmd, Shift, double-click (rename) | selection, rename, Esc keeps | ok |
| Arrange, Mixer, On | undoable | ok |
| M, S cells and heads | - | mixer-17 |
| R cell and head | record safe kept | mixer-7 |
| Freeze cell and head | freezes, error in the foot | mixer-35 |
| Input | text | mixer-35 |
| Output menu | one row | mixer-35 |
| Plug-ins, Latency | text | ok |

## Step Rack
| Element | What it does | Verdict |
|---|---|---|
| Pattern chips: click, right-click rename | select, rename | mixer-36 |
| + New pattern, Clone, steps box, Swing | as named | mixer-36 |
| Send to Arrange | clips at the bar | ok |
| Steps: click, drag, Shift = ghost | undoable | ok |
| Lamp, name (preview), channel menu | mute, select, five actions | ok |
| Previous / next / Replace sample | folder order | ok |
| Attack, Sustain, Speed, Mix, Per hit, Clip guard | transient shaper | ok |
| + Sample or plugin, drop hint | - | mixer-36 |
| Many channels | - | mixer-22 |

## Other panels
| Element | What it does | Verdict |
|---|---|---|
| Quick Controls: Volume, Pan, plug-in box, Open, 12 knobs | first 12 parameters | mixer-40 |
| Toolbar: buttons, right-click Remove / Customize / Reset | as named | mixer-43 |
| Toolbar with too many buttons | the last ones get no room | ok, small |
| Customize: Up, Down, Remove, Separator, search, Add, double-click | at once on the bar | ok |
| Performance: tiles, table | 4 times a second | mixer-29 |
| Master meters (Dash): numbers, radar, levels, field, presets, Reset, Follow | - | mixer-4, mixer-41 |
| Spectrum window: Esc, double-click close | - | mixer-4 |
| Glass window, dialog, check, segment, capsule | Esc / close, disabled state | ok |
| Track menu: Copy / Paste plug-ins (replace, add) | one undo step, new IDs | ok |
| Track menu: Copy / Paste routing | one undo step | mixer-37 |

Not looked at: how it looks and feels on the Mac, the settings pages themselves, the plug-in search window, the Stream window's own page, the drawing of the hidden inspector parts, the inside of the commands the inspector's buttons start.
