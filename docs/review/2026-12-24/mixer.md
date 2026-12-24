Read in full: src/ChannelStrip.h (1-2828), ChannelRack.h (1-545), Routing.h (1-236), ChannelEQ.h (1-2055), SmartInspector.h (1-1165), Inspector.h (1-665), PianoRoll.h (1-1161), Session.h (1-959), ChordTrack.h (1-681), ChordPad.h (1-324), ChordPlay.h (1-297), Loudness.h (1-614), PerformanceView.h (1-209), ViewPanels.h (1-369), Panels.h (1-276), AudioEditor.h (1-444), AraPanel.h (1-166). Drawing code was read only for logic. Followed where needed into Warp.h, Tools.h, Reference.h, Plugins.h, Project.h, Main.cpp and the engine. Not covered: MaxLook.h (except MaxAB / MaxWheel), Peaks, BrowserIndex. Method: reading only, nothing was built or run; CONFIRMED = the code path was followed to its end.

## HIGH

### mixer-1 [HIGH] [CONFIRMED] src/ChannelEQ.h:1040, 382 - A project with a Linear Phase Max EQ on a frozen, switched-off or sleeping track crashes when it is opened
- Steps: Max EQ on a track, Phase = Linear. Freeze the track (or switch it off, or let it sleep because it has no clips). Save, close, open the project again. The same happens when such an EQ is pasted onto a frozen track.
- Why: the constructor starts a 15 Hz timer (780). `timerCallback` (1040) calls `buildLinear()` whenever `linearValue` is on; `ready` is false, so the early return at 1054 does not apply. `lin.load` -> `FirConv::setImpulse` writes to `pending->h` (382), but `pending` is a null `unique_ptr` until `FirConv::prepare` (351), which runs only from `initialise()` (817). The engine calls `initialise` only for plug-ins in the playback graph: frozen ones are skipped (tracktion_EditNodeBuilder.cpp:1456), tracks that are not processing are not built. `LatencyWatch` (1007) has the same path.
- Fix: in `buildLinear()` return at once (and keep `linearHash = 0`) while `core.lin` has not been prepared, e.g. `if (core.lin.lr.pending == nullptr) return;`. `initialise` builds the FIR itself already.

### mixer-2 [HIGH] [CONFIRMED] src/ChannelStrip.h:1072, 1106, 1118 - Choosing an input or pressing "I" after the audio device was restarted uses freed memory
- Steps: a mixer or inspector strip is on screen. Change the buffer size or sample rate in the settings (same device, same inputs). Then choose an input on the strip, or press the input monitoring button.
- Why: `inputChoices` keeps raw `InputDeviceInstance*`. When the device starts again the engine deletes and remakes all instances (tracktion_DeviceManager.cpp:1533, `ScopedDeviceListReleaser` -> tracktion_EditPlaybackContext.cpp:546-560). `refreshInputs` compares a key of names, types, targets and monitor modes (1063-1073), all unchanged, so it returns early and keeps the dead pointers. `applyInputChoice` and `toggleMonitoring` then read them. Freezing or a short render also frees the context (tracktion_Edit.cpp:793); it goes wrong there too when no strip refresh (once a second) falls inside the render.
- Fix: add the instance pointer to the key (`k.add ((int64) (pointer_sized_int) in)`), and in the two functions use only instances that are still in `edit.getAllInputDevices()`.

### mixer-3 [HIGH] [CONFIRMED] src/ChannelStrip.h:2317-2324 - DIM turns down the project's real master fader: a render or a save with DIM on is 20 dB quieter
- Steps: (a) press Dim on the master, render: the file is 20 dB lower. (b) Dim on, save, open again: the master stays at -20 dB, the Dim button is off. (c) Dim on, open another project, press Dim off: that project's master takes the first project's level.
- Why: mode 3 calls `setVolumeDb` on the edit's master volume plug-in, which is saved and rendered; nothing in RenderDialog.h or Project.h takes it back. `preDim` is a static and `dimB` keeps its state over a project change. A fader move while dimmed is lost at "Dim off". The tooltip and the comment at 2316 promise listening only.
- Fix: make it a third atomic flag / gain in `MonitorPlugin` (Plugins.h:46-76), as Mono and phase are; it is skipped when rendering and never saved.

