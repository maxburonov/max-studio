Read: src/Main.cpp 1-8200. Skipped: 731-5263 (one single lambda of `MAXSTUDIO_SHOT` test hooks; only its bounds and its last lines checked), 6863-7051 (monkey test) and 7780-8200 (runSelfTest) looked through only as test code. Followed into: RenderDialog.h (render), AutoFxDialog.h (restore, listen), UnusedAudio.h, QuickFX.h, SettingsCore.h, PluginWindow.h, Project.h (wakeForPlay), and the engine's Renderer, NodeRenderContext, EditNodeBuilder, TrackMutingNode, Clip, MidiClip, Edit. Nothing was built or run: every finding is from reading.

### main1-1 [HIGH] [CONFIRMED] Main.cpp:7495 - Glue replaces audio clips with silence when their track is muted, not among the soloed ones, or routed to another track
- Steps: (a) solo track A, select two audio clips on track B, Cmd+J; or (b) mute the track first; or (c) set the track's output to another track (channel strip / Routing "-> track"), then glue two of its clips. The status says "Glued into 1 clip"; the new clip is silent and the originals are gone (Undo brings them back, if it is noticed in time).
- Why: 7508-7525 render only this track with `checkNodesForAudio = false` (7524), so an empty or muted graph is not an error. Mute / solo: the render graph wraps each track in a `TrackMutingNode` (tracktion_EditNodeBuilder.cpp 1604, 1688) that follows `shouldBePlayed()` = not muted and, with any solo on, soloed (tracktion_Track.cpp 194-200). Routed: `createNodeForEdit` skips every track with a destination track (tracktion_EditNodeBuilder.cpp 2216-2220) and the destination is not in `tracksToDo`. In all cases a file is written, `out.existsAsFile()` passes (7526), and 7531 removes the clips. The engine's other `renderToFile` overload uses `FreezePointPlugin::ScopedTrackSoloIsolator` for mute / solo (tracktion_Renderer.cpp 694); the overload called here does not.
- Related: a muted audio clip among the selected ones is removed too (7531) although it was not rendered; glueMidi has a rule for this (7396-7402), glueAudio has none.
- Fix: put a `ScopedTrackSoloIsolator` round the render (it handles the track's own mute and other tracks' solo; a muted parent folder still needs handling), set the output to the default device for the render and put it back, and before 7531 refuse ("the render came out silent") when the file's peak is zero while an unmuted source clip has sound.

### main1-2 [HIGH] [CONFIRMED] Main.cpp:5783 - Bounce in Place mutes or deletes neighbouring clips that were only partly rendered
- Steps: clip A 0-10 s and clip B 9.5-20 s on one track (crossfade). Select only A, Bounce in Place. B is muted as a whole ("Is deleted": removed), but the file holds only 0-10 s: 10-20 s of B is no longer heard.
- Why: the range is the union of the SELECTED clips (5703-5710); 5783 then takes every clip that `overlaps (range)`, which is true for any overlap (tracktion_TimeRange.h 267), and 5784 mutes / removes it whole.
- Fix: act on selected clips and on clips fully inside the range; leave a clip that sticks out alone, or split it at the range's edge first.

### main1-3 [MEDIUM] [CONFIRMED] Main.cpp:5724 - Bounce in Place of a muted (or not soloed) track gives a silent file; of a track routed to another track it always fails
- Steps: (a) solo another track, select a clip on this one, bounce: a silent clip on the new track, the original clip muted / deleted. (b) a track whose output is another track: "Bounce failed ... Didn't find any audio to render".
- Why: same graph rules as main1-1. `checkNodesForAudio` is on here, so the routed case (no node) is caught as an error (tracktion_NodeRenderContext.cpp 94), but a muted track's node still reports audio, so (a) goes through.
- Fix: the same isolator and temporary default output round `RenderView::render` (5745), put back like the plug-in switches at 5746.

