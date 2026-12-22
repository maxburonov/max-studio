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
