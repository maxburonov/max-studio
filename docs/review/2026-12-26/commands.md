# Test "commands" - menu bar, all commands, control bar, Action List, shortcuts, mouse actions, FaderPort, Komplete Kontrol, Big Clock

Method: read in the source and followed to the end; nothing was built or run on a Mac. CONFIRMED = proved by the lines named. PLAUSIBLE = the code path is proved, one step depends on macOS / the device.
Read in full: `namespace Cmd`, `buildExtras`, `getCommandInfo`, `perform`, all menus, TopBar.h, ActionList.h, ShortcutSheet.h, MouseActions.h, QuickActions.h, ControlSurface.h, KompleteKontrol.h, MacKeys.h / .mm, BigClock.h, RegionTools.h, and the handlers they call as far as named below. Default keys were compared by a script: no two of the fixed commands share a default key.

# Part 1 - findings

### commands-1 [HIGH] [CONFIRMED] src/PianoRoll.h:460 - Cmd+X / Cmd+C / Cmd+V in the piano roll act on the whole clip in the arrange, not on the notes
- Steps: double-click a MIDI clip, select notes, press Cmd+X. The clip itself disappears from the arrange. Cmd+C, Cmd+V: a second copy of the whole clip lands at the playhead, on top of the one being edited.
- Why: `PianoRoll::keyPressed` handles Delete, Cmd+A, Cmd+D, Q and arrows, but has no C, X or V (no other note copy exists in PianoRoll.h). It returns false, so the key goes up to the main window's key map: `Cmd::cut` -> `cutSelection()` (Main.cpp:12298) -> `deleteClipsRippling` on the selected clip, which is the one just double-clicked. With ripple on, the clips after it move too.
- Fix: in `PianoRoll::keyPressed` add C / X / V with Cmd. Copy: keep pitch, start beat minus the earliest start, length, velocity, colour of `selected` in a static vector. Cut: copy, then the Delete branch. Paste: `um.beginNewTransaction ("Paste notes")`, add at the playhead's beat in the clip, select the new notes. Return true in all three even with nothing selected, so the arrange never gets them.

### commands-2 [HIGH] [CONFIRMED] src/Main.cpp:15651 (`Cmd::deleteItems`), src/Panels.h:242 - Delete / Cmd+X in the Mixer deletes clips that are hidden behind it
- Steps: click a clip, open the Mixer (F3), click a strip, press Delete or Backspace. Nothing changes in the mixer; the clip in the covered arrange is gone.
- Why: a click on a strip is `project.selectTrack (tr)`, which does not touch the SelectionManager (Project.h:127), so the clips stay selected. `Cmd::deleteItems` and `Cmd::cut` have no check of what is on screen. For the same reason Cmd+C after clicking a strip copies the old clips, not that track. The mixer in its own window has the same key map (Main.cpp:16512); so do the tool windows given `commands.getKeyMappings()`, for a key their content does not use.
- Fix: Panels.h:242: `[this] (te::Track* tr) { if (tr != nullptr) project.getSelection().selectOnly (tr); project.selectTrack (tr); }`. In `perform`, for `deleteItems` and `cut`: `if (mixerCovers() || (mixerOwnWindow != nullptr && mixerOwnWindow->isActiveWindow())) { setStatus ("The clips are behind the Mixer - close it to delete clips"); break; }`.

### commands-3 [HIGH] [CONFIRMED] src/Main.cpp:15404-15418 - Paste Time pastes the wrong part of the song the second time
- Steps: locators on the chorus (60-80 s), Copy Time. Playhead at 20 s, Paste Time: right. Paste Time again: another part of the song goes in, on every track.
- Why: Copy Time keeps only the range (`copiedTime = r`), not the content. The first paste pushes everything after the playhead right by 20 s, so the chorus is now at 80-100 s, while `copiedTime` still says 60-80 s. The same after Cut Section, Insert Silence, moved clips, or in another project: `copiedTime` is written nowhere else and is not cleared in `onEditAboutToChange`.
- Fix: take `at` before the call; after `pasteTimeRange` set `copiedTime = { at, at + copiedTime.getLength() };` (the fresh copy always holds exactly that content). In `sectionEdit` and `project.onEditAboutToChange`: `copiedTime = {};`. Real fix later: copy the content.

### commands-4 [HIGH] [CONFIRMED] src/Main.cpp:14856-14863, 537 - After an update a shortcut or toolbar button given to an Action List action can run a different action
- Steps: give a key to "Copy Plug-ins (FX Chain)" in a version of 12 December, update to today's. The key now runs "End to the Next Clip", which changes the length of the selected clips.
- Why: these actions have the id `extraBase + position in the list`, and new ones were added in the middle (a324da4, 31c0d15, b25944e). Comparing commit 1efb921 with HEAD by script: every action from position 54 on has moved, e.g. "Add to Render Queue" -> "Rebuild Song...", "Paste Plug-ins (Replace)" -> "Fill Between Locators", "Paste Plug-ins (Add After)" -> "Crop Outside Locators". The key map (`keyMappings`), the place-only keys (`contextKeys`) and the toolbar (`toolbarItems`) all store the number. The fixed `Cmd` list only grew at its end, so its ids are safe.
- Fix: the key map's XML already holds the name (`description`; for these actions JUCE writes the short name). Before `restoreFromXml` at line 537 and in `importKeyMap`: for each child with id >= extraBase and < macroBase, find the extra whose `name == description` and write its id into `commandId`; no match = remove the child. For `contextKeys` and `toolbarItems` save the name for ids >= extraBase and look it up when loading. Until then add new actions only at the end.

### commands-5 [MEDIUM] [CONFIRMED] src/Main.cpp:15625 - FaderPort Prev / Next (and Up / Down) skip buses, folders and empty tracks while a clip is selected
- Steps: click a clip on a vocal track, press Next on the FaderPort to reach the bus below. The selection goes to a clip on some later track, and the motor fader is now on that track. Buses and folders cannot be reached.
- Why: the driver runs `Cmd::nextTrack`; with clips selected `perform` calls `FinderSel::stepClips`, whose `neighbour` (Arrange.h:204) looks for the next track *with clips*. A click on a mixer strip does not clear the clip selection (commands-2), so stepping starts from the old clip, not from the strip.
- Fix: in `faderPort->action` handle the two first: `if (what == "prevTrack" || what == "nextTrack") { if (auto* t = FinderSel::stepTracks (project, arrange.view, what == "nextTrack" ? 1 : -1, false)) arrange.scrollToTrack (t); return; }`. The keyboard may keep the clip walk.