### main1-4 [MEDIUM] [CONFIRMED] Main.cpp:6542 - switching Snap puts the grid back to the Settings value; switching Follow puts the track height back
- Steps: choose 1/32 in the grid menu (or by its key), then press the Snap shortcut: the grid is 1/4 again (default of `edit.grid`). Likewise "tall" tracks on the arrange bar, then F (Follow): the tracks are 62 px again.
- Why: the grid choices write only `arrange.view.gridBeats` (398, 14653); `toggleSnap` sets `edit.snap` (15030), whose listener `applyGrid` (6550) also sets `gridBeats` from `edit.grid` (6545). `toggleAutoScroll` sets `view.follow` (15103), whose listener `applyView` (6549) also sets `defaultTrackH` (6539); "tall" writes only the view (415).
- Fix: one listener per key: `edit.snap` sets only `snap`, `view.follow` only `autoScroll`.

### main1-5 [MEDIUM] [CONFIRMED] Main.cpp:5854 - the Auto FX preview starts before the song and stays ahead of it
- Steps: a project with plug-in latency on tracks or master, Auto FX, Listen: the FX are heard early against the vocal, by the graph's latency plus the time Play takes to start. With Cycle on, the song jumps back and the FX play on.
- Why: `autoFxPlayer.set` (5854) makes the audio callback play at its next block, while `wakeForPlay()` (it can rebuild the graph) and `tr.play()` come after it (5855-5856). The player counts its own samples (5827) and is never set against the transport again; it is a separate device callback, so the engine's latency compensation does not reach it. The size on his projects was not measured.
- Fix: in the callback, take the position from the transport's audible time (an atomic written by the engine) minus the job's start, silent while the transport stands; or at least call `set` after `play` and correct the position when it is off by more than a few ms.

### main1-6 [MEDIUM] [CONFIRMED] Main.cpp:5389 - "Save Track as Template" can store old settings of third-party plug-ins
- Steps: put an external plug-in on a track, turn its knobs, leave its window open, Save Track as Template before any save / recovery copy. A new track from the template has the plug-in's earlier (or default) settings.
- Why: an external plug-in's state reaches the tree only in `flushPluginStateToValueTree` (tracktion_ExternalPlugin.cpp 1115): on save / recovery (Project.h 870, 876, 1483) or when its window closes (PluginWindow.h 1045). `templateStateOf` copies `t.state` (5378) with no flush; ChainClipboard.h 51 / 54 / 136 and the bounce (5767) do flush first.
- Fix: in `saveTrackTemplateTo`, `for (auto* p : t.pluginList) p->flushPluginStateToValueTree();` before the copy.

### main1-7 [MEDIUM] [CONFIRMED] Main.cpp:5304 - Export MIDI writes a looped MIDI clip only once
- Steps: a 1-bar drum clip looped to 8 bars, File > Export MIDI: 1 bar of notes, 7 empty bars. With a loop start other than 0 the notes are also shifted.
- Why: `getSequence()` holds the source notes once; the passes come from `getSequenceLooped()` (tracktion_MidiClip.cpp 263), which glueMidi uses (7406) and the export does not.
- Fix: `auto& seq = mc->isLooping() ? mc->getSequenceLooped() : mc->getSequence();`, the rest unchanged.

### main1-8 [MEDIUM] [CONFIRMED] Main.cpp:5750 - Bounce and Glue over several tracks need one Undo per track
- Steps: select clips on three tracks, Bounce in Place (or Cmd+J), Cmd+Z once: only the last track comes back, while the message says "(Cmd+Z undoes it)".
- Why: `beginNewTransaction` is inside the per-track loop (5750; 7430 and 7530, called per track from 7364).
- Fix: open the transaction once, at the first track that succeeds. In the bounce the next render runs between two tracks and the engine's idle timer can start a new transaction there, so render all files first, then edit.

### main1-9 [MEDIUM] [CONFIRMED] Main.cpp:7432 - gluing MIDI clips drops their clip gain
- Steps: MIDI clip gain down 6 dB (clip gain command), select it with the next clip, Cmd+J: the part plays at the old, louder level.
- Why: the clip gain command sets a MIDI clip's own volume (11913 on); glueMidi copies pitch, raw velocity and time (7412) into a new clip at 0 dB and sets only its colour and mute (7434-7435).
- Fix: all clips at the same gain: set it on the new clip; else scale each note's velocity by its clip's gain.