### mixer-4 [HIGH] [CONFIRMED] src/Inspector.h:406-413 - Fine Tune on a transposed clip shifts it by whole semitones while dragging
- Steps: audio clip, Transpose +2, then drag Fine Tune down to about -4 ct. The pitch ends near 0 instead of +1.96. The same upwards on a clip transposed down.
- Why: every drag step sets `trunc (current pitch) + v / 100`. From 2.00: v = -1 gives 1.99; v = -2 gives trunc (1.99) - 0.02 = 0.98; v = -3 gives -0.03. `get` (405) also shows 1.99 as Transpose 1 and +99 ct. The Transpose row has the same split (387): +1.5 with Transpose set to -3 gives -2.5.
- Fix: split with `std::round` in place of `std::trunc` in all four places (379, 387, 405, 411), so the fine part is always -50 .. +50 ct.

## MEDIUM

### mixer-5 [MEDIUM] [CONFIRMED] src/Routing.h:71 - A group loses its balance when one fader is pulled down (or up) to the end and back
- Steps: group A with faders at -10, -5 and -20 dB. Pull the first to -inf and back to -10. The third comes back at -10 instead of -20.
- Why: the linker adds each change to the others and clamps at -100 / +6 dB. Down: -20 - 90 = -110 -> -100. Up: -100 + 90 = -10. What the clamp cut off is not remembered. At the top end +6 dB does the same.
- Fix: keep an unclamped "wanted" level per member while the leader moves, set `jlimit (wanted)`, and forget it when the member is moved by itself.

### mixer-6 [MEDIUM] [CONFIRMED] src/Routing.h:94-95, 188, 229-233 - The Routing window crashes when a track is deleted while it is open
- Steps: open Routing (a normal, non-blocking window, Main.cpp:14792). Delete a track in the arrange, or undo its creation. Move back to the Routing window or let it redraw.
- Why: `tracks` holds plain `AudioTrack*`, filled once in the constructor; nothing calls `refresh()` when tracks change. `paint`, `mouseDown` and the output menu's `&t` / `o` then use the deleted track. New tracks and buses do not appear either.
- Fix: hold `te::AudioTrack::Ptr` and rebuild the list when it differs from `te::getAudioTracks` (a slow timer or a tree listener); use Ptrs in the menu.

### mixer-7 [MEDIUM] [CONFIRMED] src/ChannelStrip.h:2019, src/Routing.h:232 - Track outputs can be routed in a circle: the tracks go silent, and Solo then crashes
- Steps: output of A -> B, B -> C, then C -> A (offered in the menu). All three are silent. Press Solo on any other track.
- Why: the menus only refuse a direct A <-> B pair. In a circle no track reaches a device, so none is built. With a solo on, `AudioTrack::isTrackAudible` -> `getInputTracks` -> `TrackOutput::feedsInto` (tracktion_TrackOutput.cpp:311) follows the circle without end for a track outside it: stack overflow. The circle is saved with the project. TrackManager.h:288 should be checked for the same.
- Fix: offer a target only when `! o->getOutput().feedsInto (&t)`, as ChainClipboard.h:171 does.

### mixer-8 [MEDIUM] [CONFIRMED] src/Inspector.h:568 (through src/SmartInspector.h:616) - Selecting an audio clip reads and analyses its file on the window's thread
- Steps: open a project, click an audio clip for the first time (worse on an external drive).
- Why: `SmartInspector::layout()` calls `clipRowsNow (true)`, which calls `Warp::analyse`. On first use that reads up to 90 s of audio and estimates tempo and key, all synchronously (Warp.h:186-206). Later calls still ask the disk for the file's date (Warp.h:190), and `layout()` runs 15 times a second while the inspector shows a clip. This is the disk access that `factsOf` (SmartInspector.h:359) was made to avoid. The resulting "Source" row is not shown at all: it is left out at SmartInspector.h:653.
- Fix: do not build the "Source" row for the Smart Inspector. The visible "Read tempo & key" link stays as it is.

