Read (every line): src/RenderDialog.h 1-1544, RenderQueue.h, Resample.h, Stream.h, MasterTap.h, AudioDevicePanel.h, SettingsCore.h, SettingsCatalogue.h, SettingsWindow.h, TopBar.h, ActionList.h, MouseActions.h, QuickActions.h, ShortcutSheet.h, MacKeys.h, MacKeys.mm, ControlSurface.h, KompleteKontrol.h, Dash.h, Dialogs.h, TrackManager.h, UndoHistory.h, BigClock.h (all whole). Skipped inside them: the phone page's drawing script (Stream.h 217-310) and paint code were read only for values that steer logic. Followed into: engine tracktion_NodeRenderContext.cpp, Renderer.cpp / .h, EditNodeBuilder.cpp (track, submix, master, whole edit), TrackOutput.cpp, AudioTrack.cpp (freeze), AudioClipBase / Clip (speed), WaveNode.cpp (offset); src/Loudness.h, Plugins.h (Monitor), Project.h (load, idle tracks), PluginWindow.h (progress bar), Main.cpp (hooks, commands, shutdown). Nothing was built or run: all findings are from reading; no times or levels were measured.

### render-1 [HIGH] [CONFIRMED] RenderDialog.h:1074 - the stem of a track whose output goes to another track (a group / bus) is not written
- Steps: set the output of two vocal tracks to a bus track (channel strip, Routing or Track Manager "-> VOX BUS"), Render > "Stems: every track". No file for either vocal; at the end "Some files were not rendered: Didn't find any audio to render", without the track's name. Same for "Stems: selected tracks" and for "Selected tracks as one mix" when the bus is not selected too.
- Why: the job holds only the track itself (`bitsFor ({ t })`, 1074 / 984-997). `createNodeForEdit` skips every track with a destination track (tracktion_EditNodeBuilder.cpp 2215-2219), because the destination normally pulls it in; the destination is not in the job, so the graph is empty and tracktion_NodeRenderContext.cpp 94-98 fails. The other way round, a destination track with no clips and no "bus" role is not in the stem list at all (974), so the group's own processing is in no stem.
- Fix: for a stem, put the output of the job's own tracks on the default device for the render and put it back afterwards, as `BusFeed` does with "(none)" (1403-1409), unless the destination is in the same job. In 974 also take tracks that another track outputs to. Name the track in the error.

### render-2 [HIGH] [CONFIRMED] TrackManager.h:139 - freezing several selected tracks in the Track Manager reads freed memory (crash)
- Steps: Track Manager, select 3 tracks, click F on one of them. Freezing the first track takes longer than 250 ms.
- Why: `clickCell` walks `listed` with a range-for and calls `set` -> `setFrozen` (121). The engine freezes at once (tracktion_AudioTrack.cpp 863, 1085-1133), and the render shows our progress window, which runs its own message loop (PluginWindow.h 1277-1296). The 4 Hz timer (242) runs in that loop and calls `refresh()`, which clears and refills `listed` (57, 70): the outer loop goes on over the old storage. `clickHead` works on a copy (150-155) and is safe.
- Fix: in `clickCell` copy the affected tracks into an `Array<te::Track::Ptr>` first and loop over that; also skip `refresh()` in the timer while a change is being applied.

### render-3 [MEDIUM] [CONFIRMED] RenderDialog.h:967 - with a Solo on, "Stems: every track" writes silent files for all other tracks; muted tracks give silent files too
- Steps: solo the lead vocal, forget it, Render > "Stems: every track". Every file is written, all but the vocal are silent, and nothing is said.
- Why: neither `sourceTracks` nor `run` looks at mute / solo. In the graph a track's `TrackMutingNode` follows `shouldBePlayed()` (not muted, and soloed when any solo is on; tracktion_TrackMutingNode.cpp 26, 43-46). The node still reports audio, so the "no audio" check passes, and `checkRendered` (1418) looks only for clipping and loudness. (Same root as main1-1 / main1-3, another place.)
- Fix: for the stem modes hold a `FreezePointPlugin::ScopedTrackSoloIsolator` round the render as the engine's `renderToFile` does, and leave muted tracks out with a note; let `checkRendered` report a file whose peak is 0.