### main1-10 [MEDIUM] [CONFIRMED] Main.cpp:6346 - "Auto FX: another FX here" can use the analysis of another range after Undo
- Steps: Auto FX on the verse, Create; Auto FX on the whole vocal, Create (replaces it); Cmd+Z (the verse folder is back); right-click one of its clips > another FX here: the clip is replaced by one made from another phrase, placed from the other range's start.
- Why: `autoFxJobs[id] = job` (6326) is not undone; 6347 checks only that the track is the same, then `phrase` (6360) and `job.start` (6381) are used with the wrong job.
- Fix: also require `abs (job.start - maxAfxStart) < 0.01` and the same for the end, else prepare again (6349).

### main1-11 [MEDIUM] [CONFIRMED] Main.cpp:6097 - Auto FX opened again at another device rate plays and writes the old FX at the wrong pitch and speed
- Steps: Auto FX made at 48 kHz; later the interface runs at 44.1 kHz; open Auto FX on the same vocal and press Create (or Listen) without changing anything.
- Why: `eventsFromFolder` reads the file's samples as they are (6095-6097, a 48 kHz file) into an event that is taken to be at `job.source->sampleRate`, which is the device's rate now (5900, 5983); `restore` shows these events and Create writes them with that rate (6261). Changing a setting in the dialog rolls new FX and avoids it.
- Fix: resample from `r->sampleRate` to `sr` when they differ.

### main1-12 [MEDIUM] [CONFIRMED] Main.cpp:5523 - Clean Unused Audio can list files that another version of the project still uses
- Steps: a folder with "Song v1.maxs" and "Song v2.maxs"; v1 uses "Vocal & Adlib.wav" (or a name with a Cyrillic or other non-ASCII letter), v2 does not. Open v2, Clean Unused Audio, Move to Trash: v1 has lost its file. Files changed in the last 24 h are kept.
- Why: the other project files are searched as raw text for the plain file name (UnusedAudio.h `scan`), but JUCE writes `&` as `&amp;` and every non-ASCII character as `&#NNNN;` (juce_XmlElement.cpp 218-256), so the name is not found. The open project is compared unescaped and is right.
- Fix: parse each project file (`parseXML`, then the attribute strings), or also search for the escaped form of the name.

### main1-13 [LOW] [CONFIRMED] Main.cpp:5760 - Bounce with "With volume and pan" off loses the volume automation
- Steps: that switch off, a track with volume rides, bounce: the new track has one fixed fader value.
- Why: the fader is left out of the file (5742) and only `getVolumeDb()` / `getPan()` of the moment are copied, not the curves.
- Fix: copy the volume plug-in's state with its automation curves, as 5768 does for the effects.

### main1-14 [LOW] [CONFIRMED] Main.cpp:6849 - F7 on a track without MIDI clips adds an empty MIDI clip, on a vocal track too
- Steps: select a vocal (audio) track, F7: a one-bar MIDI clip is put over the audio. It has no undo step of its own, and in 3/4 or 6/8 it is not on a bar (4 beats are assumed, 6854-6856).
- Why: `selectedAudioTrack()` is any audio track (Project.h 138); there is no instrument check, `beginNewTransaction`, or time signature.
- Fix: only on instrument tracks; open a transaction; use the signature's numerator.

### main1-15 [LOW] [CONFIRMED] Main.cpp:7076 - the Quick FX window forgets its place on a screen to the left
- Steps: put Quick FX on a monitor left of the main one, restart, open it: it is at the top right of the main window again.
- Why: the constructor restores negative places (QuickFX.h 961, the 0.1.161 fix), then 7076 takes any saved X below 0 as "never saved" and moves the window.
- Fix: test whether the key exists, or use the constructor's -100000 as the "not saved" value.

### main1-16 [LOW] [CONFIRMED] Main.cpp:5286 - Export MIDI writes only the first time signature
- Steps: a song that goes from 4/4 to 3/4, exported: the other program shows 4/4 bars to the end.
- Why: only `getTimeSig (0)` is written, and its denominator scales every beat (5278), so a change to /8 also moves the notes after it.
- Fix: one signature event per `getTimeSig (i)`, and quarter positions summed section by section.
