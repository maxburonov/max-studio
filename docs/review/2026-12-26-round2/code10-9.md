# code10-9 - our changes in the Tracktion Engine copy (snapshot 0.1.178, /home/claude/wt/read)
Found: 2 HIGH, 3 MEDIUM, 1 LOW. How: reading, plus small programs linked to the 0.1.178 objects of /home/claude/msbuild (real engine, hosted device, real-time paced, Linux). Programs, build and run scripts: /tmp/code10-9 (t1 - t10, build.sh, run.sh).
The fixes of c9-1 to c9-4 were tried in a copy of the engine (/tmp/code10-9/tree, playback unit only): each test below passes with them, and so do the other recording cases. c9-5 was tried by a call in the test. Nothing ran on a Mac.
Paths below are under tracktion_engine/modules/tracktion_engine/.

## Findings
### c9-1 [HIGH] [CONFIRMED] playback/devices/tracktion_WaveInputDevice.cpp:1319 - REC while the song plays, Count-in and Punch put the audio one buffer early
- Steps: a click at 1.0 s plays, the output is cabled to the input, the cable's delay is taken off exactly (record adjustment). Record the click.
- Measured: from stop and from stop with the cycle: 0 samples off. REC while playing, Count-in, Punch from stop: -512 samples at buffer 512 (10.7 ms early at 48 kHz), -128 at buffer 128. Always, and always one buffer.
- Why: the input block gets its place from `globalStreamTimeToEditTimeUnlooped (streamTime)`, but the playhead's reference range runs one block ahead of `streamTime` (`resyncToGlobalStreamTime ({ t, t + block })` in DeviceManager::addContext / prepareToStart, then `updateReferenceSampleRange` starts the next block at its END). So every place is one block too early. A take from stop is right only because its first block is placed before the start position is dispatched. This is older than 0.1.178.
- On the Mac: the same code; how large it is in his room also depends on the latency his interface reports. Check once there with a cable.
- Fix (tried: 0 samples in all ten cases):
  1. tracktion_EditPlaybackContext.h / .cpp, new, public:
     `TimePosition EditPlaybackContext::getUnloopedStartOfNextBlock() const { if (! nodePlaybackContext) return {}; if (auto pending = nodePlaybackContext->getPendingPositionChange()) return *pending; auto& ph = nodePlaybackContext->playHead; return TimePosition::fromSamples (ph.referenceSamplePositionToTimelinePositionUnlooped (ph.getReferenceSampleRange().getEnd()), getSampleRate()); }`
  2. WaveInputDevice.cpp:1319: `const auto blockStart = context.getUnloopedStartOfNextBlock();`
- MIDI: tracktion_MidiInputDevice.cpp (handleIncomingMidiMessage) uses the same mapping. NOT measured: measure before changing it.

