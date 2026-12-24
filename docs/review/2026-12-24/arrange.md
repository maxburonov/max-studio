Read in full: src/Arrange.h 1-6085, Warp.h 1-713, GridToAudio.h 1-816, Comping.h 1-235, TempoTrack.h 1-304, TempoEdit.h 1-109, GlobalTracks.h 1-440, Arranger.h 1-440, RegionTools.h 1-144, BatchFades.h 1-272, Clipboard.h 1-276, Automation.h 1-531, Groove.h 1-248; for proof also parts of Tools.h, Session.h, Project.h, Main.cpp, Inspector.h, AudioQuantize.h and the engine (Tempo.h, TempoSequence, WaveNode, EditNodeBuilder, Clip, WaveAudioClip, ClipOwner, GrooveTemplate, PluginManager). Skipped: test hooks (Arrange.h debugDragTest / debugCmdDraw / debugReorder), pure drawing (icons, badges, header panel). Nothing was run in the app; the numbers in arrange-3 and arrange-4 come from a small Python copy of the engine's formula.

Background used below: the project's edit has proxies off (Project.h:151 `liveRole`), so audio clips play through `WaveNodeRealTime`: file -> warp markers -> tempo sync / speed. Warp marker times are therefore seconds of the FILE, not of the song. The engine's beat follows the time signature (EngineBehaviour.h:235): in 6/8 one beat is an eighth.

## HIGH

### arrange-1 [HIGH] [CONFIRMED] Comping.h:220 - a comp never gets its crossfades: every join where the take changes is a hard cut
- Steps: record several takes in cycle mode (or drop files as "fixed lanes"), Comp Takes, drag over a part of another take.
- Why: the join test compares `l->getCurrentTake() == r->getCurrentTake()`. The engine's getCurrentTake (WaveAudioClip.cpp:246-266) compares each take's source with `getSourceProjectItemRef()`, which is empty when the edit is in no te::Project (SourceFileReference.cpp:181-192); Max Studio makes none. So it is -1 for every clip, all joins count as "the same take", and line 222 sets both fades to 0. The same file uses the right function for drawing (line 167, `TrackHelpers::currentTake`, matched by file). AutoFades may later put a 5 ms fade on the new clip only, which is a dip, not a crossfade.
- Fix: line 220: `TrackHelpers::currentTake (*l) == TrackHelpers::currentTake (*r)`.

### arrange-2 [HIGH] [CONFIRMED] Arrange.h:2710-2712 - Undo after stretching a MIDI clip (Option + drag its end) gives back the clip's length but not its notes
- Steps: Option + drag the right end of a MIDI clip to twice its length, release, Cmd+Z. The clip is its old length, the notes stay twice as long and twice as far apart; Redo and Save keep that.
- Why: the notes are written with `setStartAndLength (..., nullptr)` on every drag step and `clip->setPosition` with undo. mouseUpStd writes a final undoable move only for a slip (2918-2923), not for stretchEnd.
- Fix: in mouseUpStd for Mode::stretchEnd do as the slip does: put the notes back to `stretchNotes` with nullptr, then write the final values with the undo manager.

### arrange-3 [HIGH] [CONFIRMED] GridToAudio.h:215 - Grid to Audio and "Grid Line to Playhead" write tempo RAMPS, so the lines miss the hits they were put on
- Steps: (a) Grid to Audio on a recording whose beats are uneven, Apply. (b) 120 BPM, playhead 50 ms after a beat line, Ctrl+Shift+G.
- Why: `insertTempo (beat, bpm, 0.0f)`. Curve 0 is a straight ramp to the next point; only +1 / -1 is a jump (Tempo.h:565-566; TempoTrack.h:224 and :234 say the same). The BPM of each line is computed as if it were constant until the next line. By the engine's formula: beats limping 0.50 / 0.60 s put lines up to 35 ms off; 8ths limping 42 / 58 % up to 22 ms; a drift 100 -> 107 BPM over 16 beats ends 15 ms off; in (b) the line lands 41 ms before the playhead (it moves 9 of the 50 ms). Steady playing and lines on 16ths (one step per line) come out right, which hides it. A point that is already there keeps its own curve (`rawBpm`).
- Fix: in `tempoAt` insert with curve 1.0f, and for an existing point `t->set (t->getStartBeat(), bpm, 1.0f, false)`. In lineToPlayhead also remove tempo points strictly between b - step and b + step.
- Note: Main.cpp:10881 (outside this part) inserts with 0.0f too.