### mixer-9 [MEDIUM] [CONFIRMED] src/AudioEditor.h:188 - The audio editor reads the whole clip from disk inside paint(), again and again for clips without hits
- Steps: open a soft pad or a silent clip in the audio editor and press Play.
- Why: `if (transients.empty()) transients = Tools::clipTransients (*clip)` runs in `paint`. It reads and analyses the whole clip (Tools.h:235). When nothing is found the list stays empty, so every repaint does it again, 20 times a second during playback. A long vocal also holds the window once at opening.
- Fix: a "transients read" flag reset in `setClip` and where the list is cleared now; read them on a background thread.

### mixer-10 [MEDIUM] [CONFIRMED] src/ChannelEQ.h:557 - Solo on EQ bands 9 to 24 plays band 8
- Steps: add nine or more bands, solo band 9 or higher.
- Why: `listenFilterFor (current[jlimit (0, 7, solo)], ...)` is left over from the 8-band version; `numBands` is 24.
- Fix: `jlimit (0, numBands - 1, solo)`.

### mixer-11 [MEDIUM] [CONFIRMED] src/ChannelEQ.h:1031 - An EQ band solo left on is printed into a render
- Steps: solo a band, leave the EQ window open, render or freeze.
- Why: `pull()` passes `soloBand` to the core on every block; `applyToBuffer` (854) looks at `rc.isRendering` only for the analyzer (863). Renders use the live project's plug-ins. Solo is cleared only when the window closes (1113).
- Fix: `core.setSolo (rc.isRendering ? -1 : soloBand.load())`.

### mixer-12 [MEDIUM] [CONFIRMED] src/ChannelEQ.h:242-262, 303-321 - A Spectral band ignores its stereo placement
- Steps: a band in Spectral mode, placement M, S, L or R. The resonance reduction still works on both channels alike.
- Why: `SpectralStage::setBands` never reads `p.stereo`, and `frame (c)` applies every band to each channel. The placement buttons stay active in Spectral mode (1448, 1576).
- Fix: keep the placement in `Band`, skip L / R bands on the other channel, and run M / S bands on an M / S version of the signal. Until then, disable the placement buttons in Spectral mode.

### mixer-13 [MEDIUM] [CONFIRMED] src/ChannelEQ.h:1040, 1053 - Linear Phase with band automation renders differently from playback
- Steps: Phase = Linear, automate a static band's gain or frequency, render offline.
- Why: static bands are left out of the per-block filters (553) and live only in the FIR, which is rebuilt by a 15 Hz message-thread timer. An offline render runs faster than real time, so the curve changes late and in few steps, and differently each time. Playback follows at 15 steps a second.
- Fix: when a static band is automated, process it with the normal filters, or rebuild the FIR from the render position while rendering.

### mixer-14 [MEDIUM] [CONFIRMED] src/Inspector.h:328 - Loop on a MIDI clip trimmed on the left plays its hidden first notes
- Steps: MIDI clip of 8 beats, trim the first 4 away, switch Loop on in the inspector.
- Why: the loop range is always set from content beat 0 with the visible length. With an offset of 4 and a loop of 0-4 the clip plays beats 0-4, the trimmed-off part (tracktion_MidiClip.cpp:15-35). For audio clips the call goes to `AudioClipBase::setLoopRangeBeats` (tracktion_AudioClipBase.cpp:1115): a file with no beat count gets length 0, so the chip does nothing; one with a beat count also loops from 0 and has its speed reset to 1.
- Fix: MIDI: loop from the clip's offset beat and set the offset to 0. Audio: `setLoopRange` in time from the clip's offset when Follow is off.

### mixer-15 [MEDIUM] [CONFIRMED] src/Inspector.h:480 (also 347, 368, 436-438) - Undo of Delay moves the clip back but keeps the old Delay number; the next change moves the clip to a wrong place
- Steps: Delay +20 ms, Undo, then double-click Delay (back to 0). The clip now starts 20 ms early.
- Why: `setStart` is undoable, `maxDelayMs` is written with a null undo manager, and the next change moves by `v - old` using the stale value. Audio Quantize (`maxAudioQ`, `maxAudioQStrength`) and Follow (`maxSampleBpm`, `maxSampleKey`, `maxFollowChords`) are stored the same way: after Undo the row shows a quantize that is gone, and moving Q-Strength applies it again.
- Fix: pass the edit's undo manager to these `setProperty` / `removeProperty` calls.