### render-4 [MEDIUM] [CONFIRMED] RenderQueue.h:209 - the queue drops most of the Render window's settings and says nothing
- Steps: Render window: Mono, -14 LUFS, Tail 4 s, 16-bit with dither; Queue > Add to queue > Render all. The file is stereo, not normalised, ends without a tail, and is 16-bit without dither. "Master effects" off, Trim, Wrap and Online render are ignored too.
- Why: `QueueHooks::add` carries only file, label, start, end, output, format, bits, rate (RenderDialog.h 672, 1117), the `Job` stores the same (RenderQueue.h 12), and `runJobs` fills the engine's parameters from that (209-217); `ditheringEnabled` is false by default (tracktion_Renderer.h). The message names only the format change (1124), while the comment at RenderDialog.h 1094 promises "these settings".
- Fix: store the missing values in the job and run it through the same code as `RenderDialog::run` (one function that takes the settings). Until then list in `queueMsg` what the queue does not take.

### render-5 [MEDIUM] [CONFIRMED] RenderQueue.h:213 - the queue renders at the asked rate, so the plug-ins run at another rate than in the mix
- Steps: 48 kHz session, Sample rate 44.1 kHz, Add to queue, Render all. The same choice with the Render button gives another sound.
- Why: `p.sampleRateForAudio = j.rate`. The dialog was changed on 2026-11-14 to render at the project's rate and convert afterwards (RenderDialog.h 1265-1287, "a different sound than the one mixed"); the queue kept the old rule. A second difference: a project's own pan law is applied only by `Prefs::setProjectState` when it is opened (Project.h 1120, SettingsCatalogue.h 114), and it is one app-wide value, so a queued job of another project uses the OPEN project's pan law.
- Fix: the shared function of render-4 (render at device rate, then `finishFile`); set the default pan law from the loaded edit's MAXSETTINGS round each job and put it back.

### render-6 [MEDIUM] [CONFIRMED] RenderQueue.h:190 - closing the Render Queue window while it renders crashes
- Steps: Render Queue > Render all; during the render click the red close button of the queue window (move the render window aside if it covers it).
- Why: `ScopedBusy` only calls `setEnabled (false)` (RenderDialog.h 33-35). The native close button does not ask for that: `windowShouldClose` -> `handleUserClosingWindow` -> `closeButtonPressed` (juce_NSViewComponentPeer_mac.mm 1256-1263, juce_DocumentWindow.cpp 433-436), and the tool window then deletes itself in the running message loop (Dialogs.h 52). `runJobs` continues with `j`, `jobs`, `list`, `running` of the deleted component (220-226). `RenderDialog::run` has a `SafePointer` for this case (1200, 1292), the queue has none.
- Fix: in `ToolWindow::closeButtonPressed` and its `Esc` listener return while `RenderView::busy()`; in `runJobs` also hold a `SafePointer` and return when it is null after each render.

### render-7 [MEDIUM] [CONFIRMED] RenderDialog.h:1364 - "Trim silence" with "Add the result to the project" puts the audio too early
- Steps: a stem whose first sound is at 0:20, range Whole song, both boxes on. The new clip starts at 0:00 with the sound that belongs at 0:20.
- Why: trimming cuts the start as well (tracktion_Renderer.cpp, `performNormalisingAndTrimming`; the engine moves only the BWAV start by `doneRange.getStart()`), but the clip is inserted at `j.range.getStart()`. For the same reason exported stems no longer line up with each other when Trim is on.
- Fix: carry the trimmed start back (engine result field) and add it to the position; or switch Trim off when "Add to the project" is on, and for stems say that they will not line up.

### render-8 [MEDIUM] [CONFIRMED] RenderDialog.h:1382 - a bus stem misses what reaches the bus through another bus
- Steps: vocal sends to Delay, Delay sends to Reverb; stem of Reverb: the delay's part is missing. Also: vocal goes by output into VOX BUS, both send to Reverb: in Reverb's stem VOX BUS sends without the vocal.
- Why: `BusFeed` adds only the tracks that send directly to the asked bus (1392-1402). Delay is added, its own feeders are not, so it runs on silence. And every feeder's output is set to "(none)" (1404), which also cuts a feeder from a destination track that is a feeder itself (`getDirectInputTracks` looks at the output). Folder tracks with sends are skipped (1394).
- Fix: repeat the search until no new feeder is found (as `IdleTracks::handleAsyncUpdate` does, Project.h 1390-1413), and set "(none)" only on feeders whose destination is not in the render.

