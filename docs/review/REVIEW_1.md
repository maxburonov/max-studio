# Code review, part 1 (2026-12-22): object lifetime and the arrange
88 000 lines, 114 files (Main.cpp 15 700, Arrange.h 5 700). Read by targeted scans + the code around each hit.

## A. Object lifetime
A1 FIXED 0.1.148 - CONFIRMED root cause of the user's 3 crash reports (0.1.138 / 139 / 143, ~MidiClip under
   ~AudioTrack): `MainComponent::aiNewTrack` (Track::Ptr, the track a Max AI / Rebuild Song plan added) was never
   released when the project changed. The old project's track then died later - in Rebuild Song's `beginUndo`
   (`aiNewTrack = nullptr`, the lambda named in the 0.1.139 report) or at quit in ~MainComponent (the other two) -
   after its Edit was gone. Now released in `onEditAboutToChange`.
A2 PATTERN (structural): 30+ members hold Track::Ptr / Clip::Ptr (list: grep "::Ptr [a-z]*;" src). Every one must be
   released by hand in `onEditAboutToChange`; one forgotten = a crash much later, far from the cause. Released today:
   strips, mixer, rack, piano roll, audio editor, dialogs, ARA panel, smart controls / inspector, KK, Auto FX, aiNewTrack.
   Proposal: holders store `te::EditItemID` and look the object up when used (findTrackForID / findClipForID), or one
   `ProjectRefs` registry that clears every registered holder itself - so a new holder cannot be forgotten.
   Still to check one by one: ChordPad::Keyboard::playing, TrackManager::listed / renaming (tool window - is it closed
   on a project change?), Comping / CompEditor track, Automation lane track, Arranger pieces, GridToAudio clip.
A3 Raw `te::Clip*` / `te::Plugin*` / parameter pointers kept during a drag (GlobalTracks dragging / hover,
   SmartInspector dragParam / dragSend, Routing dragSend, ChannelStrip draggingSend): dangle if the object is deleted
   while the mouse is down (Undo by key, a remote surface). Low risk; fix = Ptr / SafePointer or clear on tree change.
A4 Delayed calls: 136 `callAsync / callAfterDelay ([this ...` in Main.cpp - 120 are test hooks, 16 are app code on
   MainComponent (lives as long as the app: fine). Outside it: QuickActions.h 3, Project.h 3, Reference.h,
   MaxVoicePlugin.h, MaxGuide.h, Arrange.h 1 each - to be read (a window that can close before the call fires).
A5 juce `Timer::callAfterDelay` re-enters when a command runs its own message loop (the render progress window):
   seen in the test driver. Any app code that chains callAfterDelay around a render has the same risk.

## B. Arrange
B1 FIXED 0.1.146 - zoom could become 0 or negative (Zoom to Fit in a narrow window) -> endless loop in Next /
   Previous Grid Line. Structural: `pxPerSec` is written in ~12 places, each with its own (or no) limit.
   Proposal: one `ArrangeView::setZoom()` that clamps; nobody writes the field.
B2 FIXED 0.1.147 - a group dragged to other tracks: every clip chose its own landing track (shape lost over folder /
   bus lanes); the ghost preview computed it separately. Now one `planTracks()` for both.
B3 OPEN - an audio clip's LOOPINFO bpm becomes NaN (seen in random runs; source not found; followTempo now refuses it).
B4 TO VERIFY ON THE MAC - trim, fade and crossfade drags open no undo step of their own (move, slip, stretch, split
   do). The engine's idle timer usually starts one; check: trim right after another action, one Undo must undo only
   the trim.
B5 The arrange repaints everything on every view change (`layoutTracks`: every lane + ruler + playhead; the Ruler
   also polls at 30 Hz) - the likely reason grid / items lag on zoom. Measure paint ms first.
B6 Overlaps: a clip dropped over another by a TRACK move cuts the other; a TIME-only move leaves both playing. Decide
   one rule (crossfade mode needs overlaps, so not changed blindly).

## Next parts
2: windows and dialogs (open / close / focus, Inspector freezes 2-26 s in his reports) - 3: drawing and zoom -
4: audio thread (allocations, locks) - 5: Main.cpp split into files by area.

## Fixed after "fix all" (0.1.149, 2026-12-22)
- A2 (part): Track Manager, Chord Pads and Routing windows are closed before the project changes (they kept its tracks).
  The general registry is still open; tool windows left open on purpose: Rebuild Song, Render, Settings, shortcuts.
- B1: `ArrangeView::changed()` now makes the view sane in one place (zoom finite and 0.05..20000, start >= 0, grid > 0).
- B3: source found in the engine - LoopInfo wrote bpm = 0 * 60 / 0 = NaN for a file read as 0 samples; `LoopInfo::setProp`
  never stores a non-finite number now (tracktion_LoopInfo.h, our change in the vendored engine).
