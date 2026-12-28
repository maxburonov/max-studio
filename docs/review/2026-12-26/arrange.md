# arrange - the arrange window, element by element (0.1.177, 26 December 2026)

Read in full: Arrange.h, GlobalTracks.h, Arranger.h, TempoTrack.h, TempoEdit.h, Automation.h, RegionTools.h, BatchFades.h, Comping.h, Warp.h, ClipRate.h, Clipboard.h, Everyday.h, PeakFiles.h, TrackIcons.h (the long drawing strings only skimmed),
Tools.h, the table of MouseActions.h; in Main.cpp the commands (15388-15850), clip / marquee / ripple / slip / gain / pitch / copy / paste (12198-12600), time edits (14676-14860), the extra actions, glueSelected / glueMidi, the bar's wiring
(225-480), globalDrop, legacyMenu 1 and 4; in Project.h what these call. The engine was read where a finding depends on it. Nothing was run in the app: "CONFIRMED" means proved from the lines. The arithmetic of findings 5, 7, 13 and 17
was also checked with a small model (/tmp/arrange/proof.py).

Not looked at: ChordTrack.h, the Audio Quantize / Grid to Audio / Auto FX / Stem / Match windows, the piano roll, the Render window, the test hooks.

## Part 1 - findings

### arrange-1 [HIGH] [CONFIRMED] Arrange.h:1553, Clipboard.h:78-84 - Duplicate Track and Copy / Paste of a track lose the Melodyne edits of its clips
- Steps: a vocal track with a clip corrected in Melodyne. Right-click the header > Duplicate track (or select the header, Cmd+C, Cmd+V > Everything). The new track's clip plays uncorrected.
- Why: a clip's Melodyne edits live in the plug-in, not in the clip's state. A clip copy therefore calls `TrackHelpers::captureARAForCopy` / `copyClipState` first (Session.h:387-412; its comment: "Without this a copied / moved Melodyne clip came
  back untouched"). `edit.copyTrack` only flushes the state: `AudioClipBase::flushStateToValueTree` (397-412) writes the two ARA ids, no archive. `copyTracks` takes `t->state.createCopy()`. The new clip has a new id, no `maxAraLink` and no
  `araArchive`, so `setupARA` (AudioClipBase.cpp:1790-1816) starts it fresh.
- Fix: around both copies, for every clip of the track and of its sub-tracks (te::getClipTracks filtered to t and its children): `TrackHelpers::captureARAForCopy (*c)` before, `TrackHelpers::clearARACapture (*c)` after.

### arrange-2 [HIGH] [CONFIRMED] Main.cpp:15651, 12507, 12300; Arrange.h:2556, 2970 - after a time range was drawn, Delete, Cmd+X and Cmd+C act on the old range, not on the clip clicked since
- Steps: draw a time range (the thin band under a clip's name, or Option + drag in an empty lane). Then click another clip (it lights up as selected), press Delete. The old range is cut out of its tracks - it may be scrolled off the screen - and the
  clicked clip stays. Cmd+C then Cmd+V likewise pastes the range, not the clip.
- Why: `deleteItems`, `cutSelection` and `copySelection` all ask `arrange.view.hasMarquee()` first. The marquee is cleared only by a press on an empty lane, under the tracks or in another clip's band (`clearMarquee`: Arrange.h:2645, 3021, 4598, 4862).
  `FinderSel::clickClip`, a header click, the arrow keys and Select All leave it.
- Fix: one function in ArrangeView / ArrangeComponent that clears the marquee, removes both `maxMarquee...` properties and repaints the lanes; call it in ClipView::mouseDownStd whenever `mode` becomes `move` with the left button, in
  TrackHeader::mouseDownStd (left button), and in Cmd::selectAll, prevClip / nextClip / extend.

### arrange-3 [HIGH] [CONFIRMED] Arrange.h:2846-2847, 3000 - Option + drag inside a MIDI clip to the left crushes its first notes together (fixed for the key, not for the mouse)
- Steps: a MIDI clip with notes on beats 1, 2, 3, 4. Option + drag inside it two beats to the left, release. The first three notes now all start at the clip's start and sound as one chord.
- Why: every note is written at `start + slipBeats`, and `MidiNote::setStartAndLength` clamps at 0 (tracktion_MidiList.cpp:738). On 24 December the command got the limit (Main.cpp slipContents: `by = jmax (by, -n->getStartBeat())`); the drag did not.
- Fix (smallest): in mouseDragStd after `slipBeats = slipDeltaBeats (delta);`: `for (auto& sn : slipNotes) slipBeats = jmax (slipBeats, -sn.start);`. Better, as audio does: a left slip raises the clip's offset (`setOffset (startOffset - delta)`) and
  the notes move only for what is left when the offset is 0; then notes hide before the edge and nothing stops.

### arrange-4 [HIGH] [CONFIRMED] Arrange.h:1856-1875 - R on an instrument track that is not selected arms it for the first AUDIO input
- Steps: a MIDI keyboard connected, instrument track A selected. Click R on instrument track B directly (a button click does not select the track). Record and play: the keyboard goes to A, and B records audio from input 1.
- Why: `hasInput` is false, because the MIDI devices have exactly one target, the selected instrument track (`Project::routeMidiTo`, setTarget with move = true). Then `toggleArm` takes the first `waveDevice` for any kind of track.
- Fix: at the top of toggleArm: `if (TrackHelpers::isInstrumentTrack (*at)) { FinderSel::clickTrack (project, view, *track, {}); project.routeMidiTo (at); }`, and in the search for an input use `waveDevice` only when it is not an instrument track. With
  no MIDI input at all: a status line, not an audio input.

### arrange-5 [MEDIUM] [CONFIRMED] Arrange.h:4896-4900, 4783-4787 - Follow Playhead loses the playhead when zoomed in
- Steps: zoom in until about 2 seconds or less are visible (vocal editing), Follow on, play. The playhead is outside the window on the right all the time, and the whole arrange is laid out again on every tick.
- Why: a page turn puts the start at `t - 2.0` seconds whatever the zoom. The playhead then stands 2 x px/s from the left edge: with lanes 1200 px wide it is past the 85 % line from 510 px/s and off the screen from 600 px/s (zoom goes to 2000). `followPage`
  sees `x > 0.85 * width` again at the next tick (60 Hz) and turns the page again.
- Fix: line 4898: `view.startSec = jmax (0.0, t - jmin (2.0, laneArea.getWidth() * 0.1 / view.pxPerSec));`

### arrange-6 [MEDIUM] [CONFIRMED] Arrange.h:1266-1276, 1287 - a click on a folder's triangle with the smallest mouse movement makes the folder track 28 px high
- Steps: click the triangle of a folder whose header was not pressed before, the mouse moving 1 px while the button is down. The folder opens / closes and its row shrinks to the minimum.
- Why: the triangle branch returns before `dragStartH = getHeight()`. `dragStartH` is still 0, so in mouseDrag `getMouseDownY() > dragStartH - 8` is true and the height becomes `jlimit (28, maxH, 0 + dy)` = 28. rebuildTracks keeps the header, so the drag reaches it.
- Fix: set `dragStartH = getHeight();` as the first line of mouseDownStd, and a `bool ignoreDrag` set in the triangle and palette branches (cleared on the next press), checked first in mouseDrag.

### arrange-7 [MEDIUM] [CONFIRMED] Comping.h:157-228 - a second comp edit next to a crossfaded join leaves 5 ms clips lying over their neighbour
- Steps: Comp Takes, drag over part of a take (joins get 5 ms crossfades), then click another take over one of the pieces. In the arrange, a 5 ms clip lies over the join; with Layer on (the default) the piece it lies over is drawn at half height, in two rows. Each further edit adds more.
- Why: at a join the right piece starts 5 ms before the left one ends. `pieces()` gives those real ends, `apply` splits at both, and the end of one piece is inside the other: a 5 ms piece is cut off (model: [0-5.0] [4.995-10] -> click the left one ->
  [0-5.0] [4.995-5.0] [4.995-10]). It takes the same take as its neighbour and overlaps it, so the join test `end == start` fails and it stays.
- Fix: at the start of `apply`, after beginNewTransaction, sort the same-takes clips and fold every small overlap back: where `0 < l.end - r.start <= 0.006`, `r->setStart (l->getPosition().getEnd(), true, false)` and clear both fades. In `pieces()`
  report `end = jmin (end, next.start + overlap)` as the joint after folding (one value for both pieces).

### arrange-8 [MEDIUM] [CONFIRMED] Arrange.h:1257-1261, 221-225, 6125-6136 - several selected tracks cannot be dragged together
- Steps: Cmd + click three headers, then drag one of them. Only that one moves ("Moved 1 track") and the selection is gone.
- Why: the press runs `clickTrack`, whose plain branch is always `sel.selectOnly (&t)`; `reorderDrag` then finds one track in the selection. The comment says "and the other selected tracks with it", and clips do keep their group on the press.
- Fix: in clickTrack's plain branch: `if (sel.isSelected (&t) && sel.getItemsOfType<te::Track>().size() > 1) setTrackAnchor (p, t, true); else { selectOnly ... }`, and in TrackHeader::mouseUp, when it was a plain left click without a drag, `selectOnly` as
  ClipView::mouseUpStd does.

### arrange-9 [MEDIUM] [CONFIRMED] Arrange.h:1673-1678, Main.cpp:15588, 15635-15636 - with several tracks selected, Delete Track, M and S work on one of them
- Steps: Shift + click five headers; right-click > Delete track, or Shift+Delete, or M, or S. One track is deleted / muted / soloed. Colour, group and "paste plug-ins" in the same menu do take the whole selection.
- Why: the menu deletes only `track`; the commands use only `project.selectedTrack`.
- Fix: one helper "the selected tracks, or this one" (as in MenuSwatches::apply), in one transaction; for deleting skip tracks whose parent folder is in the list too. M / S: all take the opposite of the clicked track's state. "Move to folder", "Duplicate track"
  and an icon choice in the menu also only take the clicked track.

### arrange-10 [MEDIUM] [CONFIRMED] Arrange.h:4142 - "Delete" in a clip's right-click menu deletes one clip of a selection, and ignores Ripple
- Steps: select five clips, right-click one > Delete: one is gone. With Ripple on, no gap is closed; the Delete key does both.
- Why: `c->removeFromParent()` on the clicked clip only, although `showMenu` first makes sure "the Item functions work on the selection". "Split at playhead" and "Reverse" (3979, 4021) also take the clicked clip only.
- Fix: a static `std::function<void()> deleteSelected` beside `itemMenu`, set in Main to `deleteClipsRippling (project.getSelection().getItemsOfType<te::Clip>())`; Split through `Cmd::split`, greyed when the playhead is not inside a selected clip; Reverse over the selection.

### arrange-11 [MEDIUM] [CONFIRMED] Arrange.h:2673-2679, 4450 and others; Main.cpp:15305 - "Grid 1 bar" is 4 beats, whatever the time signature
- Steps: a 6/8 project (or 3/4), grid 1 bar, drag a clip: it snaps to eighths 0, 4, 8, 12 ... while the drawn bar lines stand at 0, 6, 12. Only every second bar line can be hit. After a signature change in the song the same happens in 4/4.
- Why: the grid is a number of engine beats (`gridBeats = 4`) and every snap is `round (b / gridBeats) * gridBeats` from the song's start; the engine's beat is the signature's own note. For the same reason "1/4" snaps to eighths in 6/8.
- Fix: one function `double ArrangeView::snapBeats (te::TempoSequence&, double beat)`: for `gridBeats >= 4` the nearer of `Tools::barAt`'s start and end, else step = `gridBeats * denominator / 4` counted from the bar's start. Use it in ClipView (snapped, altCut,
  flexPullToGrid, addStretchMarkerAt), TrackLane::snappedSec, Ruler::snapSec, dropFiles, dropMidi, AutomationLane::timeAt and moveToGridLine; paintArrangeGrid with the same step.

### arrange-12 [MEDIUM] [CONFIRMED] Arrange.h:977-978, 1004-1005 (the same in ChannelStrip.h:2309-2311, 198-199) - Touch automation goes on writing 2 seconds after the fader is let go
- Steps: a track with volume automation, mode Touch, play, move the header's fader, let go. The old automation is overwritten for 2 more seconds. Holding the fader still for more than 2 s, on the other hand, ends the writing although it is still held.
- Why: the sliders never call `parameterChangeGestureBegin / End`. Without them the engine starts writing by value and ends it with a timer: `startTimer (2000)` after the last change (tracktion_AutomationRecordManager.cpp:196-200). The own plug-ins' knobs and the
  FaderPort do send the gesture.
- Fix: `volume.onDragStart` also `vp->volParam->parameterChangeGestureBegin()`, `volume.onDragEnd` `...End()`; the same for pan with `panParam`, the mixer fader and ParamKnob. (A `bool` so that End is called only after Begin.)

### arrange-13 [MEDIUM] [CONFIRMED] Arrange.h:3565-3566 (3559) - the fade menu names two curves the wrong way round
- Steps: right-click a fade-in > "Exponential / slow start (convex)": it starts FAST. "Logarithmic / fast start (concave)" starts slowly. In a crossfade, "Fast (concave)" is the slow one.
- Why: the engine's convex is sin(a x 90 deg), concave 1 - cos (tracktion_AudioFadeCurve.h:23-34). A quarter into the fade convex is at 0.38, concave at 0.08. Batch Fades names them right (BatchFades.h:40-50), so the two windows contradict each other.
- Fix: `add ("Fast start (convex)", convex); add ("Slow start (concave)", concave);` and in the crossfade part "Slow start (concave: a dip in the middle)".

### arrange-14 [MEDIUM] [CONFIRMED] Arrange.h:5736-5790, 6193; the fields 20-21, 26 - track heights, closed folders and the time range are kept from the project before, and not saved with their own
- Steps: (a) close three folders, make the lead vocal tall, save, open again: all folders are open, all tracks at one height. (b) In one session open project B after project A: tracks of B whose ID is the same as in A (projects made from one template) get A's heights
  and closed folders, and a time range drawn in A is still there for Delete (see arrange-2).
- Why: `heights`, `collapsed`, `marqueeTracks` and `scrollY` live only in ArrangeView. Nothing writes them to the edit, and `changeListenerCallback (&project)` only calls `attach()`. The zoom and the place in the song are not restored either.
- Fix: keep both on the track (`track->state` properties `maxHeight`, `maxClosed`, no undo) and read them in rebuildTracks; zoom, start and scrollY as properties of the edit's state, written on save. In `attach()`, when `getEditPtr()` is another edit than last time:
  clear heights, collapsed and the marquee, scrollY = 0, then read the edit's own.

### arrange-15 [MEDIUM] [CONFIRMED] Main.cpp:14808-14820, 14745-14806 - Cut Section, Insert Silence, Paste Time and Duplicate Time leave the song sections and the chord track where they were
- Steps: sections on the Arrange lane and chords on the chord lane, a cycle over the intro, Cut Section Between Locators. Clips, automation, markers and tempo move left; "Verse", "Chorus" and the chords stay, now over other music.
- Why: these use the engine's `deleteRegionOfTracks` / `insertSpaceIntoEdit`, which do not know MAXARRANGER and the chord list. Only Arranger.h itself calls `shiftSections` / `shiftChords`.
- Fix: read the range in beats before the edit (sb, lb). Insert / paste: after it `Arranger::shiftChords (e, sb, lb); Arranger::shiftSections (e, sb, lb);`. Cut: `Arranger::takeChords (e, sb, sb + lb, true); shiftChords (e, sb + lb, -lb);`, remove the sections wholly inside,
  shorten the ones cut, then `shiftSections (e, sb + lb, -lb)`.

### arrange-16 [MEDIUM] [CONFIRMED] TempoTrack.h:110-118, 131-137 - a click on the tempo lane near the song's start puts a second tempo on bar 1 that replaces the song's tempo
- Steps: view at the start of the song, click once in the Tempo lane within the first half beat, not on the point. The song's tempo is now what the click's height says; the first point still shows the old value. With a small movement the new point stands at beat 0.25. The same on top of
  any other point: click over or under it, two tempos on one beat.
- Why: an empty click inserts at `snapBeat (e.x)`; `TempoSequence::insertTempo` (207-217) adds a point without looking whether one stands on that beat (insertTimeSig does look), and the later one counts.
- Fix: before inserting: `for (i ...) if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 0.01) hit = i;` and insert only when still < 0. Also: a plain click here changes the whole song's tempo, while a click in the four other lanes only moves the playhead. Better a double-click (or
  the right-click item that is there) to add, a click to locate.

### arrange-17 [MEDIUM] [CONFIRMED] Arrange.h:4456, 4485 - Cmd + drag over an audio track's empty lane makes a MIDI clip on it
- Steps: Cmd + drag in the empty part of a vocal track, for instance to add clips to the selection with the rubber band: an empty MIDI region appears on the audio track. The band's own `additive` test for Cmd is reached only on a bus lane.
- Why: `canDrawMidi()` accepts every AudioTrack that is not a bus. The double-click and the menu check for an instrument since 24 December ("an audio track got an empty MIDI clip"); this third way was left.
- Fix: `canDrawMidi()`: also `&& TrackHelpers::isInstrumentTrack (*track)`. Then Cmd + drag on an audio track is the adding rubber band the code already has.

### arrange-18 [MEDIUM] [CONFIRMED] Clipboard.h:267-269, Arrange.h:4546 - Paste with a folder selected puts the clips on the first track of the project
- Steps: copy a clip, right-click in a folder's lane > Paste here (or click the folder's header, Cmd+V). The clip lands on track 1, perhaps far off the screen, over what is there.
- Why: `selectedAudioTrack()` is null for a folder and the fallback is `tracks.getFirst()`.
- Fix: for a folder the first audio track inside it; with none (or nothing selected) a new audio track after it. Grey "Paste here" when `MaxClipboard::get()` is not a clip list.