### commands-6 [MEDIUM] [CONFIRMED] src/ControlSurface.h:241, 173, 249 - On a folder bus the FaderPort's fader, pan, Mute, Solo and Bypass do nothing
- Steps: select a folder bus (his stems), move the FaderPort's fader or press Mute. Nothing happens; the motor stays where the last track left it.
- Why: everything uses `project.selectedAudioTrack()`, a cast to AudioTrack, null for a FolderTrack. The Komplete Kontrol driver handles folders (`volOf`, `levelDb`, `changeVolume`). With the master strip selected the fader also stays on the last track until the Master button is pressed.
- Fix: a `te::Track* t = project.selectedTrack.get()` for mute / solo / bypass and their LEDs; `faderTarget()`: when `project.masterSelected` the master volume, for a FolderTrack `ft->getVolumePlugin()`; for a folder with only a VCA use `TrackHelpers::folderSliderPos / setFolderSliderPos`.

### commands-7 [MEDIUM] [PLAUSIBLE] src/Main.cpp:489, ControlSurface.h:100 - A FaderPort unplugged and plugged in again stays dead until Settings > Controllers > Reconnect
- Steps: with Max Studio open pull the USB cable (or a hub sleeps), plug it in again.
- Why: the reconnect runs only when `! faderPort->isConnected()`, and `isConnected()` is `input != nullptr`. Nothing resets `input` when the device goes, so it stays "connected". The Komplete Kontrol driver has the same guard (`! kk->hasPort()`, and its own scan only when `input == nullptr`). Not proved without the device: that macOS does not revive the old connection.
- Fix: in `onDevicesChanged`, compare by identifier: keep `inInfo.identifier` in the driver; if it is not in `MidiInput::getAvailableDevices()` call `close()`; if it is there and was missing before, `reconnect()`. The same for the Komplete Kontrol.

### commands-8 [MEDIUM] [CONFIRMED] src/Main.cpp:15588, 15635, Arrange.h:1673 - With several tracks selected, M, S, Shift+Delete and "Delete track" work on one track only
- Steps: Shift-click five track headers, press M: one is muted. Shift+Delete: one is deleted. The header menu's "Delete track" also deletes only the clicked one, although colour, group and "Paste plug-ins" work on the whole selection.
- Why: all of them use `project.selectedTrack` / `track`; the selected tracks are in `project.getSelection().getItemsOfType<te::Track>()`. Second effect: with the master strip selected `selectedTrack` still holds the last track, so M, S and Shift+Delete hit a track that is not the lit strip.
- Fix: a helper `Array<te::Track::Ptr> chosenTracks()`: the selected tracks if `selectedTrack` is one of them, else `selectedTrack`; empty when `project.masterSelected`. Mute / solo: `const bool on = ! first->isMuted (false)`, the same value for all, one `beginNewTransaction`. Delete: one transaction "Delete tracks", skip a track whose parent folder is also deleted. Use it in the header menu too, with "Delete 5 tracks" as its text.

### commands-9 [MEDIUM] [CONFIRMED] src/Main.cpp:15740 - "Select All Following" only ever takes one track
- Steps: playhead at the second verse, Option+Shift+F, to move the rest of the song. Only the selected track's clips are taken; moving them breaks the song's timing against the other tracks.
- Why: "all tracks when none is selected" cannot happen: `ensureTrackSelected()` (Main.cpp:16732) selects a track again twice a second. The same-track version exists as its own command ("Select Following on the Same Track").
- Fix: drop the `selectedTrack` condition; description "Every clip from the playhead on, on every track"; `setStatus` with the count.

### commands-10 [MEDIUM] [CONFIRMED] src/Main.cpp:15175 - Record has no key that works
- Steps: press `*` on the number pad, or Shift+8. Nothing is recorded, although menu and shortcut sheet show `*`.
- Why: the default is `KeyPress ('*', no modifiers)`. JUCE turns the number pad's `*` into `KeyPress::numberPadMultiply` (juce_NSViewComponentPeer_mac.mm:1450-1463), another key code, and Shift+8 arrives with the Shift modifier; `KeyPress::operator==` needs equal modifiers and key code. A key he assigned himself works. A comment in TopBar.h says "R key", but R is assigned to nothing.
- Fix: `info.addDefaultKeypress (K::numberPadMultiply, 0); info.addDefaultKeypress ('*', sh); info.addDefaultKeypress ('r', 0);` instead of the present one.

### commands-11 [MEDIUM] [CONFIRMED] src/Tools.h:71, 112 - Mix snapshots leave out the folder buses, and Recall reports success for an empty slot
- Steps: store snapshot 1, pull the DRUMS folder down 4 dB, recall 1. The folder stays at -4 dB; its mute, solo and plug-in switches are not restored either. From the Action List, "Recall Mix Snapshot 3" with nothing stored says "Mix snapshot 3 recalled".
- Why: both loops go over `te::getAudioTracks`, which has no folder tracks. The extra (Main.cpp:14944) ignores the bool that `recallSnapshot` returns. Send levels are not stored at all. Storing over a used slot asks nothing and cannot be undone.
- Fix: loop over `te::getAllTracks`, for a FolderTrack store `TrackHelpers::folderSliderPos` and the pan of its volume plug-in; store `AuxSendPlugin` gains by plug-in id. In the extra: `setStatus (Tools::recallSnapshot (...) ? "... recalled" : "Mix snapshot N is empty: store it first")`.

### commands-12 [MEDIUM] [CONFIRMED] src/TopBar.h:22-33, 536, 543 - Changing the tempo in the display while playing writes a row of tempo points into the song
- Steps: global tracks open with Tempo shown (the default), play, drag the tempo in the display for three seconds. The tempo track has a new point on nearly every beat, each with another value.
- Why: with `trackShown` every `TempoEdit::set` asks `target()`, which takes the beat the playhead is on *now* and inserts a point there. `mouseDrag` calls it for every mouse move, and the playhead moves on. The same rule gives: Tap Tempo while playing changes the tempo only from the place where the playhead is 1.6 s after the last tap; a double-click on the tempo and a click elsewhere, nothing typed, commits and leaves a point (`onFocusLost = commit`). With Tempo hidden but several tempos in the song, a drag over a tempo change alters both parts.
- Fix: in `mouseDown` keep the point: `dragTempo = nullptr`; at the first `mouseDrag` `dragTempo = TempoEdit::target (e)` and then `TempoEdit::setBpm (e, *dragTempo, bpm)`. In the text commit return when the text equals the one put in. Tap: take the target beat at the first tap.

### commands-13 [MEDIUM] [CONFIRMED] src/TopBar.h:633 - A time typed as the display shows it goes to the wrong place
- Steps: the display shows 00:01:23.500. Double-click it, type 00:01:23.500, Return. The playhead goes to 1 second.
- Why: minutes = text before the first ":", seconds = `getDoubleValue()` of the rest: "00" and "01:23.500" -> 0 and 1. Only m:ss works. For bars the third and fourth field (29.3.2.1) are ignored.
- Fix: split at ":" and add up: `double s = 0; for (auto& p : StringArray::fromTokens (t, ":", {})) s = s * 60.0 + p.getDoubleValue();`. For bars add `(div - 1) * 0.25 + (tick - 1) / 960.0` beats when given.