### mixer-16 [MEDIUM] [CONFIRMED] src/PianoRoll.h:299, 310 - Option-dragging a later note of a selection stretches the copies instead of moving them
- Steps: lasso two or more notes, hold Option and drag the second or a later one. The copies stay on the originals and get longer, so the notes sound twice.
- Why: after copying, `hit` becomes the first copy, not the copy of the clicked note. Line 311 compares the mouse with that note's right edge; a later note lies to the right of it, so the mode is `resize`.
- Fix: remember which copy belongs to the clicked note and use it as `hit`; always `move` when copying.

### mixer-17 [MEDIUM] [CONFIRMED] src/Session.h:822-885, src/ChannelRack.h:473-501 - Step Rack edits cannot be undone; Undo takes back something else
- Steps: in the Step Rack use Clear steps, Fill every 4 steps, Randomize, or click steps; press Undo.
- Why: `setStep`, `setStepNoRegen`, `fillClip` (`seq.clear (nullptr)`, `addNote (..., nullptr)`) and the pattern length / swing setters all write without an undo manager. The steps are lost, and Undo removes the last arrange edit instead.
- Fix: open a transaction per action and pass the undo manager to the pattern tree; rewrite the linked clips from the pattern when it changes by Undo.

### mixer-18 [MEDIUM] [CONFIRMED] src/ChordTrack.h:108, src/SmartInspector.h:397-399 - Chord detection and the clip loudness read the wrong part of the file for clips that follow the tempo
- Steps: a 100 BPM audio clip with Follow = Tempo in a 120 BPM song; Detect chords. The chords drift away from the music. The loudness shown is of a different length of the file.
- Why: both use `getSpeedRatio()`, which stays 1 for an auto-tempo clip; its real stretch is song tempo / clip tempo. Looped, warped and reversed clips are also read as if they were plain.
- Fix: for `getAutoTempo()` clips work out the speed from the loop info's tempo and the song's; for looped / warped / reversed clips read the clip's rendered proxy or say that the value is not available.

## LOW

### mixer-19 [LOW] [CONFIRMED] src/Session.h:405 - Low Latency mode leaves out folder buses
- Steps: a plug-in with a long delay on a folder bus, Low Latency on: the delay stays.
- Why: only `getAudioTracks` and the master are visited. `ChannelStrip::updateLatency` (2038) leaves the folder buses out as well.
- Fix: visit the plug-in lists of summing folders too.

### mixer-20 [LOW] [CONFIRMED] src/ChannelEQ.h:827, 522-528 - The Linear Phase stage is not reset, so a piece of the old sound can play after a jump
- Why: `Core::reset()` clears the filters and the spectral stage, not `lin`; `LinearStage::reset()` (467) is not called from there.
- Fix: call `lin.reset()` in `Core::reset()`.

### mixer-21 [LOW] [CONFIRMED] src/ChannelEQ.h:494 - A Mid / Side curve can stay old in Linear Phase
- Why: the result of `ms.setImpulse` is ignored. If the audio thread is just taking the previous M / S response, the new one is dropped, but `load` returns true and `linearHash` counts as done.
- Fix: return false when the M / S hand-over fails, so the next tick tries again.

### mixer-22 [LOW] [CONFIRMED] src/PianoRoll.h:439 - Zooming with the keys jumps away from the playhead when the clip does not start at bar 1
- Why: the clip's start beat is subtracted from the playhead, but `beatToX` and `startBeat` count in song beats.
- Fix: drop `- clip->getStartBeat()`.

### mixer-23 [LOW] [SUSPECT] src/AraPanel.h:131, 144 - The second clip opened in the Melodyne panel may stay empty until "Refresh" is pressed
- Why: the clip to show is sent up to 6 times while the panel settles, but `resends` is reset only by the Refresh button, not in `showFor`. The engine sends it once more when a clip is selected, which may be enough.
- Settle: on the Mac open two Melodyne clips one after the other in the panel. Fix: `resends = 0;` in `showFor`.