### arrange-4 [HIGH] [CONFIRMED] Warp.h:424-451 - "Warp transients to grid" / Audio Quantize throws a tempo-following or speed-changed clip off the grid
- Steps: drop a 100 BPM loop with its tempo in the name into a 120 BPM project (it follows the tempo by itself), then right-click > Warp & follow > Warp transients to grid (also Item menu, Audio Quantize, the inspector's Quantize, the audio editor).
- Why: `clipTransients` reads the file at `getSpeedRatio()`, which is 1 for an auto-tempo clip, so `h` is FILE seconds; line 441 treats start + h as SONG seconds, and line 449 writes a song-time target as the marker's file time. The tempo sync comes after the warp. A loop whose hits are exactly on the beats is moved: its beats 1, 2, 3 then play at project beats 0.83, 1.67, 3.33. For a clip stretched with Option (speed not 1) the `/ speed` is missing in the same way. `toSixEightFeel` (Warp.h:650-677) already describes and handles this for the follow case.
- The same mix-up: Word Stretch and the stretch markers (Arrange.h:2627-2635, 3061-3068, 3156, StretchMarkers::placeAndPull) - markers are drawn and pulled to wrong places on such clips.
- Fix: one pair of functions fileToSong / songToFile (as `songOf` in toSixEightFeel) used by warpToGrid and the marker code. Until then, refuse with a message when getAutoTempo() or speed != 1.

### arrange-5 [HIGH] [CONFIRMED] Warp.h:223-226 - in a 6/8 (12/8, 9/8 ...) project a loop that follows the tempo is cut to half its length
- Steps: project in 6/8, drop a loop with the tempo in its name (follow on drop is on by default). Only the first half of the loop is in the clip; "Sequential" drops then stand on wrong places.
- Why: `beats = seconds * bpm / 60` counts quarters, and line 225 adds them as engine beats; with denominator 8 an engine beat is an eighth.
- Fix: multiply by `ts.getTimeSigAt (start).denominator / 4.0`.

## MEDIUM

### arrange-6 [MEDIUM] [CONFIRMED] Warp.h:226 - "Follow project tempo" on a clip trimmed at its start makes it play from another place of the file
- Steps: a 100 BPM loop in a 120 BPM project, not following, trimmed on the left by one bar (2.4 s); switch Follow project tempo on.
- Why: the old offset in seconds is kept. After setAutoTempo the engine reads it as beats at the PROJECT tempo (Clip getOffsetInBeats; BeatRangeReader): 2.4 s = 4.8 beats, so it starts at 2.88 s of the file instead of 2.4 s.
- Fix: new offset = old offset * getSpeedRatio() * info.bpm / project bpm at the clip's start.

### arrange-7 [MEDIUM] [CONFIRMED] Arrange.h:2237-2240 - the waveform of a tempo-following clip is drawn at the file's own speed, not as it plays
- Steps: the loop of arrange-4 right after the drop: a 4.0 s clip shows the first 4.0 s of a 4.8 s file, while the sound is the whole file squeezed. Cuts made by eye land beside the hits.
- Why: `src` uses getSpeedRatio(), which is 1 for auto-tempo; there is no auto-tempo case, and with proxies off getPlaybackFile() is the original file. The marker branch (2294-2305) has the same gap.
- Fix: for getAutoTempo() use speed = project bpm at the clip / getLoopInfo().getBpm (getWaveInfo()).

### arrange-8 [MEDIUM] [CONFIRMED] Arrange.h:2525 - a mere Option + click near a clip's end switches "Follow tempo" off
- Steps: Option + click (the cut gesture) within 10 px of either end of a tempo-following loop. No cut, but the loop now plays at its own tempo and drifts against the song.
- Why: `setAutoTempo (false)` and the stretch mode are set on the press, before any drag; nothing puts them back on release. When it is dragged, the stretch starts from speed 1 instead of project bpm / loop bpm, so the sound also jumps by that factor. `stretchTo` (3838) has the second fault too.
- Fix: do it on the first real drag step, with stretchStartSpeed = project bpm / loop bpm when the clip followed the tempo.

### arrange-9 [MEDIUM] [CONFIRMED] Arrange.h:5986-6006 - dragging a folder together with its selected tracks empties the folder
- Steps: click a folder's header, Shift + click its last track (folder and children selected), drag the folder to another place. The tracks land after the folder, outside it, and no longer go through the folder's bus (level, plug-ins).
- Why: `moving` takes every selected track from getAllTracks, children included. The folder moves with its children, then each child is moved again to "after the previous one", at the folder's own level. copyTracks (Clipboard.h:68-75) filters this case, reorderDrag does not.
- Fix: skip a track when one of its parent folders is in `moving`.

### arrange-10 [MEDIUM] [CONFIRMED] Arranger.h:61-64 - moving / deleting a section leaves one of two overlapping clips behind
- Steps: two clips layered on one track (Layer is on by default) both crossing a section's edge; delete or move that section.
- Why: splitAll cuts only the first clip across the edge (`break`). The other is not fully inside, so `take` neither copies nor removes it, and it plays on over the closed-up song. The same fault was fixed in deleteMarqueeRange (Main.cpp, "review C9").
- Fix: collect all clips across the edge into an Array<te::Clip::Ptr>, then split each.

### arrange-11 [MEDIUM] [CONFIRMED] Arranger.h:84-105, 145-155 - after moving or deleting a section, parts play with another section's automation level
- Steps: volume points: bar 1 -6 dB, bar 9 (start of the Chorus) 0 dB. Delete a Chorus of bars 9-16: the Verse after it, which played at 0 dB, now plays at -6 dB. Likewise a moved section with no points of its own takes the level of its new place.
- Why: only points inside [s, e) are taken; the value that holds at the edges is not written anywhere.
- Fix: for every automated parameter read the curve's value at s, e and the destination before the edit, and add points with those values at the edges of the moved part and of the part after it.

### arrange-12 [MEDIUM] [CONFIRMED] BatchFades.h:54-69 - Batch Fades destroys a clip that lies wholly under another selected clip
- Steps: one track, clip A 0-10 s and a short clip B 4-6 s layered on it, select both, Batch Fades > Apply. A is cut to 6.55 s, B gets length 0.
- Why: line 92 counts them as joined; half0 = 3 s, rightLen = -1 s, so `want` is negative (-0.9 s) and setLength / setStart get wrong values (setStart past the end gives an empty clip, Clip.cpp:370-396).
- Fix: in `apply` treat a pair as joined only when the right clip ends after the left one; in `crossfade` return when leftLen or rightLen <= 0.

### arrange-13 [MEDIUM] [CONFIRMED] Arrange.h:3516 - "Remove crossfade" leaves the two clips overlapping at full level
- Steps: make a crossfade, right-click it > Remove crossfade. For the length of the old crossfade both clips sound at full level (up to +6 dB on the same material).
- Why: only the two fades are set to 0; the overlap that `crossfade` made (3551-3552) stays.
- Fix: also fold the overlap back to its middle: left end and right start to the cut (setLength / setStart with preserveSync).

### arrange-14 [MEDIUM] [CONFIRMED] Clipboard.h:18-31 - takes of a clip pasted into another project lose their files
- Steps: a saved project, a clip with takes recorded into its project folder; copy it, paste into a project in another folder, choose another take or open Comp Takes: that take is silent.
- Why: only the clip's own `source` is made absolute. TAKES children keep paths relative to the old project (addTake uses PathStyle::chooseBest; saving writes them relative, Project.h:705-716), and they are then looked up beside the new project.
- Fix: in `walk` also set each TAKE's source to `findFileFromString (edit, source).getFullPathName()`.

### arrange-15 [MEDIUM] [CONFIRMED] Clipboard.h:263 - clips copied from several tracks pile up on the last track when pasted too low
- Steps: select clips on three tracks, copy, select the last (or last but one) track, paste; or paste into a new project with fewer tracks. All that do not fit land on the last track over each other and play together.
- Why: `jlimit (0, size - 1, baseIndex + ti)`. The same pile-up was fixed for dragging (groupDelta, Arrange.h:5740).
- Fix: add new audio tracks for the missing rows (or move the base up so that the group fits).

### arrange-16 [MEDIUM] [CONFIRMED] Clipboard.h:89-111, 256-266 - MIDI and tempo-following clips pasted into a project with another tempo get a wrong length and place
- Steps: 4 bars of MIDI at 90 BPM, copy, paste into a 120 BPM project: the clip is 5.33 bars long with 4 bars of notes; clips copied together no longer stand on the bars.
- Why: start, length and the distance between clips are kept in seconds, notes in beats, and the "clips" clipboard does not hold the tempo.
- Fix: store beat distance and beat length for clips where TempoEdit::isMusical, and use them on paste.

### arrange-17 [MEDIUM] [CONFIRMED] Arrange.h:958-959, 1794 - the automation lane's parameter list is stale: a removed plug-in's parameter in it is a dangling pointer
- Steps: open a track's automation lane, remove one of its plug-ins, wait a little, open the lane's parameter box and choose a parameter of that plug-in: `Automation::keyFor (*boxParams[idx])` reads freed memory (possible crash). Also: a plug-in added while the lane is open is not in the list.
- Why: boxParams holds raw pointers and is filled only in resized() (1179). Plug-in changes do not lay the header out. The engine frees a removed plug-in once nothing else holds it (PluginCache::timerCallback).
- Fix: fill the box when it is opened, and keep the keys (keyFor strings) in it instead of pointers.

### arrange-18 [MEDIUM] [CONFIRMED] Arrange.h:4393-4404, 4478-4480 - "Paste here", "New MIDI clip here (1 bar)" and double-click count every bar as 4 beats
- Steps: a 6/8 or 3/4 project, right-click in a lane at bar 5: the menu names another bar, Paste goes to a place that is no bar line, the new clip is not one bar long.
- Why: `floor (beats / 4) * 4`; a 6/8 bar has 6 engine beats, a 3/4 bar 3. (The cycle's "bars" text, line 399, divides by 4 too.) The double-click also makes a MIDI clip on an audio track: its comment says instrument lane, but there is no check.
- Fix: ts.toBarsAndBeats for the bar, its start and the next bar's start; in mouseDoubleClick check findInstrument.

### arrange-19 [MEDIUM] [CONFIRMED] Groove.h:40-43, 114-127, 217 - the built-in "6/8" groove and grooves read from files are on the wrong notes in a 6/8 project
- Steps: a 6/8 project, Swing / Groove > 6/8: the eighths get 0, -0.15 and +0.35 of half a 32nd; the written pattern (late 16ths, the lilt over the bar) is not heard. The MPC "16 swing" there swings 32nds.
- Why: the templates say 4 notes per beat, meaning 16ths of a quarter. The engine multiplies by its own beat (GrooveTemplate::beatsTimeToGroovyTime), which is an eighth in 6/8, so the slots are 32nds. Grooves read from audio / MIDI files are measured in quarters and used the same way.
- Fix: notesPerBeat = 16 / denominator (2 in x/8) when a template is made, with the denominator in the template's name or the templates remade when the signature changes; in extractFromClip turn engine beats into quarters.

### arrange-20 [MEDIUM] [CONFIRMED] Arrange.h:709-722 - "Other colour..." recolours the track and all its clips before a colour is chosen
- Steps: right-click a track > colour "+" > Other colour...: at once the track, every selected track and all their clips take the palette's first strong colour. Closing the window without choosing leaves it so, and clips' own colours are gone (Undo brings them back).
- Why: `setCurrentColour` sends its change message asynchronously (juce_ColourSelector.cpp:451-514); the listener is added right after, so it receives it.
- Fix: `cs->setCurrentColour (colour, dontSendNotification)`, and start from the track's present colour.

### arrange-21 [MEDIUM] [CONFIRMED] Arrange.h:3949 - the first right-click on an audio clip reads and analyses up to 90 s of its file on the window's thread
- Steps: open a project with stems, right-click each clip once: each time the menu waits for the reading (from the T9 drive too) and the tempo / key analysis. The wait was not measured here.
- Why: showMenu calls Warp::analyse directly; the drop path was moved to a background thread for this very reason (comment at 5480). With Word Stretch on, `Tools::sourceTransients` is worse: it reads up to 30 minutes of the file from paint (3254) and mouseMove (2942).
- Fix: in the menu use the result only when it is cached, else show "Analyse..." and run it through runInBackground; compute the transients in the background and draw the ticks when ready.

## LOW

### arrange-22 [LOW] [CONFIRMED] Arranger.h:61 - moving or duplicating a section splits markers
- Steps: a marker one beat before a section edge; move or duplicate the section: a second marker appears at the edge.
- Why: getClipTracks includes the marker track and a marker is a clip one bar long (MarkerManager.cpp:109-113), so splitAll cuts it.
- Fix: skip the marker track in splitAll; move its clips by their start only.

### arrange-23 [LOW] [CONFIRMED] Arranger.h:204-228 - the chord track does not move with a section
- Steps: chords on the chord lane, move the Chorus: the clips move, the chords stay under other music (and "Follow chord track" then uses them).
- Why: move, duplicate and delete shift clips, automation and sections only; Chords::list is not touched.
- Fix: take, shift and put the chord list's beats in the same way as the sections.

### arrange-24 [LOW] [CONFIRMED] RegionTools.h:59-63, 86, 88 - two trims can shrink a clip to 10 ms
- Steps: "start to previous end" on a clip lying wholly under a longer earlier one; "fill locators" on a clip that ends before the locators (its start goes to 10 ms before its end).
- Why: setStart limits the new start to end - 0.01 instead of refusing.
- Fix: skip the clip when the target is at or after its end.

### arrange-25 [LOW] [CONFIRMED] Arrange.h:2974-2975 - double-click on a MIDI clip's gain / pitch badge resets the gain but not the transpose the badge shows
- Steps: a MIDI clip transposed +2 st, double-click the badge: it stays "+2 st".
- Why: line 2186 shows maxTranspose; the reset only calls setVolumeDb. `badgeRect` is also never cleared, so after the badge is gone a double-click on that spot still resets instead of opening the clip.
- Fix: reset the transpose by the same way the Clip Pitch command sets it, and clear badgeRect at the start of paint.