### arrange-19 [MEDIUM] [CONFIRMED] Main.cpp:15687-15706, 12541; Arrange.h:5662, 5893 - with "layers" off, paste, duplicate and drop still lay a clip over another, and both sound
- Steps: More > "Overlapping clips play together" off. Paste, Cmd+D or drop a file onto a place with a clip: both play, and the lower one is hidden, since the lane shows no rows in this mode.
- Why: the setting says "off: a clip put over another cuts the part under it", but `cutUnder` is called only after a mouse move and Move to Track Above / Below. RegionTools::move ("Move Clips to Playhead", "to Selected Track") does not call it either.
- Fix: make `ArrangeComponent::cutUnder` public and call it at the end of pasteClips' caller, Cmd::duplicate, placeFiles / dropMidi and the RegionTools moves with the new clips and `keep = {}` (inside the same undo step).

### arrange-20 [MEDIUM] [CONFIRMED] Arrange.h:2642-2651, 3019-3024 - a click in a clip's upper band removes the range from the screen but not from the project
- Steps: draw a time range in the band under a clip's name, click there once (the range disappears). Render > range "selection" still renders the old range, and Play from selection can start there. The same after Delete with a marquee (Main.cpp:12350).
- Why: the press already calls `view.clearMarquee()`, so on release `view.hasMarquee()` is false and the two `maxMarquee...` properties are never removed. RenderDialog.h:1030 and TopBar.h:1049 read the properties.
- Fix: the one clearing function of arrange-2, used in the press, in deleteMarqueeRange and on release.