- B4: trim / fade / crossfade drags open their own undo step ("Trim clip", "Fade", "Crossfade").
Still open: A3, A4, A5, B5 (zoom drawing - needs paint times from the Mac), B6 (overlap rule - the user's choice).

## Closed in 0.1.160 (2026-12-22 evening) - part 1 has nothing open
- A2: (a) every tool window is closed at a project change except a short keep-list (Settings, shortcuts, Mouse Actions, Big Clock, Performance,
  Rebuild Song, Render, Render Queue), so a new window cannot be forgotten; MIDI Controller Mappings had been left out until now.
  (b) `Project::guardHolders()`: right before the old project goes, every track and clip still held by something is named in perf.log ("HELD
  after the project was closed") and never freed - some memory lost instead of a crash. App test `holdertest`: nothing held in 3 rounds
  (with the tool windows, the mixer, playback); a track held on purpose is found and lets go without a crash.
- A3: the drag pointers are counted ones now (GlobalTracks, SmartInspector, Routing, ChannelStrip).
- A4: the calls outside Main.cpp read one by one: all safe.
- A5: fixed in the vendored JUCE (juce_Timer.cpp, LambdaInvoker): a delayed call runs once, also with a message loop inside (tested).
- B5: `bigperf` (60 tracks, Linux server, software drawing): an arrange frame 4.5-6.6 ms at 2 / 20 / 200 / 2000 px/s, scroll step 6.3 ms, mixer frame
  23.3 ms. On the Mac the slow part was the waveform outline (up to 373 ms a clip), replaced in 0.1.150; the Mac's log has no
  slow paint since, but he has not worked on a real project in it yet.
- B6: solved in 0.1.154 (one rule, `cutUnder`; only with Layer off).
- New: recovery copies / backups were written again every 2 / 5 minutes with nothing changed (Mac log: up to 219 ms of a held screen each); now only after a change.
- Part 4 (audio thread), a text scan of all process functions for allocations, locks, strings: nothing found; what they call was not followed.

## Part 2, windows and dialogs (0.1.161, 2026-12-23)
- FIXED: tool windows (Settings, Routing, Track Manager ...) come back at the place and size they had, only on a screen that is there.
- FIXED: dialogs not opened through showInWindow (a plug-in's plain controls, Grid to Audio ...) were not closed at a project change.
- FIXED: Quick FX came back off-screen after a screen was unplugged, and never on a screen to the left (negative places).
- CORRECTION to 0.1.160: MIDI Controller Mappings was already closed at a project change (closeAllDialogs took every tool window, Settings too). Now
  only Settings and the shortcut windows stay open.
- Selection drawing: a partly drawn clip counted as fully drawn in its new state (user 23:35, clips left unmarked) - fixed, `holdertest`.

## Found by tools/screencheck and by the rules drawn from it (0.1.162, 2026-12-23)
1 FIXED: a clip under 14 px wide could not be moved: every drag was a trim; a group of small hits was stretched out.
2 FIXED (user): a MIDI clip trimmed or split on the left showed its hidden first notes (the sound was right); a looped one showed only its first round.
3 FIXED: the inspector kept old Mute / Solo / volume when they were changed in the track header or the mixer.
4 FIXED: Settings, Routing, Chord Pads, Render, shortcuts did not close with Esc; nor any window whose search box had the keyboard.
5 Rule "hidden notes do not count", other places FIXED: a chord pattern made from a clip, chords from a clip, the notes Max AI reads, the inspector's note
  count; stretching a trimmed MIDI clip moved its notes (mouse and Max AI); Max AI quantized to the clip's start, not the song's grid.

## 0.1.163 (2026-12-23), from his Mac's log and tools/screencheck actions_edit.py (42 editing actions, 0 drawing faults)
1 FIXED (ours, since 0.1.155): the watch for new plug-ins read the plug-in folders on the screen's thread: 150 - 170 ms stops again and again.
2 FIXED: Undo after a trim, fade or crossfade left the first pixel of the drag behind.
3 FIXED: two clips joined by a crossfade were shown as two half-high layers; now one line.
4 FIXED (his picture 02:41): a long MIDI input name in the mixer was squeezed; "MIDI" is a heading in the menu now.
5 Confirmed on the Mac: recovery copies stop when nothing changes; no "HELD" line.
OPEN: 1 s stop when the playback graph is made from nothing (77 stretched clips); comping, warp, browser drag not checked by the tool yet.

## 0.1.164 (2026-12-23 03:08: "the DAW does not feel free")
Measured: his Mac's log of 02:38-02:42, a song playing: 60 - 146 of about 1 150 screen ticks a minute later than 60 ms (standing still: 3 - 8). Cause, read in JUCE's own source: macOS joins
all changed places of a window into one rectangle, so playhead + meters + clock = the whole window (3440 x 1345) drawn for each frame. Not visible on Linux.
- CHANGED: the main window is drawn by places (JUCE's own Metal way, JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS; only this window). Ours in the vendored JUCE: a time limit
  instead of waiting for ever, a full redraw after a picture that could not be shown, sRGB colours. Switch: Settings > Appearance, "Draw only what changed"; Option at the start.
  Known from the JUCE forum: drawing stopped after changing desktops (Tahoe 26.1, not always repeatable). NOT TESTED ON A MAC; compare "frames late" in perf.log.
- FIXED: the inspector followed up to 230 ms behind (looked 5 times a second); now 0 - 25 ms behind the rest (tools/screencheck/lag.py).