### render-9 [MEDIUM] [CONFIRMED] ControlSurface.h:110 - the FaderPort (and Komplete Kontrol) still change the project while a render runs
- Steps: start a render, touch the FaderPort's fader, or press Mute, Solo or Bypass. The level or mute goes into the file from that place on.
- Why: during the render the main thread runs its message loop (RenderDialog.h 412), so `handleAsyncUpdate` arrives. Commands are stopped by `RenderView::busy()` (Main.cpp 14633), but `handle` calls `setSliderPos`, `setMute`, `setSolo`, `setEnabled`, `setPan`, `setPosition` itself (118-201). KompleteKontrol.h 134-188 does the same.
- Fix: at the top of both `handle` functions return when `project.getEdit().isRendering()` (keep the shift / touch states up to date).

### render-10 [MEDIUM] [CONFIRMED] Dash.h:105 - closing "Master meters" while the song is stopped freezes Integrated, Range and Time in the master strip
- Steps: double-click the master's analyzer, play, stop, close the window, play again. In the master strip Integrated LUFS, Range and Time stand still until the window is opened again; a new project does not help.
- Why: with Follow play (default on) the dashboard's timer sets `lm.paused = ! playing` on the shared `LoudnessMeter`. Closing the window stops the timer (93) with `paused` left true. Nothing else clears it (`reset()` does not, Loudness.h 126-133), and `update()` then skips the integration (110). The reference player's level match reads that `integrated` (Reference.h 105), so A/B is matched to an old value. The same happens when the last phone disconnects.
- Fix: in `apply()`, when it stops the timer and Follow play is on, set `LoudnessMeter::get().paused = false`.

### render-11 [MEDIUM] [CONFIRMED] Dialogs.h:165 - changing Rate in Clip Properties (and Tempo Match) makes a trimmed clip play another part of the recording
- Steps: a vocal cut out at 1:00 of its file (offset 60 s), F1, Rate 1.1: it now starts at 66 s of the file. The same with Tempo Match on a clip with a cut start (508-521).
- Why: the source position is (time in clip + offset) x speed (tracktion_WaveNode.cpp 1334, 2560). `setSpeedRatio` scales the loop range, not the offset (tracktion_AudioClipBase.cpp 1184-1195), and `setLength` leaves it. The app's other stretch paths do scale it (Arrange.h 2702-2705, 3841-3843).
- Fix: as in `stretchTo`: after the speed change set the offset to old offset x old speed / new speed.

### render-12 [MEDIUM] [CONFIRMED] SettingsCore.h:180 - resetting Pan law (its arrow, "Reset this page", "Reset all") changes the mix of the open project
- Steps: a project made with the default -3 dB law; Settings > Mixing > Reset this page (or the arrow at Pan law, which is always shown there). Centred mono tracks get about 3 dB louder. No undo, and the settings backup does not hold the project's value.
- Why: a new project stores its own `mix.panLaw` (Project.h 258, from `new.panLaw`, default index 2 = -3 dB). `reset` removes the project's value too (180); what is left is the global default, index 0 = 0 dB (SettingsCatalogue.h 109-111), applied at once (114).
- Fix: `resetSection` / `resetAll` leave project values alone; the row's own arrow on a project value goes back to `new.panLaw`.

### render-13 [MEDIUM] [CONFIRMED] RenderDialog.h:1306 - after a render the window stands still during conversion, normalising, checking and MP3 encoding
- Steps: a 4-minute song, project 48 kHz, WAV 44.1 kHz with -14 LUFS (or MP3): the render window closes, then the app does not react until the file is finished; with stems, again after each one.
- Why: `finishFile` (whole file in memory, a 128-crossing sinc, loudness with 4x true peak), `checkRendered` (reads the file again, loudness again) and `encodeMp3` run on the message thread (1306, 1320, 1337); only the resampling uses threads, and the message thread waits for them (1481). The length of the pause was not measured.
- Fix: run these three on a worker thread behind the render window with the same waiting loop as `Window::runThread`, inside `ScopedBusy`.

### render-14 [MEDIUM] [SUSPECT] Stream.h:586 - a phone that drops off the Wi-Fi blocks the stream; "Stop sharing" or Quit can then hang the app
- Steps: a phone listens, then leaves the Wi-Fi without closing the page. Other devices get no more sound. Press Stop sharing or quit within the TCP time-out.
- Why: the pump writes with a blocking `send` (juce_Socket.cpp 532) while it holds `clientsLock` (559, 586-588). `stop()` waits 2 s (345), then JUCE kills the thread (juce_Thread.cpp 264-271, `pthread_cancel`), and 347 takes `clientsLock` on the message thread. The blocked send is certain from the code; the hang depends on macOS not releasing the mutex of a cancelled thread.
- Settles it: on the Mac, listen with a phone, switch its Wi-Fi off, wait 5 s, press Stop sharing.
- Fix: before each write check `waitUntilReady (false, 0)` and drop a client that is not ready for about 1 s; in `stop()` close the client sockets before stopping the pump.