### arrange-21 [MEDIUM] [CONFIRMED] Main.cpp:14676-14695 - Z zooms back instead of to the newly selected clip
- Steps: select clip A, Z. Scroll on, select clip B, Z: the view jumps back to where it was before A, not to B.
- Why: `zoomBackStart >= 0` alone decides; it is not dropped when the view or the selection changed.
- Fix: keep the range that was zoomed to (s, en); go back only when the same range is asked for again and the view still shows it, else zoom to the new one and keep the first back position.

### arrange-44 [MEDIUM] [CONFIRMED] Automation.h:450-460 - Undo of a moved automation point is not shown: the lane keeps the new line
- Steps: stopped, drag an automation point, Cmd+Z. The sound is back at the old value, the line and the point still stand at the new place until something else redraws the lane.
- Why: `AutomationLane::timerCallback` repaints only when the parameter or the NUMBER of points changed; the pulse after an edit runs the same function. TrackLane::valueTreePropertyChanged (Arrange.h:4676-4687) has no case for a curve's points, and Cmd::undo repaints nothing. The same for a
  point moved by Max AI or by a tempo change.
- Fix: keep `int64 lastHash` and compare `UI::treeHash (param->getCurve().state)` as well.

### arrange-45 [MEDIUM] [CONFIRMED] Arrange.h:4126 - "Open in <external editor>..." in a clip's menu opens Max Studio's own editor
- Steps: an external editor is chosen, right-click an audio clip > "Open in RX...": the built-in audio editor opens (or Melodyne on a Melodyne clip).
- Why: the item calls `onOpen`, the double-click's function (openClip, Main.cpp:12203). The fix of 24 December (main2-15) went into Cmd::externalEdit only.
- Fix: a callback `onExternalEdit` in ClipView (`ArrangeComponent::onExternalEdit` exists already, unused), set in Main to `ClipProperties::openInEditor (project, &clip, 0)`.