### commands-14 [MEDIUM] [CONFIRMED] src/TopBar.h:708, 712 - The time signature menu changes the start of the song, not the signature shown
- Steps: a song that goes from 4/4 to 6/8. Put the playhead in the 6/8 part: the display says 6/8, its menu says "Time signature (4/4)", and choosing 3/4 changes the 4/4 at bar 1.
- Why: the cell draws `getTimeSigAt (pos)`, the menu reads and writes `getTimeSig (0)`.
- Fix: in both places `auto& sig = ts.getTimeSigAt (e.getTransport().getPosition());`, and tick the current one in the list.

### commands-15 [MEDIUM] [CONFIRMED] src/TopBar.h:1409-1455 - Pre-roll with the cycle on hides the first bars of every take
- Steps: pre-roll 1 bar, cycle bars 9-17 on, playhead at bar 11, Record. The recording starts at bar 9, but the finished clip starts at bar 11 (the rest is hidden under its left edge).
- Why: the condition leaves out punch but not the cycle. The engine starts a cycle recording at the cycle's start (tracktion_TransportControl.cpp:1495), and `finishPreRoll` then cuts every new clip that begins before `origin`. Also: when the engine refuses to record (cycle shorter than 2 s, nothing armed) the playhead stays the pre-roll's bars earlier, further back with each try.
- Fix: add `&& ! t.looping.get()` to the condition; after `t.record (false)`: `if (preRollOrigin && ! t.isRecording()) { t.setPosition (*preRollOrigin); preRollOrigin.reset(); }`.

### commands-16 [MEDIUM] [CONFIRMED] src/Main.cpp:16436, 7319 - Recall Layout can open the piano roll instead of closing the editor, and can put a MIDI clip into the song
- Steps: save a layout without an editor. Open the audio editor, recall it: the piano roll opens. Or: save a layout with the piano roll open, select an instrument track without clips, recall it: a new 1-bar MIDI clip is made.
- Why: the state asked is `pianoVisible || audioEdVisible`, the action is `Cmd::showEditors` -> `showPianoForSelection()`, which knows only `pianoVisible` and inserts a clip on an empty instrument track. For the same reason the ticked command "Editors" does not close the audio editor.
- Fix: in `recallLayout` replace that line: wanted off: `if (audioEdVisible) closeAudioEditor(); if (pianoVisible) togglePiano();`; wanted on: open only for a selected MIDI clip, never insert. In `Cmd::showEditors` first `if (audioEdVisible) { closeAudioEditor(); break; }`.

### commands-17 [MEDIUM] [CONFIRMED] src/QuickActions.h:347, Main.cpp:15359 - Deleting a macro makes the shortcuts of the macros after it run another macro
- Steps: three macros with keys; delete the first one. The second one's key now runs the third.
- Why: a macro's command id is its position (`macroBase + i`); `ms.remove (i)` moves the rest, the key map stays. The delete also asks nothing and has no way back.
- Fix: in "Delete macro", for `j = i ... last`: take the keys of `macroBase + j + 1`, `clearAllKeyPresses (macroBase + j)`, add them there; ask first with `showOkCancelBox`. Better: give each macro a number of its own saved in the XML and use it as the id.

### commands-18 [MEDIUM] [CONFIRMED] src/ActionList.h:275 - "Reset defaults" wipes the whole key map with one click, no question, no way back
- Steps: Action List, click the button next to "Import key map". All own shortcuts and all place-only shortcuts are gone and the settings are written at once.
- Why: `resetToDefaultMappings(); ContextKeys::clearAll();` directly in `onClick`; the change listener saves (Main.cpp:16673). Undo does not cover it.
- Fix: `AlertWindow::showOkCancelBox (..., "Reset all shortcuts?", "Your own shortcuts are replaced by the standard ones. Export keeps a copy.", ...)` before it.

### commands-19 [MEDIUM] [CONFIRMED] src/ControlSurface.h:178-184 - The FaderPort's Bypass button switches on plug-ins he had switched off
- Steps: a track with one plug-in bypassed on purpose. Press Bypass twice (compare). Now that plug-in is on too.
- Why: the driver has its own loop: any on -> all off, else all on. The strip's power button uses `TrackHelpers::toggleAllFx` (Session.h:511), which marks what it switched off and turns only that back on. The driver's loop also has no undo name, and it includes instruments.
- Fix: replace the block by `if (t != nullptr) TrackHelpers::toggleAllFx (t->pluginList, *edit);` and light the LED from `TrackHelpers::allFxBypassed (t->pluginList)`.

### commands-20 [LOW] [CONFIRMED] src/ControlSurface.h:291 - FaderPort Rewind / Forward miss the bar lines after a time signature change
- Steps: 4/4 to bar 9, then 6/8; Forward on the FaderPort in the 6/8 part.
- Why: `nudgeBars` counts bars as `floor (beats / numerator)` from the start of the song. The same mistake was fixed in `moveBars` and `TopBar::stepBars`, not here.
- Fix: the body of `TopBar::stepBars` with `ts.toBarsAndBeats`, once per bar.

### commands-21 [LOW] [CONFIRMED] src/Main.cpp:15221, 15239 - Chord Track and Arranger Track are ticked while the global tracks are closed
- Why: the tick is `arrange.showChords` / `arrange.showArranger`; the command and the Tempo Track's tick also ask `GlobalLanes::isOpen()`. So the menu shows a tick for a lane that is not on screen, and choosing it opens the lane instead of switching it off.
- Fix: `info.setTicked (arrange.showChords && GlobalLanes::isOpen())`, the same for the Arranger.

### commands-22 [LOW] [CONFIRMED] src/Main.cpp:14679 - Z on another clip goes back to the old view instead of zooming to it
- Steps: select clip A, Z; select clip B, Z: the view from before A comes back. A second Z zooms to B.
- Why: `zoomBackStart >= 0` alone decides; it is reset nowhere else, also not by scrolling, zooming or opening another project.
- Fix: keep the range zoomed to and the view it gave; go back only when the selection's range is the same and the view is still that one, otherwise zoom.

