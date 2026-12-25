# Reading the whole code from zero - part "ui"
Snapshot /home/claude/wt/read. 22 files, 22 245 lines, every line read in chunks of at most 445 lines. Numbers from /tmp/ui/t.cpp are the output of
the formulas copied out of the code into a small program, not of the app. The app was not built or run. "By reading" = the way is shown by the lines.

## Findings

### ui-1 [HIGH] [CONFIRMED] Inspector.h:415-422, SmartInspector.h:169 - Fine tune held at its end runs the clip's pitch away, a semitone per mouse move
- Steps: select an audio clip, Smart Inspector > Fine tune, drag past +50 ct and move the mouse on; drag back to 0.
- Why: set() rebuilds the pitch as round(pitch) + v/100. At 50 ct the pitch is x.5 and round(x.5) = x+1, so the next call with the same 50 gives x+1.5. The Smart Inspector calls set() at every mouseDrag, also with an unchanged value. Program: at +50 = 0.50 st; 5 more moves = 5.50 st; back to 0 = 7.00 st.
- Fix: limit the row to -49 .. 49 (Row f { "Fine Tune", Kind::number, -49, 49, 1, ... }): round() of the pitch is then always the whole part. Checked in a small program: 100 moves at each end stop, then 0, gives the start value again.

### ui-2 [HIGH] [CONFIRMED] Dialogs.h:258-289 - "Open in external editor" on a reversed, looped, warped or tempo-following clip changes what the clip plays
- Steps: a) reverse a trimmed clip and open it in RX. b) Word Stretch a clip whose start is trimmed by more than 1 s and open it. c) a clip that follows the project tempo.
- Why: a new file is cut from `usedStart - 1 s` and the clip points at it, but: (a) the offset of a reversed clip counts from the END of the file (SmartInspector.h:471 and Arrange.h:2551-2555 do it right), here it is taken from the start: with a 60 s file, offset 5, length 10, the clip played 45-55 s and plays 5-15 s after (program); (b) warp markers keep source times of the old, whole file (they are in the file's seconds, Warp.h:448), and the used length is taken without the warp; the same for the loop range; (c) `getSpeedRatio()` is 1 for a clip that follows the tempo - the rest of the code uses Tools::fileRate (ClipRate.h) for exactly this.
- Also: no beginNewTransaction, so the step in Undo has no name.
- Fix: `auto speed = Tools::fileRate (c);` For getIsReversed(), getWarpTime() or isLooping(): do not cut - copy the whole file (s0 = 0, n = lengthInSamples) and leave the offset as it is. Begin a transaction "Open in external editor" before setToFile.

### ui-3 [HIGH] [CONFIRMED] Routing.h:217, 261-273 - after Undo of a group move the other tracks of the group jump to an old level at the next move
- Steps: tracks A and B in Group A, both 0 dB. Drag A to -6 (B follows). Undo (both 0). Drag A to -1.
- Why: `wanted[B]` is written at every mirrored move, not only when the fader's end cuts it off, and Undo moves two tracks in one tick, which skips the only erase. Program: A -1.0, B -7.0; right is B -1.0. The same after a mix snapshot, or after B was out of the group for a while.
- Fix: in the first loop, when a level differs from `last` and it was not the linker (last is updated for mirrored moves, so any difference is outside): after counting, for every group with levelsMoved > 1 `wanted.erase (id)` for its tracks; and in the second loop erase before `if (g == 0) continue;`. Keep `wanted` only when `to` was really cut: `if (to < -100 || to > 6) wanted[id] = to; else wanted.erase (id);`.

### ui-4 [HIGH] [CONFIRMED] ChordTrack.h:333-358 - a chord-player clip that was cut or copied is rewritten to the whole song in every piece: the part plays several times at once
- Steps: chord track, Add a player > Bass. Split the bass clip once (or duplicate / move a section in the Arrange lane, which splits every clip at its edges: Arranger.h:58-69). Change any chord.
- Why: a split copies the clip's state with maxChordPlayer (tracktion_ClipOwner.cpp:849); refreshAll() writes EVERY clip with that property and write() sets each to the span of all chords. Two pieces = the same notes twice on one track (Layer is on as standard), louder and phasing. By reading.
- Fix: in write() keep the clip's own place: from / to = the clip's own start / end beats, and only the notes that sound there. The first creation passes the full span.

### ui-5 [MEDIUM] [CONFIRMED] Arrange.h:364-378, 435-446 - Cmd+click a track OUT of the selection, then Shift+Delete: the track taken out is deleted, the others stay
- Steps: select A, B, C; Cmd+click C (out). Shift+Delete, or M / S / Cmd+D by key.
- Why: clickTrack deselects C but then calls `p.selectTrack (&t)`, so C is the lead; chosenTracks finds the lead not in the selection and returns only {C}. C is also still drawn lit (wantSel, Arrange.h:1213). The strip click in the mixer uses the same rule. Undo gives the track back, so MEDIUM.
- Fix: in clickTrack, when Cmd took the track out and other tracks are still selected: `p.selectTrack (<the last still selected track>)` instead of &t.

### ui-6 [MEDIUM] [CONFIRMED] ChannelStrip.h:1374-1424 - a plug-in cannot be dragged off a mixer strip that is not selected: its window opens instead
- Steps: F3, press a plug-in on a strip that is not the selected one and drag it to another strip.
- Why: with `selectionChanges` the press calls openWhenReady at once and leaves pressedPlugin empty, so mouseDrag does nothing. The reason in the comment (the strip under the mouse is swapped) holds for the inspector's strip only; mixer strips stay.
- Fix: add `inspectorStrip &&` (and the master strip's case, if it is really swapped) to that branch; otherwise pressedPlugin as usual.

### ui-7 [MEDIUM] [CONFIRMED] ChannelStrip.h:160, tooltip 283 - "The highest peak" forgets it
- Why: `peakHoldDb` is set whenever the level reaches the falling peak line, not only when it is higher. With the standard hold of 1.5 s: a -0.5 dB hit, silence, then a -18 dB part shows -18.0 (program). The master strip's peaks are the same. An over is missed.
- Fix: `peakHoldDb[ch] = jmax (peakHoldDb[ch], db);` outside that condition. resetPeak() is there already.

### ui-8 [MEDIUM] [CONFIRMED] TopBar.h:1120-1130 - Rewind does not go back while the song plays
- Why: the playhead is past the bar line at every press, so the target is the start of the present bar again; the button repeats every 120 ms. Program: 10 repeats from bar 9 at 120 BPM end in bar 9. The tooltip says "click and hold: keeps going".
- The same rule is in Main.cpp:15295-15308 (moveBars, the ',' key).
- Fix: in both: while playing count as "on the bar" within e.g. half a beat (or 300 ms) after the line.

### ui-9 [MEDIUM] [CONFIRMED] Inspector.h:437-454 - Follow cannot be turned down
- Steps: Follow = "Tempo + Key + Chords" or "Tempo + Key", then choose "Tempo".
- Why: only Off removes maxSampleKey / maxFollowChords. For "Tempo" nothing runs when auto tempo is on already; from Chords to "Tempo + Key" maxFollowChords stays, and get() reads that first. The box jumps back.
- Fix: before applying: v < 2.5 removes maxFollowChords; v < 1.5 also sets the pitch to 0 and removes maxSampleKey, as Off does.

### ui-10 [MEDIUM] [CONFIRMED] Inspector.h:441, SmartInspector.h:1220, AudioEditor.h:29 - the file is analysed on the window's thread
- Why: Warp::analyse is called directly (Follow does it for every selected clip, also for "Off", which does not need it). The clip menu was changed on 2026-12-24 to only ask Warp::known, "reading 90 s of the file here kept the menu waiting" (Arrange.h:4379); these three places still do it.
- Fix: Off without analysis; else Warp::known, and when unknown Tools::background() as in Arrange.h:4385-4388.

### ui-11 [MEDIUM] [CONFIRMED] AudioEditor.h:177, Arrange.h:2604-2613 - with a clip speed other than 1 the warped waveform is drawn away from its markers
- Steps: a clip with stretch markers, then Option-drag its end (or let it follow the tempo).
- Why: warp times are the file's seconds; markerX / contentToX divide by Tools::fileRate, the waveform pieces use warpTime as song seconds. By reading, both in one file.
- Fix: divide w0 / w1 (Arrange) and both warpTime terms (AudioEditor) by Tools::fileRate, and srcAt() of a clip time t takes t * rate.

### ui-12 [MEDIUM] [CONFIRMED] PianoRoll.h:902, 959-965, 593; AudioEditor.h:99-109, 406-413; ChordTrack.h:586; ChannelRack.h:69 - bars of four beats in every song
- Steps: a song in 3/4 or 6/8, or with a change of signature: open the Piano Roll or the Audio Editor.
- Why: bar lines, bar numbers and snapping use b % 4 / fmod (b, 4) and grid * beats without the signature. The arrange was corrected (arrange-11: barOf, stepAt, nearestLine); these were not: bar numbers differ from the ruler, a typed chord does not end at the bar, "Send to Arrange" lands off the bar.
- Fix: ArrangeView::barOf / nearestLine / stepAt (static, usable everywhere).

### ui-13 [MEDIUM] [CONFIRMED] SmartInspector.h:261-265, 37 - the inspector can show an empty or cut panel after another selection
- Steps: scroll the inspector down with a clip selected, then select a track (shorter content).
- Why: `scroll` is limited only in mouseWheelMove; layout() makes contentH smaller, paint still shifts by the old scroll.
- Fix: at the end of layout(): `scroll = jlimit (0, jmax (0, contentH - getHeight()), scroll);`

### ui-14 [MEDIUM] [CONFIRMED] PianoRoll.h:1139-1160 - the Piano Roll goes on editing a clip that was deleted
- Steps: open a MIDI clip, delete it in the arrange, add notes in the roll.
- Why: the roll holds clip.get() and never asks whether it is still on a track (AudioEditor.h:442 does); Main only empties it when the project changes (Main.cpp:17566). The notes go nowhere.
- Fix: in timerCallback `if (clip->getTrack() == nullptr) { setClip (nullptr); return; }`.

### ui-15 [MEDIUM] [CONFIRMED] AudioEditor.h:440-460 - Undo does not show in the Audio Editor while the song is stopped
- Why: it has no listener and the timer repaints only while playing; the comment "changes repaint themselves" is true for changes made in the editor itself. Undo of a marker, or a trim in the arrange, leaves the old picture.
- Fix: in the timer a UI::treeHash of clip->state (as AutomationLane, Automation.h:630) and repaint when it differs.

### ui-16 [MEDIUM] [CONFIRMED] Arrange.h:4176-4202 - Option+Cmd+click / Shift+W: warp is switched on outside the undo step, and removing a marker there is half done
- Why: setWarpTime (true) runs before beginNewTransaction, so Undo takes the marker away and leaves the clip on WARP (through the stretcher). The branch that removes a marker has no transaction and does not call unpin / removeUnneeded as removeWarpMarker does (3639-3650), so helper anchors stay. AudioEditor.h:280-286 removes without them too.
- Fix: begin the transaction first; in both places call the one removal routine (move it to StretchMarkers).

### ui-17 [MEDIUM] [CONFIRMED] Arrange.h:5971-6164, 4933-4946, 4782-4798 - material can be put on a frozen track and is not heard
- Why: "a frozen track plays its render: a change of its clips would not be heard" stops clip edits (2801-2808), but a dropped file, a drawn or double-clicked MIDI clip have no such check.
- Fix: the same isFrozen (anyFreeze) test and status line at the start of placeFiles (target), dropMidi (under), TrackLane::mouseUp / mouseDoubleClick / showLaneMenu.

### ui-18 [MEDIUM] [CONFIRMED] Panels.h:294-306 - a folder that becomes a bus does not appear in the open mixer
- Why: a folder is shown when isSubmixFolder() (any plug-in that is not its VCA); the first insert changes that, but the mixer is rebuilt only when tracks are added, removed or moved. It appears after the next such change or on reopening. By reading.
- Fix: in valueTreeChildAdded / Removed also trigger when the child is a PLUGIN and the parent is a folder track.

### ui-19 [MEDIUM] [PLAUSIBLE] SmartInspector.h:862-868, 1205-1209 - input devices held as plain pointers over a device restart
- Why: the "Input monitoring" row keeps `Array<te::InputDevice*>`. rescanWaveDeviceList deletes and makes all WaveInputDevice objects (tracktion_DeviceManager.cpp:853). With a track shown, the timer calls shownSignature() (it.get()) on the items of the tick before, and lays out only afterwards: a read of freed memory after every change of interface or buffer. No crash was provoked.
- Fix: look the devices up again inside get / set with inputsOf (edit, track), holding the te::Track::Ptr.

### ui-20 [MEDIUM] [CONFIRMED] Arrange.h:5289-5330, SettingsCatalogue.h:376 - the setting "Tempo lane under the tracks" does nothing
- Why: Main.cpp:7349 calls arrange.resized() for it, but resized() puts the global lanes on top in a fixed order and never reads "tempoAtBottom".
- Fix: take the setting out (the fixed order is the user's choice of 2026-11-08).

### ui-21 [LOW] [CONFIRMED] TopBar.h:454, 612; PianoRoll.h:834, 851, 988 - without a project key the LCD, the Piano Roll and Scale lock say Cm
- The Signature lane says "Key..." and the inspector "-" (GlobalTracks.h:39: empty = none was set). Scale lock then bends notes to C minor. The LCD also passes its last text as the default, so a key can stay from before. Fix: one GlobalLanes::keyOf; no key = "-", inScale() true for every note.

### ui-22 [LOW] [CONFIRMED] Arrange.h:6540-6590 - a track dropped just under an open folder's header lands after the whole folder
- The line is drawn between the folder and its first track; the insert point is "after the folder" (all its tracks). Fix: when dest is an open folder and before == false: TrackInsertPoint (folder, nullptr) - inside, first.

### ui-23 [LOW] [CONFIRMED] TopBar.h:1090-1103 - Space or R pressed twice during a freeze / render: play and stop at once when it ends
- Each press starts its own waiting chain; the second one finds the song playing (or recording) and stops it. Fix: one flag "waiting", the later press replaces the earlier.

### ui-24 [LOW] [CONFIRMED] GlobalTracks.h:106-112 - a marker taken by its name jumps to the mouse
- The start is set to the mouse without the distance at the press, so a long name held at its end moves by its width. Fix: view.press() and the delta, as clips do.

### ui-25 [LOW] [CONFIRMED] Arranger.h:568-574, 518; ChordTrack.h:586 - a new section or chord lies over the next one
- Length is 8 bars / "to the end of the bar" with no look at what follows; players then play both chords. Fix: cut the length at the next start.

### ui-26 [LOW] [CONFIRMED] SmartInspector.h:506-517, 722 - a clip shorter than 0.4 s is shown as "silent"
- No 400 ms block, LUFS stays -200. Fix: for one step or more show the peak and "too short for LUFS".

### ui-27 [LOW] [CONFIRMED] Dash.h:196, 308-322 - after 5 minutes the loudness radar's sweep stands still and the picture turns under it
- hist is held at 3000 values, the angle is index % 2400 and the sweep n % 2400 = 600 for good. Fix: count all values ever added and use that for the angle.

### ui-28 [LOW] [CONFIRMED] ChannelStrip.h:845, Routing.h:105 - the send's letter means two things
- The strip shows the send's place in its list (A = first), the Routing window and the send menu the bus (A = bus 1). Buses 27-32 get "[", "\" ... Fix: the bus letter everywhere (AA .. AF after Z).

### ui-29 [LOW] [CONFIRMED] Panels.h:115-130 - the small folder strip keeps an old name, colour and plug-in state
- Its timer repaints only when the number of inserts changes. Fix: a RedrawGate over name, colour, plug-in names and isEnabled.

### ui-30 [LOW] [CONFIRMED] Arrange.h:2593-2596 - every clip's audio file is opened at its first drawing
- peakReader() is an argument, so it runs even when the peak file is used; the comment says "opened the first time it is needed" (zoomed far in). In a big session hundreds of files are opened on the window's thread. Fix: pass a function, or call it only when secPerCol * sampleRate is under Peaks::spp[0].

### ui-31 [LOW] [CONFIRMED] Arrange.h:4427-4430 - "Set project key from this clip" cannot be undone (nullptr undo manager; the Signature lane's key is a step)
### ui-32 [LOW] [CONFIRMED] PianoRoll.h:418-427 - Cmd / Option + wheel: a sideways movement (deltaY 0) zooms out, and every tiny step of a Magic Mouse is 15 % (the arrange uses exp (delta))
### ui-33 [LOW] [CONFIRMED] TempoTrack.h:118 - a click sets a tempo like 123.4567 BPM; the drag rounds to 0.1, the click does not
### ui-34 [LOW] [CONFIRMED] Dead code
- ChannelStrip Style::side and what only it uses (layoutCompact, paintCompact, inputs / env button), the master-in-the-mixer branch of paint() and layout(); Dialogs.h SettingsPanel, OptionsPage, Appearance, Backups (nothing makes them); TempoTrack sigH / showSigMenu; Arrange.h applyColour (private copy of applyColourTo), fillWaveOutlinePath (timing test only); SmartInspector's chain and send cards (`chainCards = false`) with movePluginTo; RegionInspector's own paint and mouse code (only its rows are used).

### ui-35 [GAP] Routing.h:307 - the Routing window lists audio tracks only; a folder bus has sends and an output too (its strip shows them)

## Known before? (compared after the findings were written, by searching the reports of 24 and 26 December, the done files and code.md for each subject; those reports were not read in full)
- Known, and written as fixed in done-midi.md (after this snapshot; those fixes were not checked here): ui-4 = midi-25, ui-14 = midi-15, ui-15 = midi-19. Known: ui-21 = the rest arrange-26 left open.
- Partly known: ui-11 (the audio editor's half is midi-17, written as fixed; the clip in the arrange is new); ui-12 (midi-6, written as fixed for the piano roll, audio editor and chord lane; the Step Rack is code-11); ui-25 (chords: midi-34, fixed; sections are new); ui-34 (chain cards and the old settings panel are named in mixer.md / tools.md).
- A fix that is half done: ui-1 (mixer-4 of 24 December: the drag no longer drifts, but it still does at the end stop); ui-17 (arrange-43 covers clips and clip commands, not drops and new MIDI clips); ui-10 (arrange-21 of 24 December moved the clip menu's analysis only); ui-22 (named in the table of arrange.md:275 without a number).
- Reports that say "ok" where this one does not: Rewind (commands.md:216, 507; ui-8), tempoAtBottom (render-settings.md:340; ui-20), stretch marker by Option+Cmd+click (arrange.md:324; ui-16).
- Nothing found about the others: ui-2, 3, 5, 6, 7, 9, 13, 16, 18, 19, 20, 23, 24, 26 to 33, 35.

## Files read
| file | lines read | what it is for |
|---|---|---|
| MouseActions.h | 422 / 422 | table of clicks per place and modifier, its window |
| BatchFades.h | 273 / 273 | fades / crossfades for the selected clips |
| Comping.h | 271 / 271 | comp editor of takes |
| Panels.h | 311 / 311 | small folder strip, the mixer |
| GlobalTracks.h | 448 / 448 | markers, signature, the global bar and heads |
| TempoTrack.h | 318 / 318 | tempo lane |
| ViewPanels.h | 394 / 394 | quick controls, toolbar and its customiser |
| TopBar.h | 1561 / 1561 | transport, LCD, play-from rules, pre-roll |
| ChannelStrip.h | 2975 / 2975 | meters, knobs, all channel strips and the master |
| Routing.h | 528 / 528 | groups, fader gang, inputs, buses, routing window |
| Arrange.h | 6667 / 6667 | view, ruler, headers, clips, lanes, playhead, the arrange, drops |
| Automation.h | 705 / 705 | automation lane, ranges, take envelopes |
| ChordTrack.h | 694 / 694 | chords, detection, players |
| Arranger.h | 629 / 629 | song sections and moving time |
| Inspector.h | 667 / 667 | the rows behind the inspector |
| SmartInspector.h | 1223 / 1223 | the inspector, clip loudness |
| TrackManager.h | 445 / 445 | table of all tracks |
| AudioEditor.h | 461 / 461 | audio clip editor |
| PianoRoll.h | 1165 / 1165 | MIDI editor |
| ChannelRack.h | 636 / 636 | step rack |
| Dash.h | 516 / 516 | master measurements and their drawing |
| Dialogs.h | 936 / 936 | windows, clip properties, external editor, tempo match, controllers |

Read less carefully: Arrange.h:6431-6538 (self-test code) and the long drawing passages (icons, gradients), read through but not checked pixel by pixel.