### render-15 [LOW] [CONFIRMED] tracktion_Renderer.cpp:405 - "Wrap the tail" together with "Trim silence" does not wrap; with Peak it can clip
- Steps: Wrap + Tail 2 s + Trim: the file is longer than the loop, the tail stands at its end. Wrap + Peak -0.1 dB: the start, where the tail is added, can go over the asked peak.
- Why: `foldWrapRemainder` is called only when Trim is off (documented as "incompatible" in Renderer.h), and the window allows both. The peak used for the gain is measured while rendering, before the tail is folded in.
- Fix: in the window switch Trim off while Wrap is on; for Peak measure the intermediate file after the fold.

### render-16 [LOW] [CONFIRMED] RenderDialog.h:1327 - M4A uses the hidden MP3 quality
- Steps: MP3 at 128 kbps once, later M4A: it is written at 128 kbps, no quality is shown, and the size is worked out for 256 (1163).
- Why: 1327 / 1330 read `qualityBox`; the row is hidden for M4A (825). SUSPECT beside it: 320 kbps with Mono, and 88.2 / 96 kHz, may be refused by afconvert (then the render is kept as WAV); one try each on the Mac settles it.
- Fix: show the quality row for M4A too, or use a fixed 256.

### render-17 [LOW] [CONFIRMED] RenderDialog.h:1364 - "Add the result to the project" does nothing for MP3 and M4A
- Why: `addT && ! convert`; the box stays available and no message is given.
- Fix: hide the box for these formats, or add the file (the app reads MP3 elsewhere).

### render-18 [LOW] [CONFIRMED] RenderQueue.h:87 - "Render all" renders finished jobs again and replaces their files
- Steps: render the queue, change the project, add one more piece, Render all: the earlier pieces are rendered again from the changed project over the first files.
- Why: finished jobs stay in the list, `runJobs` does not look at the status, the status is not saved (36-52), and `render` replaces an existing target (501).
- Fix: "Render all" skips jobs marked "Done"; save that mark.

### render-19 [LOW] [CONFIRMED] TopBar.h:993 - metronome menu "Accent the first beat" does nothing in the open project
- Why: it only sets `metronome.accent`, which is read when a new project is made (Project.h 269) and has no `apply`; `clickTrackEmphasiseBars` of the edit is never changed, so the tick stays as it was.
- Fix: set `project.getEdit().clickTrackEmphasiseBars` in the menu item.

### render-20 [LOW] [CONFIRMED] ControlSurface.h:139 - changing the track while touching the FaderPort's fader leaves the first track's automation gesture open
- Steps: hold the fader, press Next, let go.
- Why: begin and end both ask `faderTarget()` at that moment (145-146, 370), so the end goes to the new track; the first one never gets it.
- Fix: keep the parameter the gesture was begun on and end that one.

### render-21 [LOW] [CONFIRMED] RenderDialog.h:1226 - "Project / device rate" is the rate of whatever device runs now
- Steps: a 48 kHz session, the interface is off and the Mac's own output runs at 44.1 kHz: the render, plug-ins included, is 44.1 kHz.
- Why: rate and `projectRate` (1269) both come from the device; with no device the engine answers 44100 (tracktion_DeviceManager.cpp 980-986). The size line does not show the rate.
- Fix: show the real rate beside the choice ("Project / device rate: 44.1 kHz").

### render-22 [LOW] [CONFIRMED] Dialogs.h:512 - Tempo Match "Resample" still goes through the time-stretcher
- Why: it sets the mode to disabled (509) and then a pitch change; `getActualTimeStretchMode` turns disabled + pitch into the default stretcher (tracktion_AudioClipBase.cpp 665-669). The pitch is right, the sound is the stretcher's.
- Fix: leave the pitch at 0 in this mode; with the stretcher off, pitch follows the speed.

### render-23 [LOW] [CONFIRMED] SettingsCore.h:211 - "Export settings" writes the Claude API key into the file as plain text
- Why: `exportTo` writes every key that is set, `ai.apiKey` (SettingsCatalogue.h 539) among them.
- Fix: leave `ai.apiKey` out of the export.