### commands-23 [LOW] [CONFIRMED] src/Main.cpp:15282 - The default key of Tempo Match cannot be pressed
- Why: it is '7' with Shift. The Mac gives "&" as the key code for Shift+7 (JUCE's own comment in `getKeyCodeFromEvent`: "charactersIgnoringModifiers does not ignore the shift key"). Quick Help has both '/' and '?' for that reason.
- Fix: add `info.addDefaultKeypress ('&', cmdK | alt | sh | ctrlX);`, or better a key with fewer modifiers.

### commands-24 [LOW] [CONFIRMED] src/ActionList.h:380, ShortcutSheet.h:134 - Searching for a shortcut mostly finds nothing
- Why: the Action List says "Search actions or shortcuts" but compares only the symbols (`getTextDescriptionWithIcons`), so "cmd+k" finds nothing. The sheet and the Key Shortcuts window compare the text in JUCE's order (ctrl, shift, option, command): "cmd+shift+k", "opt+w" and "alt+w" find nothing. The sheet also leaves out place-only shortcuts and is not refreshed while open; in a small window its last rows are cut without a scroll bar.
- Fix: one function `matchesKeys (Array<KeyPress>, String)`: split the text at "+", map cmd / command, opt / option / alt, ctrl / control, shift to flags and compare flags and key. Use it in all three; add `ContextKeys::textFor (id)` to the sheet and a ChangeListener on the key map.

### commands-25 [LOW] [CONFIRMED] src/ActionList.h:216, PianoRoll.h:479, Main.cpp:16512 - Some place-only shortcuts never fire; Ctrl+Q in the piano roll quantizes
- Why: the listener sits on the main window, but the piano roll's own `keyPressed` is asked first, so "Piano Roll" shortcuts on Q, G, H, arrows, Delete, Cmd+A, Cmd+D are accepted and do nothing. `code == 'Q' && ! isCommandDown()` also takes Ctrl+Q (Quick Actions), Option+Q and Shift+Q. The mixer's own window gets only the app-wide key map, so "Mixer" shortcuts do not work there.
- Fix: add `contextKeys` as key listener to `piano` and `audioEd` and to `MixerWindow` as well; in the piano roll `code == 'Q' && ! mods.isAnyModifierKeyDown()`.

### commands-26 [LOW] [CONFIRMED] src/Main.cpp:12350 - After deleting or cutting a marquee its range stays behind for Play and Render
- Why: `deleteMarqueeRange` calls `v.clearMarquee()` but does not remove `maxMarqueeStart / maxMarqueeEnd` from the edit; the three other places do (Arrange.h:3022, 4599, 4862). TopBar.h:1049 (Play from marquee, when switched on) and RenderDialog.h:1030 read them.
- Fix: the two `removeProperty` calls after `v.clearMarquee()`.

### commands-27 [LOW] [CONFIRMED] src/TopBar.h:532 - A click on the display's cycle locators can switch on an empty cycle
- Why: it sets `t.looping` itself; the button and the key go through `toggleCycle()`, which first makes a range when there is none.
- Fix: `if (at (4)) { if (onToggleCycle) onToggleCycle(); }` with the callback passed on to the LCD.

### commands-28 [LOW] [CONFIRMED] src/Main.cpp:12192 - A key chosen in the display cannot be undone, and the menu does not tick the present key
- Why: `setProperty ("maxKey", k, nullptr)`. The signature lane (GlobalTracks.h:322) and Max Guide pass the undo manager.
- Fix: `beginNewTransaction ("Project key")`, pass `&um`, tick `k == top.lcd.keyName`.

### commands-29 [LOW] [CONFIRMED] src/Main.cpp:557-600, ActionList.h:410 - "Add shortcut" does not take Space, Cmd+S or Cmd+Z: they are carried out
- Why: the key monitor sees keys before the window. In any window that is not the main one, with no text field focused, it plays, saves or undoes and swallows the key. The catching window is such a window.
- Fix: a static flag `KeyCatcher::open`, set in its constructor, cleared in its destructor; the monitor starts with `if (KeyCatcher::open) return false;`.

### commands-30 [LOW] [CONFIRMED] src/Main.cpp:15351-15850 - Commands that do nothing and say nothing; names and ticks that are not right
- Nothing happens, no message, not greyed: Set Loop to Marquee Selection (no marquee), Explode Takes, Reset Take Envelopes, Mono / Stereo, Hear Only This Clip, Automation, Delete Track, Mute / Solo Track without a target; Split when a selected clip is not under the playhead. Remove Melodyne says "removed" also when no selected clip had it.
- "Close Plugin Windows" closes one window. "View buttons (Inspector, Help, Toolbar, Mixer, Editors)" in Customize shows only Inspector and Toolbar. "Auto FX" stands twice in Edit > Region and twice in the Action List (`Cmd::autoFx` and an extra).
- On / off actions without a state, so a toolbar button never lights: Dropped Loops Follow, New Tracks Start with EQ, MIDI Learn, Metronome: Only While Recording, Bypass All Plug-ins.
- Fix: a `setStatus` in each empty branch (or `setActive`); rename to "Close Plug-in Window"; "View buttons (Inspector, Toolbar)"; remove the extra; give the five an `on` function.

### commands-31 [LOW] [CONFIRMED] src/BigClock.h:80 - Tempo, signature and RECORDING in the Big Clock can be old
- Why: it is drawn again only when bars, time or isPlaying change. Stopped, a new tempo at bar 1 changes none of them.
- Fix: add bpm, signature and `isRecording()` to the compared string.

### commands-32 [LOW] [CONFIRMED] src/MouseActions.h:267 - Importing a wrong text file clears all mouse actions without a word
- Why: `importText` saves the text first and then loads it; `load()` drops lines it does not know, so nothing is left.
- Fix: count the valid lines first; none: keep the present table and say "Not a mouse actions file".

### commands-33 [LOW] [CONFIRMED] src/KompleteKontrol.h:159, 430 - Komplete Kontrol's Count-in button leaves count-in on when the recording does not start
- Why: it sets one bar and puts it back only after a recording was seen (`wasRecording`). With nothing armed that never comes; the next recording, started any other way, counts in.
- Fix: after `run ("record")`: `if (! tr.isRecording() && restoreCountIn) { edit.setCountInMode (te::Edit::CountIn::none); restoreCountIn = false; }`.

### commands-34 [GAP] [CONFIRMED] src/Main.cpp:557 - Cmd+W does not close a plug-in window or a tool window
- No handler for Cmd+W exists in `src`. Only Esc closes them. On a Mac this is the first key tried.
- Fix: in the key monitor `k.keyCode == 13 && k.cmd`: a PluginWindow -> `closeTopPluginWindow()`; another window that is not the main one -> its `closeButtonPressed()`.

### commands-35 [GAP] [CONFIRMED] src/Main.cpp:15219, Arrange.h:1321 - Tab while renaming a track moves the playhead instead of going to the next name
- `TextEditor::keyPressed` gives Tab back, it climbs to the key map and runs Tab to Transient. Naming twenty stems needs twenty double-clicks.
- Fix: in `TrackHeader::rename` a key listener on the editor: Tab / Shift+Tab = commit and `rename()` on the next / previous header.

### commands-36 [GAP] [CONFIRMED] src/Main.cpp:15265 - "New Track..." has only the Insert key, which a Mac keyboard does not have
- Fix: `info.addDefaultKeypress ('n', cmdK | alt);` (free in the default map).

### commands-37 [GAP] [CONFIRMED] src/Arrange.h:1550 - "Duplicate track" is only in the header's right-click menu
- No command: no key, not in Track, not in the Action List, not usable in a macro; one track at a time. Cmd+D with a track selected does nothing.
- Fix: `Cmd::duplicateTracks` at the end of the enum, on `chosenTracks()` (commands-8), key Cmd+Shift+D (free), in the Track menu.

### commands-38 [GAP] [PLAUSIBLE] src/Main.cpp:561-580 - A space cannot be typed into a plug-in's own text field (preset name, search)
- The monitor treats Space as play / stop in every plug-in window unless a JUCE TextEditor of ours has the focus; a plug-in's native field is not seen. Many plug-ins draw their own fields, which cannot be recognised at all.
- Fix: in MacKeys.mm pass `typing = [[[e window] firstResponder] isKindOfClass: [NSText class]]` in MacKeyEvent and leave the key alone when it is set.

### commands-39 [GAP] [CONFIRMED] src/Main.cpp:15901 - Actions that no menu shows
- With a key only: Waveform Zoom In / Out, Add Stretch Marker, Hear Only This Clip, Move Clips to Track Above / Below, Next / Previous Grid Line, Quick Actions, Open Plugin in Slot 1-10. No key and no menu: Editors, Save / Recall Layout 1-5, Spectrum Analyzer, Rebuild Song, Learn my sounds, Explode Overlapping Clips, Gain Staging: Every Audio Clip, Reload Plug-ins That Did Not Load, Max Guide (3).
- Fix: Waveform Zoom into View > Zoom, Layouts as a submenu of Window, the clip ones into Edit > Region, Reload Plug-ins into Track.

# Part 2 - inventory

"ok" = name, effect, focus, enabled state and tick follow from the code. "not proved" = started correctly, but the window or function behind it belongs to another area and was not followed here.

## Fixed commands (`Cmd::`, 169)

| command | default key | in a menu | verdict |
|---|---|---|---|
| New Project | Cmd+N | yes | ok |
| Open... | Cmd+O | yes | ok |
| Save | Cmd+S | yes | ok |
| Save As... | Shift+Cmd+S | yes | ok |
| Save New Version | Cmd+return | yes | ok |
| Save as Template... | - | yes | ok |
| New from Template... | - | yes | command ok; what opens / runs behind it: not proved |
| Render to File... | Shift+Cmd+R | yes | command ok; what opens / runs behind it: not proved |
| Back Up Now | - | yes | ok |
| About Max Studio | - | yes | command ok; what opens / runs behind it: not proved |
| Keyboard Shortcuts | Cmd+/ | yes | commands-24 |
| Scroll in Play (playhead in the middle) | Ctrl+Shift+F | yes | ok |
| Chord Pads & Keyboard... | Option+K | yes | command ok; what opens / runs behind it: not proved |
| Track Manager... | - | yes | command ok; what opens / runs behind it: not proved |
| Max AI... | Shift+Cmd+K | yes | command ok; what opens / runs behind it: not proved |
| Big Clock... | - | yes | commands-31 |
| Performance... | - | yes | command ok; what opens / runs behind it: not proved |
| Settings... | Cmd+, | yes | command ok; what opens / runs behind it: not proved |
| Play / Stop | space | yes | ok |
| Record | * | yes | commands-10, commands-15 |
| Go to Start | Cmd+home, return, home | yes | ok |
| Go to End | end, Cmd+end | yes | ok |
| Rewind One Bar | , | yes | ok |
| Forward One Bar | . | yes | ok |
| Go to Previous Marker | Option+, | yes | ok |
| Go to Next Marker | Option+. | yes | ok |
| Copy Time Between Locators | - | yes | commands-3 |
| Paste Time at Playhead | - | yes | commands-3 |
| Duplicate Time Between Locators | - | yes | ok |
| Cut Section Between Locators | Ctrl+Cmd+X | yes | commands-3 |
| Insert Silence Between Locators | Ctrl+Cmd+Z | yes | commands-3 |
| Cycle | Option+Cmd+L | yes | ok |
| Master Channel | F4 | yes | ok |
| Select Previous Clip | left | yes | ok |
| Extend Selection Left | Shift+left | yes | ok |
| Extend Selection Right | Shift+right | yes | ok |
| Move Clips to Track Above | Ctrl+Option+Cmd+up | no | commands-39 |
| Move Clips to Track Below | Ctrl+Option+Cmd+down | no | commands-39 |
| Extend Selection Up | Shift+up | yes | ok |
| Extend Selection Down | Shift+down | yes | ok |
| Select Next Clip | right | yes | ok |
| Waveform Zoom In | Option+Cmd+Shift+up | no | commands-39 |
| Waveform Zoom Out | Option+Cmd+Shift+down | no | commands-39 |
| Cycle the Selection | P | yes | ok |
| Metronome | K, Cmd+K | yes | ok |
| Tap Tempo | Option+Shift+Cmd+T | yes | commands-12 |
| Mixer in Its Own Window | - | yes | ok |
| Mixer | F3 | yes | ok |
| Media Browser | F5 | yes | command ok; what opens / runs behind it: not proved |
| Step Rack | F6 | yes | command ok; what opens / runs behind it: not proved |
| Inspector | I | yes | ok |
| Library | Y | yes | ok |
| Quick Help | Shift+/, Shift+? | yes | ok |
| Toolbar | Ctrl+T | yes | ok |
| Quick Controls | B | yes | ok |
| Editors | - | no | commands-16, commands-39 |
| Set Loop to Marquee Selection | Cmd+U | yes | commands-30 |
| Show Take Volume Envelope | - | yes | command ok; what opens / runs behind it: not proved |
| Show Take Pan Envelope | - | yes | command ok; what opens / runs behind it: not proved |
| Show Take Pitch Envelope | - | yes | command ok; what opens / runs behind it: not proved |
| Smart Tool | Option+F6 | yes | ok |
| Tab to Next Transient | tab | yes | commands-35 |
| Tab to Previous Transient | Shift+tab | yes | commands-35 |
| Chord Track | Option+Shift+C | yes | commands-21 |
| Detect Chords from Audio | - | yes | command ok; what opens / runs behind it: not proved |
| Clip Gain +1 dB | numberPad8 | yes | ok |
| Slip Contents Left | Option+left, Option+Shift+left | yes | ok |
| Slip Contents Right | Option+right, Option+Shift+right | yes | ok |
| Clip Gain -1 dB | numberPad5 | yes | ok |
| Clip Gain Reset (0 dB) | numberPad0 | yes | ok |
| Clip Pitch +1 Semitone | Cmd+numberPad8 | yes | ok |
| Clip Pitch -1 Semitone | Cmd+numberPad5 | yes | ok |
| Clip Pitch +1 Octave | Option+Cmd+numberPad8 | yes | ok |
| Clip Pitch -1 Octave | Option+Cmd+numberPad5 | yes | ok |
| Clip Pitch Reset | Cmd+numberPad0 | yes | ok |
| Automate Last Touched Parameter | F9 | yes | ok |
| Track Colour... | Option+C | yes | ok |
| Import from Project... | Shift+Cmd+I | yes | command ok; what opens / runs behind it: not proved |
| Copy (tracks or clips) | Cmd+C | yes | commands-1, commands-2 |
| Paste | Cmd+V | yes | commands-1 |
| Global Tracks | Shift+G | yes | ok |
| Arranger Track | Option+Shift+A | yes | commands-21 |
| Cut (marquee range or clips) | Cmd+X | yes | commands-1, commands-2 |
| Ripple Edit: Off / Per Track / All Tracks | Option+P | no | ok |
| Close Plugin Windows | escape | no | commands-30, commands-34 |
| Action List... | Shift+Cmd+A | yes | commands-18, commands-24 |
| Mouse Actions... | - | yes | commands-32 |
| Mono / Stereo (two clips selected: merge to stereo) | - | yes | commands-30 |
| Reset Take Envelopes | - | yes | commands-30 |
| Next Take | Shift+T | yes | ok |
| Previous Take | Ctrl+Shift+T | yes | ok |
| Explode Takes to New Tracks | - | yes | commands-30 |
| Routing Matrix... | Option+R | yes | command ok; what opens / runs behind it: not proved |
| Tempo Track | Option+G | yes | ok |
| Automation | Ctrl+A | yes | commands-30 |
| Piano Roll | F7 | yes | ok |
| Arrange | - | yes | ok |
| Quick FX... | Ctrl+F | yes | command ok; what opens / runs behind it: not proved |
| New Track... | insert | yes | commands-36 |
| New Audio Track | Option+Cmd+A | yes | ok |
| New Instrument Track | Option+Cmd+S | yes | ok |
| Delete Track | Shift+delete | yes | commands-8, commands-30 |
| Previous Track | up | yes | commands-5 |
| Next Track | down | yes | commands-5 |
| Mute Track | M | yes | commands-8, commands-30 |
| Solo Track | S | yes | commands-8, commands-30 |
| Split at Playhead | A | yes | commands-30 |
| Delete | delete, backspace | yes | commands-2 |
| Mute Item | W | yes | ok |
| Grid to Audio... | Ctrl+G | yes | command ok; what opens / runs behind it: not proved |
| Grid Line to Playhead | Ctrl+Shift+G | yes | ok |
| Hear Only This Clip | Option+W | no | commands-30, commands-39 |
| Glue Items | Cmd+J | yes | ok |
| Duplicate | Cmd+D | yes | commands-37 |
| Item Properties... | F1 | yes | command ok; what opens / runs behind it: not proved |
| Tempo Match... | Ctrl+Option+Shift+Cmd+7 | yes | commands-23 |
| Open in External Editor | Option+Shift+Cmd+E | yes | command ok; what opens / runs behind it: not proved |
| Undo | Cmd+Z | yes | ok |
| Redo | Shift+Cmd+Z | yes | ok |
| Undo History | Option+Z | yes | command ok; what opens / runs behind it: not proved |
| Select All | Cmd+A | yes | ok |
| Zoom to Project | Shift+F | yes | ok |
| Zoom to Selection | Z | yes | commands-22 |
| Unsolo All Tracks | Ctrl+Option+Cmd+S | yes | ok |
| Unmute All Tracks | Ctrl+Option+Cmd+M | yes | ok |
| Select All Following | Option+Shift+F | yes | commands-9 |
| Zoom In | H, Cmd+right | yes | ok |
| Zoom Out | G, Cmd+left | yes | ok |
| Add Stretch Marker | Shift+W | no | commands-39 |
| Zoom In Vertically | Cmd+down | yes | ok |
| Zoom Out Vertically | Cmd+up | yes | ok |
| Snap to Grid | J | yes | ok |
| Grid 1/2 | 1 | yes | ok |
| Grid 1/4 | 2 | yes | ok |
| Grid 1/8 | 3 | yes | ok |
| Grid 1/16 | 4 | yes | ok |
| Grid 1/32 | 5 | yes | ok |
| Grid 1 bar | - | yes | ok |
| Grid 1/64 | 6 | yes | ok |
| Grid 1/128 | 7 | yes | ok |
| Switch Theme | Option+Cmd+T | yes | ok |
| Insert Marker | Option+Cmd+M | yes | ok |
| Quick Actions... | Ctrl+Q | no | commands-17, commands-25, commands-39 |
| Move Cursor to Next Grid Line | =, Shift++, numberPadAdd | no | commands-39 |
| Move Cursor to Previous Grid Line | -, numberPadSubtract | no | commands-39 |
| Edit in Melodyne (ARA) | Cmd+M | yes | ok |
| Remove Melodyne from Clip | - | yes | commands-30 |
| Unlink Melodyne Copy | - | yes | ok |
| Follow the Playhead | F | yes | ok |
| Collect Media into Project Folder... | - | yes | ok |
| Export MIDI... | - | yes | ok |
| Save Track as Template... | - | yes | ok |
| Find Track... | Option+Cmd+F | yes | ok |
| Auto FX... | - | yes | commands-30; the dialog: not proved |
| Audio Quantize... | - | yes | command ok; what opens / runs behind it: not proved |
| Batch Fades... | Cmd+Shift+F | yes | command ok; what opens / runs behind it: not proved |
| Bounce in Place | Option+Cmd+B | yes | ok |
| Word Stretch | Cmd+F | yes | ok |
| Master Mono | Shift+M | yes | ok |
| Open Plugin in Slot 1 ... 10 (10 commands) | Option+1 ... 0 | no | commands-39 (works on the selected track or the master) |

## Action List extras (`buildExtras`, no default keys; all of them: commands-4)

| action | verdict |
|---|---|
| Strip Silence | action ok; the work behind it: not proved |
| Normalize Clip (peak -1 dB) | action ok; the work behind it: not proved |
| Gain Staging (RMS -18 dBFS) | action ok; the work behind it: not proved |
| Audio Quantize 100% | action ok; the work behind it: not proved |
| Audio Quantize 50% | action ok; the work behind it: not proved |
| Warp Transients to Grid | action ok; the work behind it: not proved |
| Warp to 6/8 Feel (by the beat) | action ok; the work behind it: not proved |
| Warp Transients to 1/8 Triplets | action ok; the work behind it: not proved |
| Audio Quantize to 6/8 Feel (1/8 triplets, cut) | action ok; the work behind it: not proved |
| Follow Project Tempo | action ok; the work behind it: not proved |
| Follow Project Key | action ok; the work behind it: not proved |
| Follow Chord Track | action ok; the work behind it: not proved |
| Reverse Clip | ok |
| Save FX Chain... | action ok; the work behind it: not proved |
| Freeze / Unfreeze Track | action ok; the work behind it: not proved |
| AI: Name, Icon & Colour Tracks | action ok; the work behind it: not proved |
| AI: Rename Every Audio Track | action ok; the work behind it: not proved |
| AI: What Is On This Track? | action ok; the work behind it: not proved |
| AI: Drum Beat (one per style) | action ok; the work behind it: not proved |
| AI: Chord Progression | action ok; the work behind it: not proved |
| AI: Find Song Parts | action ok; the work behind it: not proved |
| AI: Balance the Mix | action ok; the work behind it: not proved |
| AI: 808 Line | action ok; the work behind it: not proved |
| AI: Bass Line | action ok; the work behind it: not proved |
| AI: Melody | action ok; the work behind it: not proved |
| Chop Sample to Step Rack | action ok; the work behind it: not proved |
| Comp Takes... | action ok; the work behind it: not proved |
| Convert Audio to MIDI: Melody | action ok; the work behind it: not proved |
| Convert Audio to MIDI: Drums | action ok; the work behind it: not proved |
| Convert Audio to MIDI: Polyphonic | action ok; the work behind it: not proved |
| Stem Splitter... | action ok; the work behind it: not proved |
| Match to Reference... | action ok; the work behind it: not proved |
| Match to Reference: Open the Result in Melodyne (to fix by hand) | action ok; the work behind it: not proved |
| Auto FX... | commands-30 (double) |
| Gain Staging: Every Audio Clip in the Project (RMS -18 dBFS) | action ok; the work behind it: not proved; commands-39 |
| Choose External Editors... | ok |
| Tempo Detect: Set Project Tempo from Clip | action ok; the work behind it: not proved |
| Tempo Detect: Follow the Playing (tempo map) | action ok; the work behind it: not proved |
| MIDI Learn (on/off) | commands-30 (no state) |
| MIDI Controller Mappings... | action ok; the work behind it: not proved |
| Capture MIDI (keep what was just played) | action ok; the work behind it: not proved |
| Add Clip FX... | action ok; the work behind it: not proved |
| Load FX Chain... | action ok; the work behind it: not proved |
| Store Mix Snapshot 1-4 | commands-11 |
| Recall Mix Snapshot 1-4 | commands-11 |
| Restore Plugins Taken Out in Safe Mode | action ok; the work behind it: not proved |
| Open in Safe Mode... | action ok; the work behind it: not proved |
| Render Queue... | action ok; the work behind it: not proved |
| Rebuild Song... | action ok; the work behind it: not proved; commands-39 |
| Learn my sounds... | action ok; the work behind it: not proved; commands-39 |
| Learn my sounds: stop | action ok; the work behind it: not proved; commands-39 |
| Bounce in Place at Once (last settings) | action ok; the work behind it: not proved |
| Select Following on the Same Track | ok |
| Select Everything on the Same Track | ok |
| Select Inside Locators | ok |
| Select Muted Clips | ok |
| Select Overlapped Clips | ok |
| Select Same-Coloured Clips | ok |
| Select Similar Clips | ok |
| Select Equal Clips | ok |
| Deselect Outside Locators | ok |
| Invert Selection | ok |
| Deselect All | ok |
| Remove Overlaps | ok |
| Start to the Previous Clip | ok |
| End to the Next Clip | ok |
| Fill Between Locators | ok |
| Crop Outside Locators | ok |
| Move Clips to Playhead | ok |
| Move Clips to Selected Track | ok |
| Shuffle Left (close the gaps) | ok |
| Shuffle Right (close the gaps) | ok |
| Add to Render Queue | ok |
| Spectrum Analyzer (full screen) | commands-39 |
| Save Layout 1-5 | commands-39 |
| Recall Layout 1-5 | commands-16, commands-39 |
| Media Browser: Dock Right / Bottom | ok |
| Dropped Loops Follow Tempo & Key (on/off) | commands-30 (no state) |
| New Tracks Start with EQ (on/off) | commands-30 (no state) |
| Overlapping Clips: Layer (on/off) | ok |
| Explode Overlapping Clips to New Tracks | commands-39 |
| Copy Plug-ins (FX Chain) | ok |
| Paste Plug-ins (Replace) | ok |
| Paste Plug-ins (Add After) | ok |
| Copy Routing (Output and Sends) | ok |
| Paste Routing | ok |
| Copy Plug-ins and Routing | ok |
| Paste Plug-ins and Routing (Replace) | ok |
| Re-colour Tracks by Type | action ok; the work behind it: not proved |
| AI: Name the Selected Tracks | action ok; the work behind it: not proved |
| Bypass All Plug-ins on the Selected Track (on/off) | commands-30 (no state) |
| Max Guide: Analyse the Selected Track (Key and Tempo) | action ok; the work behind it: not proved; commands-39 |
| Max Guide: Set the Project's Key to the Found One | action ok; the work behind it: not proved; commands-39 |
| Max Guide: Set the Project's Tempo to the Found One | action ok; the work behind it: not proved; commands-39 |
| Reload Plug-ins That Did Not Load | commands-39 |
| Max AI: My Notes... | action ok; the work behind it: not proved |
| Max AI: Clear the Conversation | ok |
| Renders into the Project Folder (on/off) | ok |
| Metronome: Only While Recording (on/off) | commands-30 (no state) |
| Open in External Editor 2 | action ok; the editor: not proved |
| Max AI: Think with ... (3) | ok (ticked) |
| Quick Action 1 ... n | commands-17 |

## Menu bar: items that are not commands

| item | what it does | verdict |
|---|---|---|
| Max Studio > About, Settings | the two commands | ok |
| File > Startup Window | opens it | ok |
| File > Open Recent | asks to save, opens, says when it could not | ok |
| File > Clean Unused Audio | lists, asks, moves to the Trash; greyed when untitled | ok |
| File > Versions | versions beside the project, the open one ticked | ok |
| File > Add to Render Queue (song / cycle) | saves, adds; greyed when untitled | ok |
| File > Render Queue | tool window | opening ok, window not proved |
| File > Restore from backup (30 newest), Show backups folder | asks to save, restores | ok |
| File > Open in Safe Mode | file, asks to save, opens | ok |
| File > Plugin diagnostics (report, Bridge log, blocked plug-ins) | files / list | not proved |
| Edit > Select (11), Trim (5), Move (4) | the extras with their keys | ok |
| Edit > Ripple Edit (3) | ticked, value in the name | ok |
| Edit > Region > Audio quantize (100 / 75 / 50 / 25 %, sensitive) | greyed without audio | dispatch ok, work not proved |
| ... Clip gain & pitch (8), Slip (2) | numeric pad keys, all selected clips, one undo step | ok |
| ... Strip silence, Normalize, Chop, Convert to MIDI (3), Stem Splitter, Auto FX, Match, Comp takes, Tempo Detect (2), Add Clip FX, Gain staging | greyed without audio (except Add Clip FX) | dispatch ok, work not proved; Auto FX double: commands-30 |
| Track > Insert Track from Template, Show templates folder | after the selected track, undo step | ok |
| Track > Re-colour Tracks by Type | status says how many | ok |
| Track > Freeze | ticked when frozen | ok |
| Track > Capture MIDI | status says how many | ok |
| Track > AI (submenu) | - | not proved |
| Track > MIDI Learn, mappings | ticked; list with Remove | ok |
| Track > Save / Load FX chain | greyed without a track | ok |
| Track > Mix snapshots (4 + 4) | empty ones greyed | commands-11 |
| Track > Restore plugins (safe mode) | greyed when none, count in the name | ok |
| Record > Punch, Count-in (5), Pre-roll (4), Capture MIDI, Comp takes | ticked, value in the name | ok; pre-roll: commands-15 |
| View > Clicking Moves It, Return to Start, Hear Audio While Dragging | ticked settings | ok |
| View > Grid (8), Zoom (6), Theme (3) | ticked / value in the name | ok |
| View > More options > Samples (2), Channel EQ (on + choice) | ticked | ok |
| Window > Key Shortcuts | search + JUCE's editor | commands-24 |
| [48 kHz] | device rates, present one ticked; Audio settings | ok |
| Menus while a render runs | every command is refused with a message | ok |
| The arrange bar's menus (Edit, Functions, View, tool, Cmd tool, more, grid) | the same menus / settings | ok |

## Control bar (TopBar.h)

| element | what it does | verdict |
|---|---|---|
| Inspector, Toolbar | show / hide, lit when shown | ok |
| Help, Quick Controls, Mixer, Editors, Quick Actions buttons | never shown | commands-30 (name in Customize) |
| Library button | the browser | ok |
| Go to beginning | position 0 | ok |
| Rewind / Forward, held | bar lines by the tempo map, repeats | ok |
| Stop | stops and returns; stopped: to 0; a take is kept | ok |
| Play | play-from rules, waits for a render | ok |
| Play right-click: 4 play-from, Return, Customize, Apply / Save Defaults | ticked | ok; marquee: commands-26 |
| Record; right-click: Count-in (5), Pre-roll (4), Punch | | ok; commands-15 |
| Cycle button | makes a range when none | ok |
| Metronome; right-click: on, only while recording, accent, volume (5) | | ok |
| Count-in; right-click | length from Settings | ok |
| Punch, Low Latency | lit from the project | ok |
| Quick FX, Max AI, CPU meter | | ok (their windows: not proved) |
| Customize panel: 18 switches, Apply Defaults, Save as Defaults | | ok; first name: commands-30 |
| Narrow window: what is left out first | | ok |

## Display (LCD)

| element | what it does | verdict |
|---|---|---|
| Position: drawing in 3 modes, right-click menu | | ok |
| Position: double-click, typed bar / time, Escape, click elsewhere | | commands-13 |
| Tempo: drag, Shift-drag, double-click, TAP | | commands-12 |
| Signature: Grid (8) | ticked | ok |
| Signature: time signature (8) | | commands-14 |
| Signature: grooves, MPC swing, strength, swing panel, read from file / clip | | dispatch ok, Groove.h not proved |
| Key: menu (24) | | commands-28 |
| Cycle locators: click | | commands-27 |
| Status lights: click | opens Customize | ok |

## Action List

| element | what it does | verdict |
|---|---|---|
| Search, Up / Down, Return, double-click, Run | runs the action | ok; keys: commands-24 |
| Add shortcut (key window, Return) | takes the key from the other command and says so; Cmd+Q refused | commands-29 |
| Where (5 places) | | commands-25 |
| Remove shortcuts | app-wide and place-only | ok |
| New custom action | macro editor | ok |
| Import key map (xml / key lines / html / text) | counts what matched | ok; ids of extras: commands-4 |
| Export | with place-only keys | ok |
| Reset defaults | | commands-18 |

## Shortcut sheet, Big Clock

| element | what it does | verdict |
|---|---|---|
| Filter, columns, Escape | | commands-24 |
| Big Clock: click (3 modes), size of the text, state light | | ok; refresh: commands-31 |

## Mouse Actions

| element | what it does | verdict |
|---|---|---|
| List of 11 places, change counter | | ok |
| 8 modifier rows with choices, "Standard" text | saved at once | ok |
| Reset this place, Reset all, Export | | ok |
| Import | | commands-32 |
| `resolve` / `withMods`, faders and pan (`TableSlider`): fine, reset, nothing | right-click untouched | ok |

## Quick Actions and macros

| element | what it does | verdict |
|---|---|---|
| Search, arrows, Return, Escape, size corner, pages | | ok |
| Macro button: run, tooltip with the steps | steps found by name | ok; a step whose name has changed is left out silently |
| Macro right-click: Edit, Delete | | Delete: commands-17 |
| Editor: name, add, remove, up, down, search, Save, Cancel | | ok |

## FaderPort (all controls)

| element | what it does | verdict |
|---|---|---|
| Fader, touch, motor | volume of the selected track, gesture closed on the track it began on | commands-6 (folder, master strip) |
| Knob: pan, master, channel, zoom, scroll, section, marker; push | | ok; channel: commands-5, bars: commands-20 |
| Play, Stop, Record, Loop, Click | | ok |
| Rewind / Forward, held, Shift+Rewind | | commands-20 |
| Prev / Next, Shift = Undo / Redo | | commands-5 |
| Mute, Solo, Arm | | commands-6 (Arm on audio tracks: ok) |
| Mute clear, Solo clear | folders too | ok |
| Bypass | | commands-19 |
| Read, Write, Touch | Touch does the same as Write | ok |
| Pan, Link, Channel, Zoom, Scroll, Section, Marker, Master, Shift | Link = Pan; Shift+Marker = new marker | ok |
| LEDs | | ok; folder: commands-6 |
| Connecting, during a render | | commands-7; render: ok |

## Komplete Kontrol

| element | what it does | verdict |
|---|---|---|
| Play, Restart, Stop, Rec, Loop, Metro, Tempo, Undo, Redo, Clear, Quantize, Auto | | ok; Clear deletes the selected clips: commands-2 |
| Count-in | | commands-33 |
| Encoder: tracks, banks, markers, transport, loop | folders and buses are reached | ok |
| 8 volume and 8 pan knobs, selected track volume / pan / mute / solo | folders too | ok |
| Screen: names, levels, meters, colours of the buttons, plug-in instance | | ok; the protocol on the device: not proved |
| Connecting | | commands-7 |

## Keys outside the key map (MacKeys, main window)

| element | what it does | verdict |
|---|---|---|
| Space from any window, held, while a plug-in holds the mouse | one play / stop per press | ok; text in plug-ins: commands-38 |
| Cmd+S, Shift+Cmd+S, Cmd+Z, Shift+Cmd+Z from other windows | save / undo of the project | ok; commands-29 |
| Escape, Option+1 ... 0 from a plug-in window | closes / opens by slot | ok |
| F1-F12 over Melodyne | to Melodyne | ok |
| Cmd+W | nothing | commands-34 |
| Piano roll: Delete, Cmd+A, Q, H, G, Cmd+arrows, arrows, Shift+arrows, Cmd+D, Escape | the notes | ok; Q: commands-25; Cmd+X / C / V: commands-1 |
| Tool windows: Escape, project keys | | ok; Delete: commands-2 |

# Not looked at
- Nothing was run: no Mac, no FaderPort, no Komplete Kontrol. What macOS does with the menu bar's own key equivalents inside a plug-in's native view is not proved.
- Undo pressed during a recording (`Cmd::undo` calls the undo manager directly, not `Edit::undo`, which stops the recording): not followed to the end.
- The windows and jobs marked "not proved" above, and the self-test and screenshot hooks.