### arrange-22 [LOW] [CONFIRMED] Arrange.h:2782-2790 - stretching a looped MIDI clip (Option + drag its end) scales the notes but not the loop
- Steps: a MIDI clip with Loop on (inspector), 1 bar of notes looped over 4. Option + drag to twice the length: the second half of the notes falls outside the loop and is silent.
- Why: only notes, length and offset are scaled; `loopStartBeats / loopLengthBeats` stay (audio scales them in setSpeedRatio).
- Fix: keep the loop range at the press; at the release `mc->setLoopRangeBeats ({ start * ratio, length * ratio })` with the notes, for each step also in the drag.

### arrange-23 [LOW] [CONFIRMED] Arrange.h:5050, 6170-6177 - the wheel cannot reach the "+" under the last track
- Steps: more tracks than fit, wheel to the end: the list stops with the last track at the bottom edge. The "+" and the empty space for "drop a file here = new track" can be reached only with the scroll bar, and the next wheel step jumps back.
- Fix: line 5050: `jmax (0, totalHeight + vScrollExtra - laneArea.getHeight())` (the scroll bar's own limit).

### arrange-24 [LOW] [CONFIRMED] Arrange.h:5071-5077 - a file dropped on the ruler or a global lane can land on a track scrolled away behind it
- Steps: scroll the tracks down, drop a file on the Markers lane: it goes to the hidden track whose (negative) place is there. Dropped on the headers when the view is not at the start, it lands before the visible part.
- Fix: in trackAtY: `if (y < laneArea.getY() || y >= laneArea.getBottom()) return nullptr;`, and in dropFiles / dropMidi `jmax (0, x - laneArea.getX())`.

### arrange-25 [LOW] [CONFIRMED] Arrange.h:34, 1669, 4375 - "Show automation" on a folder opens an empty strip
- Steps: right-click a folder > Show automation: 74 px, a parameter list in the header, no line to draw.
- Why: `automationHeight` looks only at the property, the lane is made only for an AudioTrack, and `Cmd::toggleAutomation` sets the property on any track.
- Fix: leave the item out for folders and skip them in toggleAutomation (a folder's level automation would be better; it needs its own lane).

### arrange-26 [LOW] [CONFIRMED] GlobalTracks.h:39 - the key shows "Cm" when the project has none
- Steps: a new project: the Signature lane and the piano roll say Cm, but a clip's menu says "Follow project key (set the project key first)" and is greyed.
- Fix: in SignatureLane show "Key ..." when `! e.state.hasProperty ("maxKey")` and tick nothing in showKeyMenu.

### arrange-27 [LOW] [CONFIRMED] Arranger.h:174-179, 279-313, 450 - a section dropped into the middle of another one lies over it
- Steps: drop a 4-bar Break in the middle of a 16-bar Verse (more than 2 bars from its ends). The music is inserted there, but the Verse keeps its 16 bars and the two sections overlap on the lane.
- Why: `shiftSections` moves only sections that start at or after the place. A section that spans it is neither split nor made longer.
- Fix: in moveSection / duplicateSection before shiftSections: a section with start < dest < end gets `len += lb` (or is split in two).

### arrange-28 [LOW] [CONFIRMED] GlobalTracks.h:153-183 - Cancel in the name window of a new marker leaves the marker
- Steps: double-click in the Markers lane, Escape: "Marker 3" stays.
- Fix: `rename (m, bool isNew)`; on r == 0 and isNew `keep->removeFromParent()`.

### arrange-29 [LOW] [CONFIRMED] Arrange.h:2740 - dragging an existing crossfade begins again from nothing
- Steps: a 500 ms crossfade, grab its corner and pull it a little wider: at the first pixels it is a few milliseconds long.
- Why: the length is `|distance| * 2`, without the length it had at the press.
- Fix: keep `startOverlap = max (0, left.end - right.start)` at the press; length = `jmax (0, startOverlap + 2 * d)`, d counted outwards.

### arrange-30 [LOW] [CONFIRMED] Arrange.h:918-929 - Input Monitoring in the header does nothing on a track without an input, and switches every track of the same input
- Why: the loop runs over inputs that target this track; with none nothing happens and nothing is said. The monitor mode belongs to the device, so another track on the same input changes with it.
- Fix: no input: `project` status "Choose an input for this track first"; the tooltip should say that it holds for the input, not for the track.

### arrange-31 [LOW] [CONFIRMED] Main.cpp:15655 - W on a mixed selection swaps the clips' mutes
- Steps: of four takes one is unmuted; select all, W: three sound, one is silent.
- Fix: all take one state: muted when any selected clip sounds, else unmuted.

### arrange-32 [LOW] [CONFIRMED] Main.cpp:15721-15724 - Select All also takes clips on tracks hidden in the Track Manager
- Steps: hide a track, Cmd+A, Delete: its clips are gone too, unseen.
- Fix: `if (TrackVis::inArrange (*t))` for the track and its parent folders.

### arrange-33 [LOW] [PLAUSIBLE] Arrange.h:1321-1331 - a track name being typed when its header is rebuilt away can crash
- Why: `ed` is a child that nobody owns, and its callbacks hold `this`. When the header is deleted (the track removed by Max AI, or a project change), the editor lives on, loses the focus, posts `focusLossMessageId`, and `commit` then uses the deleted header.
- Fix: `commit` and the escape through `Component::SafePointer<TrackHeader>` and keep the track as `te::Track::Ptr` in the lambda.

### Gaps (what he needs every day and other DAWs have)

### arrange-34 [GAP] [CONFIRMED] Arrange.h:2712-2724 - a time range across tracks cannot be drawn where the tracks are full
- Steps: stems from bar 1 to the end: there is no empty lane to start Option + drag from; the band inside a clip only selects on its own track. So "bars 33-41 of all stems" cannot be marked with the mouse.
- Fix: in Mode::select take the tracks as the lane does: `if (auto* tl = dynamic_cast<TrackLane*> (getParentComponent()); tl->tracksBetween) for (auto* t : tl->tracksBetween (e.getMouseDownScreenY(), e.getScreenY())) view.marqueeTracks.insert (t->itemID);` and repaint all lanes.
  Also a range over a closed folder: put the ids of its sub-tracks in, now the folder's own id is stored and Delete does nothing.

### arrange-35 [GAP] [CONFIRMED] Arrange.h (all drags) - nothing scrolls while dragging to the window's edge
- A clip, a trim, the rubber band, a time range, the cycle and a track header stop at the edge of the view. There is no edge scroll anywhere in Arrange.h.
- Fix: one timer in ArrangeComponent (30 Hz while a drag runs): mouse within 24 px of laneArea's edge -> move startSec / scrollY and send the drag again (`beginDragAutoRepeat (33)` in the mouseDown handlers does the second part). Clip drags must count from the time under the mouse at the
  press instead of from pixels (`getDistanceFromDragStartX`).

### arrange-36 [GAP] [CONFIRMED] Main.cpp (commands) - no key moves the selected clips a little
- Left / Right select, Option + arrows slip the contents, Ctrl+Option+Cmd + arrows change the track. There is no nudge of a clip by a grid step or by milliseconds, the daily tool for vocal doubles.
- Fix: two extras "Nudge Clips Left / Right" (one grid step) and two fine ones (10 ms): `c->setStart (start + d, false, true)` for the selection in one transaction, limited so that none goes before 0, then cutUnder.

### arrange-37 [GAP] [CONFIRMED] Arrange.h:5055-5069 - no sign of where a dragged file will land
- ArrangeComponent has no fileDragMove / itemDragMove: no line, no outline, no lit track, though the drop snaps to the grid. Files that cannot be read and folders are skipped without a word (5540-5546).
- Fix: use `clipGhost`: in both move callbacks one box at the snapped time on trackAtY (y) (under the last track when null), hidden on exit / drop. A status line "2 files skipped: not audio".

### arrange-38 [GAP] [CONFIRMED] Automation.h:238-300 - automation points can only be moved one at a time
- No range of points can be selected, moved, scaled, copied or deleted; no typed value; one lane a track. A right-click on a point deletes it at once, although Mouse Actions calls it "Open the line menu".
- Fix, first step: take the time range (arrange-34) into the lane: a drag of the line inside it moves all points in it by the same amount (with edge points as in Arranger::fixJoints), Delete clears them. Right-click on a point: a menu with "Value..." and "Delete".

### arrange-39 [GAP] [CONFIRMED] Arrange.h:2822-2832 - a MIDI clip's left edge cannot be pulled out before its first content
- `newStart` is limited to `start - offset`, right for audio; for MIDI it means an upbeat cannot be added in front of a clip.
- Fix: for a MidiClip without a loop, when the wanted start is earlier: at the release move all notes right by the missing beats (undoable, as the slip does), offset 0, start = wanted start.

### arrange-40 [GAP] [CONFIRMED] Arranger.h:393-421 - a section's length cannot be changed
- A double-click always makes 8 bars "Verse". There is no edge drag and no length field; a wrong length means remove and add again from a cycle. Bars are counted by the first time signature only (`beatsPerBar`, 431).
- Fix: within 6 px of a section's edge: resize to the nearest bar (up to the neighbour), property `lenBeats` (and `startBeat`) with undo.

### arrange-41 [GAP] [CONFIRMED] Main.cpp:12539, Clipboard.h:262-307 - pasting twice stacks the copies
- The playhead stays after a paste. Cmd+V twice puts two identical clips over each other: +6 dB, visible only as two rows.
- Fix: while stopped, set the playhead to the end of what was pasted (a setting, on by default).

### arrange-42 [GAP] [CONFIRMED] Arrange.h:964-980 - the volume in the track header shows no number
- Dragging it shows neither dB nor a tooltip (pan has its popup), so a level cannot be set by eye from the arrange.
- Fix: `volume.setPopupDisplayEnabled (true, false, nullptr)` and `textFromValueFunction` = `Decibels::toString (te::volumeFaderPositionToDB ((float) v), 1)`; for folders too.

### arrange-43 [GAP] [CONFIRMED] Arrange.h:2543 ff., EditNodeBuilder.cpp:1609 - clips on a frozen track can be edited and nothing is heard
- A frozen track plays its render; clips can still be moved, cut and muted, without a word that it has no effect until unfreezing.
- Fix: in ClipView::mouseDownStd (left button) and in the clip commands: when the track is `isFrozen (te::Track::anyFreeze)`, select only, and a status line "The track is frozen: unfreeze it to edit".

## Part 2 - inventory

"ok" = followed in the code to its end, no fault found. "n" = arrange-n.

### The arrange's own bar
| element | what it does | verdict |
|---|---|---|
| Edit / Functions / View menus | legacyMenu 1 / 4 / 2 | ok (items below) |
| Global tracks, Tall tracks | on / off; 120 / 62 px, clears single heights | ok |
| Automation | the selected track's lane | 25 for a folder |
| Word Stretch, Snap, Scroll in Play | command, tick follows | ok |
| Follow | page turn while playing | 5 |
| Tool menu, Cmd-tool menu | smart / pointer; the Cmd row of Mouse Actions | ok |
| More menu: ripple, layers, short fades, header buttons | settings | 19 for layers off |
| Grid menu | 1 bar ... 1/128 | 11 |
| Zoom to selection / whole song | Z / Shift+F | 21 / ok |
| Zoom sliders: drag, double-click | time, track height; reset | ok |

### Ruler
| element | what it does | verdict |
|---|---|---|
| click / drag below the strip | playhead, scrub | ok (not snapped, on purpose) |
| strip: draw, move, start, end, click | the cycle | ok; snaps to whole beats or more, 11 |
| Shift in the strip | free | ok |
| right-click: move, play, cycle start / end / on, marker | as named | ok |
| Mouse Actions: play from here, nothing | | ok |
| markers when their lane is off | shown | ok |

### Track header
| element | what it does | verdict |
|---|---|---|
| click, Cmd, Shift + click | select as in the Finder | ok |
| drag up / down | reorder | 8 for several; the line under an open folder means "after the folder"; no drop into a folder (the menu can) |
| drag the bottom edge | height of this track | ok, 14 |
| triangle | folder open / closed | 6, 14 |
| colour column | palette | ok |
| double-click | rename: Return, Escape, click away | ok, 33 |
| On / Off | processing off, undo ok | ok |
| M, S (Option: solo safe) | | ok; keys 9 |
| R (Cmd: record safe) | arm | 4 |
| Phase | polarity | ok |
| Freeze | | ok, 43 |
| I | monitor | 30 |
| A, parameter list | lane, shown parameter | ok, 25 |
| automation mode | Read / Touch / Latch / Write | 12 |
| volume: drag, double-click | level, 0 dB | 12, 42 |
| pan: drag, double-click | | 12 |
| wheel over volume / pan | scrolls | ok |
| number, icon, group badge, FROZEN tag, instrument name | follow | ok |

### Track header menu
| element | what it does | verdict |
|---|---|---|
| 24 colours, greys, "+", 4 strengths | selection and clips | ok |
| palette: Other colour, Random, Remove | | ok (24 Dec fix holds; Other colour starts from red, not the track's colour) |
| icons row, All icons, Add a picture, Automatic | the clicked track only, no Undo | 9 |
| Rename, New track below | | ok |
| Duplicate track | | 1, 9 |
| Plug-ins and routing: 5 items | copy / paste on the selection | ok |
| Move to folder, Out of | one track | 9 |
| Group | selection | ok |
| Freeze, Bounce, template, Header configuration | | ok |
| Show automation | | 25 |
| Delete track | | 9 |
| Header configuration rows (14) | show / hide | ok |

### Clip: mouse
| element | what it does | verdict |
|---|---|---|
| click, Cmd, Shift + click | selection | ok, 2 |
| drag (grid), Shift / Cmd (free) | move, group keeps its shape | ok, 35 |
| drag to another track, ghost | | ok |
| onto a global lane (5) | sections, marker, key, tempo, chords; the move is taken back | ok |
| band under the name: drag, click | time range | 34, 20 |
| left / right edge | trim, whole selection | ok; 39; audio can be pulled past its file's end (silence) |
| upper corner: fade in / out drag, double-click | | ok; only the clicked clip |
| lower corner: crossfade | | 29 |
| Option + click | cut | ok |
| Option + drag inside | slip | audio ok, MIDI 3 |
| Option + right edge | stretch | ok, 22 |
| Option + left edge | stretch, audio | ok |
| Option + Cmd + click, Shift+W | stretch marker | ok, 11 |
| Word Stretch: click, Shift + click, drag, double-click, Option + click | markers | ok |
| take envelope: click, drag, Option, double-click | points | ok |
| "+ FX" / "FX n" chip | clip plug-ins: open, bypass, remove, add | ok |
| gain / pitch badge double-click | reset | ok |
| double-click | editor, Melodyne, piano roll, rack | ok |
| Mouse Actions: copy and move, time only, tracks only, nothing | | ok |
| Escape during a drag | nothing: a drag cannot be given up, only undone | not judged a fault |

### Clip: menus
| element | what it does | verdict |
|---|---|---|
| Split at playhead, Reverse, Delete | | 10 |
| Render selected clips, Auto FX items, Make unique | | ok |
| Take envelopes (3), Reset all | | ok |
| Clip FX | | ok |
| Match to Reference, Back to the original | | opens; the window not looked at |
| Takes: choose, Comp, Explode, Delete unused | | ok, 7 |
| Channels (5) | | ok |
| Warp & follow: analyse, tempo, key, chords, grid 100 / 50, clear, project tempo, project key, modes | | ok; key 26 |
| Open in external editor | opens the built-in editor | 45 |
| Item part (gain, pitch, quantize, normalise, strip silence, stems ...) | on the selection | ok; the windows not looked at |
| fade menu: 4 curves | | 13 |
| fade menu: length (10), tape, remove | | ok ("1 bar" = 4 beats) |
| crossfade menu: 4 curves, length, remove | | 13 / ok |

### Empty lane and the space under the tracks
| element | what it does | verdict |
|---|---|---|
| click | deselect, clears the range | ok |
| drag, Shift + drag | rubber band | ok, 35; not from under the last track |
| Cmd + drag | draw MIDI | 17 |
| Option + drag | time range on tracks | ok, 34 |
| double-click | 1 bar MIDI on an instrument | ok |
| menu: New MIDI clip, Paste here, Select all, playhead, marker | | ok, 18 |
| under the tracks: click, menu | | ok |
| "+" button | New tracks | 23 |
| playhead line drag | | ok |
| wheel: plain, Shift, Cmd, Option | scroll, zoom | ok, 23 |
| scroll bars | | ok |

### Drops
| element | what it does | verdict |
|---|---|---|
| one audio file on a track / under them | clip / new track | ok, 24, 37 |
| several: 5 ways, OK, Cancel, Return, Escape | | ok |
| MIDI files | instrument track | ok |
| from the browser | the same | ok, 37 |
| tempo / key after a drop | in the background | ok |
| audio on an instrument track or a bus | accepted | not proved: whether the instrument lets it through depends on the plug-in |

### Global tracks
| element | what it does | verdict |
|---|---|---|
| bar: click, dots, right-click | fold, choose lanes | ok |
| "+" of each lane | at the playhead | ok |
| Markers: click, drag, Cmd, double-click, menu (add, rename, delete) | | ok, 28 |
| Signature: chip, right-click, remove, key menu | | ok, 26 |
| Tempo: click, drag, Shift, Option, double-click, menus (add, jump, ramp, remove) | | 16, else ok |
| Arrange: click, double-click | | ok, 40 |
| Arrange: drag, Option + drag | move / copy the music | ok, 27; tempo and signature changes inside stay where they are |
| Arrange menu: from cycle, at playhead, rename, select, cycle, duplicate, delete, marker only | | ok |

### Automation lane
| element | what it does | verdict |
|---|---|---|
| click, drag, Shift, Cmd, Option + click, double-click | point | ok, 38 |
| right-click on a point | deletes it | 38 |
| menu: 5 shapes, clear, steps, smooth, hide | | ok |
| the line after Undo of a moved point | stays at the new place | 44 |

### Comp Takes, Batch Fades
| element | what it does | verdict |
|---|---|---|
| comp: drag over a take, click a take | | 7 |
| Batch Fades: 3 times, shapes, slope, place, two switches, 3 presets, Cancel, Apply | | ok |

### Commands and other files of the area
| element | what it does | verdict |
|---|---|---|
| Copy, Cut, Delete | | 2 |
| Paste | | 18, 19, 41 |
| Duplicate (Cmd+D) | next bar, keeps Melodyne | ok, 19; does nothing with only tracks selected |
| Split, Hear only this clip, Glue | | ok |
| Mute | | 31 |
| Clip gain, pitch, octave, reset | | ok |
| Slip left / right (keys) | | ok |
| Move to track above / below | | ok |
| Arrows, Shift + arrows, Select all / following | | ok, 32 |
| Edit > Select (10), Trim (5), Move (4) | RegionTools | ok, 19 |
| Copy / Paste / Duplicate time, Cut section, Insert silence | | 15 |
| Ripple off / track / all | | ok |
| Next / previous take, grid line, bar, marker, transient | | ok; grid line 11 |
| Cycle the selection, Loop to marquee | | ok; the second says nothing without a range |
| Track copy / paste: 3 choices | | 1, else ok |
| Mix snapshots | audio tracks and master; folder levels are not in them | for the mixer part |
| PluginWatch, Everyday (awake, disk, interface back) | | ok |
| Peak files | made in the background | ok |
