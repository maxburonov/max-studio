# app-8: the hand and the keyboard (0.1.183, Linux, 2026-12-26)

Method: the 0.1.183 program on Xvfb :108 (2560x1440, openbox), mouse and keys by xdotool, both themes, windows of 1280x760, 1600x1000, 2560x1440. Beside it the same Main.cpp with a small inspector added
(`/tmp/app8/insp.cpp`, -O0): it runs any command, reads the focus, the selection, the clips, the undo list and every visible control, and gives the main window a key the way macOS does (key code in capitals; on Linux JUCE
gives small letters, so the editors' own letter keys cannot be tried with xdotool). Pictures: `/tmp/app8/p`, `/tmp/app8/t`. No Mac was used. Known things named in the task are not repeated.
"[CONFIRMED]" = run and seen here. Where the Mac may differ it is said.

## Findings

### app-8-1 [HIGH] [CONFIRMED] tracktion_AutomatableEditItem.cpp:307-327 (saveChangedParametersToState), called by Project.h:1333 and :2027 - with automation in the song, every save and every automatic copy empties Redo and adds an undo step that does nothing
- Steps: a saved project, two points on a Volume line (here: the bus folder's), Undo once (Redo is there), then touch nothing.
- Happens: 102 s later the automatic recovery copy is written: Undo list `Automation | ...` becomes `(no name) | Automation | ...`, Redo `Automation` becomes empty. The point taken back is lost.
  With Save by hand: `Automation | Automation` -> Save -> `(no name) | Automation | Automation`; the first Cmd+Z changes nothing on the screen (the picture shows both points), only the second takes the last point back. Undo, Save, Redo: nothing comes back.
  In Undo History the step is called "Change".
- Should: a save or a copy changes nothing in Undo / Redo. The fix of 24 December ("a copy emptied Redo") covers the external plug-ins only.
- Cause: flushState writes the parameters whose automated value is not the fader's value (`IDs::parameters`) with the UndoManager. As soon as that value differs from the last one written, it is an undo action of its own.
- Fix: in saveChangedParametersToState `auto um = ExternalPlugin::flushWithoutUndo ? nullptr : &edit.getUndoManager();` - or nullptr always, this is derived data. Look at the other flushPluginStateToValueTree of ours (MaxBreath::storeLearnt) for the same.
  Test: automation, Undo, flushState as in writeTo, then canRedo() must be true and the number of undo steps the same.

### app-8-2 [MEDIUM] [CONFIRMED] juce_AlertWindow.cpp:134 and every `new AlertWindow` with addTextEditor (22 calls: Main.cpp:6099, 6123, 15765, ChannelRack.h:621, 726, Arranger.h:635, GlobalTracks.h:164, 179, ChordTrack.h:674, Automation.h:610, PianoRoll.h:947-952, PluginWindow.h:971, 1104, MaxLook.h:474, MediaBrowser.h:576, 1125, AutoFxDialog.h:976, 1290) - a question with a text field opens with the keyboard on its button: what is typed goes nowhere
- Steps: Track > Find Track (Option+Cmd+F), type "Synth", Return. Or Step Rack, right-click on a pattern, Rename, type a name, Return.
- Happens: focus = the button "Find"; the field stays empty; Return searches for "" ("No track named like"). Rename Pattern: typed, Return, the name is still "Beat A"; after a click in the field it works. The same in Save as Template, Save Track as Template: Return saves under the OLD name.
- Should: the field has the cursor and its text is selected.
- Cause: AlertWindow gives its buttons focus order 1; a text field has none, so the first button is the default component. The same code runs on macOS.
- Fix: one place: in AlertWindow::addTextEditor `ed->setExplicitFocusOrder (textBoxes.size())` and the buttons from 100 on (marked "Max Studio"); setSelectAllWhenFocused is there already.

### app-8-3 [MEDIUM] [CONFIRMED] ShortcutSheet.h:19, TrackManager.h, SettingsWindow.h with Dialogs.h:31 (showToolWindow) - the windows with a filter field do not put the cursor in it, and the typed word runs as shortcuts on the song
- Steps: Cmd+/ (Keyboard Shortcuts), type "split". The same in Track Manager and Settings.
- Happens, all three: S solos the selected track, P moves the cycle (from bars 1-5 to bar 1), I closes the inspector; the field stays empty. A word with an r in it presses Record ("render", "crossfade"; not run, there is no audio input here).
- Should: as in Action List and Edit Shortcuts, where the field has the cursor.
- Cause: the tool window passes the keys it does not use to the main window's commands (as wanted), and nobody gives the field the focus: it goes to the window itself.
- Fix: in ShortcutSheet, TrackManager and SettingsWindow the same as ActionList.h:391 (parentHierarchyChanged -> callAsync -> search.grabKeyboardFocus()).

### app-8-4 [MEDIUM] [CONFIRMED here, on the Mac by hand: see below] Main.cpp:18586 (MainWindow) with juce_ComponentPeer handleFocusGain - after a name was typed and another window was used, the keyboard is dead until the next click
- Steps: double-click a track's name, type, and without Return click into another window (Big Clock, a plug-in, another program); close it / come back. Press I, M, Space.
- Happens: the name is taken, but the focus is on `MainWindow` and not on its content: I, M, Space, Cmd+Z do nothing (nothing in the status line, playhead 0, undo list unchanged). A click in the arrange cures it.
  On Linux it also comes after Esc in New Instrument Track and after Return in the level box of a strip, and at the start of the program.
- Cause: when the window gets the keyboard back JUCE looks for the component that had it. The name field is deleted by then, so the window itself takes it; the shortcuts are a listener of the content, and keys go up, never down.
  This part is the same code on macOS. There Cmd+Z may still come through the menu bar; the plain keys (Space, R, M, S, arrows) have no other way.
- Fix: in MainWindow (and in the Mixer's own window) `void focusGained (FocusChangeType) override { if (main != nullptr) main->grabKeyboardFocus(); }`.

### app-8-5 [MEDIUM] [CONFIRMED] PianoRoll.h:595-718 (keyPressed) - in the piano roll shortcuts with more modifiers do another thing: they change notes
Notes selected, focus in the piano roll, keys given as macOS gives them:
| Key | Should | Does |
|---|---|---|
| Shift+Cmd+D | Duplicate Tracks | doubles the notes (12 -> 24) |
| Opt+Shift+Cmd+Up / Down | Waveform Zoom | transposes an octave (60 -> 72) |
| Ctrl+Opt+Cmd+Up / Down | Move Clips to the Track Above / Below | transposes a semitone (60 -> 61) |
| Opt+Left / Right | Slip Contents | nudges the notes |
| Shift+Cmd+A | Action List | selects all notes, no window |
| Opt+Cmd+A | New Audio Track | selects all notes, no track |
| Shift+Delete | Delete Track | deletes the notes (harmless, say it in the list) |
- Cause: `code == 'A' && mods.isCommandDown()`, the same for D, and the arrows take every modifier. C, X, V were made exact on 26 December, these were not.
- Fix: a `cmdOnly = mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown() && ! mods.isCtrlDown()` for A and D (on macOS Ctrl is a modifier of its own); arrows: only none or Shift, everything else `return false`.

### app-8-6 [LOW] [CONFIRMED] Main.cpp:6519-6546 (BounceWindow) - Return still does nothing in the Bounce window just opened (app5-14 is half done)
- Bounce a clip on one track, Return at once: the window stays, no bounce. Focus = the dialog window, not its content, so BounceWindow::keyPressed is never asked; only the case of several tracks asks for the focus.
- Fix: parentHierarchyChanged: also when the name can be typed, `nameEd.grabKeyboardFocus()` (then onReturnKey works), else as now.

### app-8-7 [LOW] [CONFIRMED] Main.cpp:6565 (bounceDialog) - Bounce asks everything first and then says that there is nothing to bounce
- An empty track (808) or a bus folder selected, Option+Cmd+B: the window opens with "808 bounce". On the empty track Bounce then says "Select clips (or a track with clips) to bounce". For the folder the window was seen; its Bounce button was not pressed with success here, the code ends in the same line.
- Fix: the test of bounceInPlace (a ClipTrack with clips) before the window opens.

### app-8-8 [LOW] [CONFIRMED] ChannelRack.h:706 (Delete Pattern) - deleting the only pattern leaves an empty Step Rack that says nothing
- All six channels disappear from the rack, the steps box is empty, Swing, Clone and Send to Arrange stay and have nothing to work on. The channels are still in the song. Undo brings it back.
- Fix: no pattern = one line in the middle, "No pattern - + New pattern starts one", and Clone / Send to Arrange / the steps box disabled.

### app-8-9 [LOW] [CONFIRMED] commands that do nothing and say nothing (the rule of commands-30)
- Split at Playhead with no clip under the playhead (Main.cpp, Cmd::split); Add Stretch Marker with no audio clip under the mouse (:17378); Open in External Editor 2 (:16295) and Add Clip FX... (:16320) with no audio clip selected; Learn my sounds: stop with nothing running (:16355);
  an empty Quick Action; Tempo typed as "abc" or 99999: the field closes, the old tempo stays (TopBar.h:580; "93,5" is read as 93, from the code). Cmd-drag on an audio track's lane: no region, no word.
- Paste Plug-ins with nothing copied: "Pasted 0 plug-in(s) onto 1 track(s)".
- Fix: one setStatus each; the tempo: the comma as a point, a number out of range set to 20 / 300 or said.

### app-8-10 [LOW] [CONFIRMED] ViewPanels.h:166 (ToolbarRow) - the toolbar loses its last buttons without a sign
- 19 buttons as delivered. At 1280 px the last 9 are not there (from Reset Take Envelopes to Render), at 1600 px the last 6 (Zoom to Project to Render), and Smart Tool is squeezed to 49 px of the 60 its text needs.
- Fix: a ">>" button at the end with the rest as a menu, or the usual ones first.

### app-8-11 [LOW] [CONFIRMED] text cut off
- Routing window at its own size: "... right-click to remove it and m..." - the last sentence ("Click Output to route a track into another track") is never seen (Routing.h:610). Two lines, or shorter.
- Mouse Actions: "Automation line - click / ...", "Stretch marker - click / d..." in the list on the left: the column 20 px wider.
- Piano Roll at 1280x760: the button "Notes" is 10 px wide and shows only dots.
- Mouse Actions: rows without a standard say "As Standard" and beside it "Standard: as before": say what happens, or "nothing special".

### app-8-12 [LOW] [CONFIRMED] TopBar.h:715 (showTimeSigMenu) - a click on 4/4 opens the menu at the left end of the display, under the position, about 330 px from the click
- Fix: withTargetScreenArea of the cell (localAreaToGlobal (cells[2])) and not the whole display.

### app-8-13 [LOW] [CONFIRMED] at 1280x760 with the global tracks open the piano roll leaves no track in the arrange
- F7: the arrange shows the ruler, the five global lanes and 0 px of tracks. Fix: when fewer than about 60 px are left for the tracks, the global lanes are folded for as long as the editor is open.

### app-8-14 [LOW] [CONFIRMED] after Undo of a new MIDI region the inspector goes on showing it
- Cmd-drag on an instrument lane, Cmd+Z: the clip is gone, but "New MIDI Clip, 0:00.4 - 0:02.6" stays selected and in the inspector until the next click or command.
- Fix: after Undo / Redo take clips that are not on a track any more out of the selection.

### app-8-15 [LOW] [CONFIRMED] QuickFX.h (QuickFxWindow::timerCallback, setAlwaysOnTop) - a tool window opened while Quick FX is open comes up behind it
- Rebuild Song and MIDI Controller Mappings were covered by it. Fix: not always on top while a tool window of ours is the active one.

### app-8-16 [LOW] [CONFIRMED] wording
- "Rename" (Step Rack channel) beside "Rename..." (pattern); "Bounce in Place" opens a window and has no "..."; three full stops instead of the one sign: Rebuild Song..., Learn my sounds..., Add Clip FX..., Save FX Chain..., Load FX Chain..., Choose External Editors..., MIDI Controller Mappings..., Render Queue... in the Action List.
- Small letters among capitals: "Mix snapshots", "Store current mix as snapshot 1", "Gain staging: clip RMS to -18 dBFS", "Melody on the selected track", "Dropped loops follow project tempo and key".
- Cut notes says "12 note(s) copied".
- A bus folder selected: the inspector shows the headings "Track" and "Do" with nothing under them.
- Tooltips "(Ctrl+A)", "(Ctrl+F)", "(Ctrl+Q)", "(K)", "(Return)" are fixed text (Arrange.h:1166, TopBar.h:942-1023): wrong as soon as the user gives the command another key. The toolbar's own buttons ask the key map.

## The new visible things of this version
- Automation line of bus folders: opens with A, add / move / Option-click / Option-drag range / Delete / right-click menu / Read, Esc in the middle of a drag, same look as on a track: all right. Found with it: app-8-1.
- Step Rack: pattern menu and "How Long a Hit Plays" show the right ticks; Undo brings a deleted pattern back. Found: app-8-2 (Rename), app-8-8.
- Render window: Esc closes it, also from the name field; nothing cut off in either theme; the keyboard goes back to the main window. Bounce window: app-8-6, app-8-7.

## Inventory
| What | How | Result |
|---|---|---|
| 301 of 307 commands (not New, Open, Save As, Save New Version, Record, New from Template), nothing selected | run one by one, state before / after | silent ones: app-8-9; the rest did or said something |
| The same a second time, meant with a clip selected | the click missed the clip (the layout had moved) | NOT a valid run with a clip, see "Not reached" |
| Default keys | table of all, looked for doubles | no key twice on the Mac; on Linux Quick FX / Scroll in Play share one (Linux only) |
| Menus | all 10 dumped with keys, ticks, greyed entries | app-8-16 |
| Esc in 22 windows | Esc after opening | closes all but the Mixer's own window (as meant) and the file choosers |
| Keyboard after closing | focus read | app-8-4 |
| Text fields: tempo, position, level, track name, template, find, pattern | typed, Return, Esc, nonsense | tempo and track name ok, Esc keeps the old tempo; app-8-2, app-8-9; level: opened, a value was not entered |
| Audio clip: click, drag, 2 px, Esc, both edges, past the end, fades, Option = cut / slip / stretch, Option+Cmd = marker, Shift and Cmd free, other track, below the tracks, Delete and Cmd+Z in a drag | xdotool, clip times read, Undo after each | ok, each one undo step, Undo gives the same clip times |
| MIDI clip to another track; Cmd-drag a region | the same | ok; app-8-14 |
| Lane: rubber band, Option range, Delete in it | the same | ok |
| Ruler click, Cmd-click; cycle: move, end, click | the same | ok |
| Folder: fold, select | the same | ok |
| Piano roll keys (25) | as macOS gives them | app-8-5; A, D, X, V, arrows, S, M, W, K ok |
| Mixer, browser, rack, piano, toolbar, quick controls, editors and 20 windows, Studio Grey, three sizes | pictures, and text width against the control's width | app-8-10, app-8-11, app-8-13. Dark: main window, rack, render, menus at 1600x1000 |

## Not reached
- Commands with a clip selected (only the gestures above and the piano roll). Mixer: faders, pan, sends, slots, drags of plug-ins. Track header drag and reorder. Audio editor. Wheel and trackpad zoom. Double-click on a clip only for MIDI. Menus on a right-click in arrange, header, mixer.
- Cursor shapes were not checked. Tooltips were read in the code, not each one on the screen. Plug-in windows, Max AI, Startup window, drag and drop from outside.
- 2560x1440 and 1280x760: the width check ran on every window, but only some pictures were looked at by eye.
- Track icons are all folders in the inspector build; the delivered program draws them right. Not explained, taken as a fault of the test build.

## By hand on the Mac (a few minutes)
1. app-8-4: double-click a track's name, type, Cmd+Tab to another program and back, press Space and M.
2. Quick FX (Ctrl+F): type at once, Esc. Spectrum Analyzer (full screen): Esc at once, without a click. On Linux the window manager gives both the keyboard late, so it proves nothing here.
3. app-8-2: Option+Cmd+F, type a name, Return.
4. app-8-1: move a volume point, Cmd+S, Cmd+Z once: the point must go back.