### c9-2 [HIGH] [CONFIRMED] playback/tracktion_DeviceManager.cpp:1405 - at over 98 % CPU the engine throws away input blocks: a take gets holes
- Steps: record 4 s, 60 blocks in the middle take 14 ms instead of 10.7.
- Measured: 29 holes of 512 samples in the file, 309 ms missing. With the limit off, same load: 0 holes, the file is whole.
- Why: when `currentCpuUsage > cpuLimitBeforeMuting` (0.98) the callback clears the output and skips everything else, `consumeNextAudioBlock` too. The song stands still for that block, so the rest of the take stays in time, but what was sung in it is gone. `currentCpuUsage` is a smoothed value, so blocks are also skipped after the load is over. Older than 0.1.178.
- Fix: src/Project.h, before the audio device is opened (at `auto& dm = engine.getDeviceManager();`, line 101): `dm.setCpuLimitBeforeMuting (1000.0);` (Tracktion's own EnginePlayer.h does the same). A late block then only crackles once.

### c9-3 [MEDIUM] [CONFIRMED] playback/graph/tracktion_WaveNode.cpp:2815 and :3550 - a clip whose gain or mute was changed while it did not sound begins with the OLD gain (new in 0.1.178)
- Steps: cycle over a clip; after it has played, unmute it or change its clip gain; listen to its start in the next pass.
- Measured (peaks of 2 ms each): muted -> unmuted: -14.1 -11.6 -9.7 -9.0 dB instead of -9.0 at once (a kick loses its attack); 0 -> -24 dB: starts at -12.8 instead of -33 dB. Once per change, plain and stretched clips.
- Why: the new one-block gain ramp starts from the last gain the clip had, however long ago that was; it asks only `isContiguous`.
- Fix: 2815: `if (state.hasLastGain && isContiguous && ! sectionContainsStartOfClip && state.lastGain != gain)`; 3550: `const auto from = isContiguous && ! sectionContainsStartOfClip && (*lastGains)[channel & 1] >= 0.0f ? ...`. Both names are already in scope.

### c9-4 [MEDIUM] [CONFIRMED] playback/graph/tracktion_TrackMutingNode.cpp:26 - a click at every edit while a bus is soloed (new in 0.1.178)
- Steps: solo a reverb bus that is fed through a folder or a track with the send; play; edit anything that makes the graph again.
- Measured: a 1 kHz sine on a track with soloFeed 2: biggest step between two samples 0.327 (clean 0.046), a drop to silence and a ramp up in 3 of 4 rebuilds. With soloFeed 0: clean.
- Why: `isBeingPlayed()` counts soloFeed > 1 as playing, the constructor does not, so each new graph takes the track as just unmuted.
- Fix: `wasBeingPlayedFlag = t.shouldBePlayed() || t.soloFeed.load (std::memory_order_relaxed) > 1;`

### c9-5 [MEDIUM] [CONFIRMED] playback/devices/tracktion_WaveInputDevice.cpp:344, 352, 360 - the reason why a recording cannot start never arrives; the take can land in a folder named after the error
- Steps: the recording folder cannot be made (its parent is a file, the drive is gone); press REC.
- What happens: `return TRANS (...)` in a function that returns `tl::expected<juce::File, juce::String>` makes a File out of the text (proved: has_value() is true).
  - Working folder writable: REC lights, the take is written to `<working folder>/The directory(newline)/.../doesn't exist`, and after Stop there is no clip and no message.
  - Not writable (an app started from Finder, working folder "/"): REC does not start, the message is "Couldn't create the file: /The directory ...".
- So session-2 / session-7 are only half done for this case.
- Fix: all three: `return tl::unexpected (TRANS (...)...);` (line 360: the whole sum inside the brackets). Tried: "The directory ... doesn't exist", REC does not start.

### c9-6 [LOW] [PLAUSIBLE, read only] playback/tracktion_EditPlaybackContext.cpp:796-800 - when the second of two inputs cannot record, the first one's empty file stays in the Audio folder
- Why: prepareToRecord has already made it; the context is thrown away without deleting it.
- Fix: before the return, for each prepared WaveRecordingContext: close its writer and delete its file.

## Checked, no fault found
- StretchFiller / PreparedStretchReader (thread sanitizer: playback, time-stretch, audio-file, graph, utility units, juce_core and juce_audio_basics instrumented; 90 s, 133 random actions: graph made again, jumps, stop / play, cuts, clips removed, speeds changed, context freed): no report in this code, no bad block. Two reports, both in AudioFileCache, the first mapping of a file against the first read (Tracktion's own code).
  The hand-over of the reader (state idle / waiting / working, release after the fill, compare-exchange before it), remove() before the reader goes, and the raw pointers kept beside the shared editReader hold by reading too.
- Known and left (round 2, code-20): the audio thread waits in Job::take() for a filling that is under way.
- Recording: from stop, cycle (2.4 passes, stopped in the first pass, begun in the middle, after 1.6 passes), Punch, REC past the punch range, Count-in with and without cycle, cycle changed during the take, REC off while playing, track deleted, context taken down: files, takes, the take that plays and the kept files are as the done list says; 0 breaks in the files without load.
- Making the graph with 500 / 1000 / 2000 plain clips: 17 / 20 / 25 ms for prepare; the search for clips that go on is no problem.
- Freeze with Low Latency on bakes in a switched-off plug-in that sits BEHIND the freeze point (measured: -46 instead of -6 dB). The app always puts effects before the fader, so I found no way to get there: not a finding.

## Files
- To their ends: WaveNode.cpp (3619 lines), EditNodeBuilder.cpp (2332), WaveInputDevice.cpp (2172), TransportControl.cpp (1893), EditPlaybackContext.cpp (1323), CombiningNode.cpp, TrackMutingNode.cpp, AuxSendNode.cpp, PluginNode.cpp, ReadAheadTimeStretcher.cpp.
- The whole diff 6f9c423..HEAD of tracktion_engine, and the code around it: MidiInputDevice.cpp (850-1330), DeviceManager.cpp (330-470, 780-900, 1300-1659), ExternalPlugin.cpp, AudioTrack.cpp (freeze), VolumeAndPan.cpp, Edit.cpp, EditUtilities.cpp, AudioFileCache.cpp (most), PlayHead.h, Node.h (part).
- Older marked places only: TimeStretch.cpp (930-1175), Renderer.cpp, NodeRenderContext.cpp, Track.cpp, Plugin.cpp, the ARA files, thread pools, and the JUCE changes (Metal, NSView, Core Graphics, fonts, text editor, timer, WAV, VST3, AU). The macOS code was only read.
- NOT read: the unmarked rest of those files; tracktion_LockFreeMultiThreadedNodePlayer.cpp beyond the workgroup change; SpeedRampWaveNode.
- Not done: the address-sanitizer run (its build did not finish on the loaded server and was stopped; the thread sanitizer also reports use after free, and reported none). MIDI recording was read, not run.
