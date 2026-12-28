# Sound - the signal path, from the clip on disk to the output and the rendered file

Judged at commit 314ef0f (0.1.177, before the fixes of the other areas were merged). Line numbers are of that commit.
**How it was proved:** small programs in /tmp/sound, linked with the engine objects of the last Linux build, drive the real `Project` class, the real engine and (for stems) `RenderDialog::renderPiece`. Playback goes through the
hosted audio device, 48 kHz / 512, fixed pace. "PROVED" = measured there. The server is a slow 2-core machine: the times in ms are not his Mac's; the ratios and the levels are. Nothing was run on a Mac.
**The fixes of sound-1, 2, 3, 4 and 5 were built and measured too; the whole patch is at the end of this file.** `engine/` = tracktion_engine/modules/tracktion_engine.

# Part 1 - findings

### sound-1 [HIGH] [CONFIRMED, PROVED] engine/playback/graph/tracktion_EditNodeBuilder.cpp:454, 602-650; src/Arrange.h:5764; src/Project.h:151 - every dropped audio clip plays through a time stretcher although nothing is stretched: buffers are lost at every cut and at every pass of the cycle
- Steps: drop audio on 8 - 24 tracks, cut them at the same places (or switch the cycle on), play.
- Why: projects are opened with `proxiesDisabled` (Project.h:151), so `clip.canUseProxy()` is false for every clip and the branch at 454 (the plain file reader) is never taken. All clips go to `WaveNodeRealTime` with the clip's own stretch mode, and `placeFiles` gives every dropped file `defaultMode` (15). At speed 1, pitch 0 the stretcher runs all the same, and each clip that starts inside its file, and each cycle wrap, fills it again from nothing in one audio block. `rateDiffers` (448) also needs `canUseProxy()`, so the fix of 24 December never acts (44.1 kHz files are clean only because of the clip's sinc setting).
- Measured (limit 10.67 ms per block): 24 tracks with common cuts: worst block 282 ms, median 8.3 ms; 8 tracks: 65 - 84 ms at every cut; 8 tracks in a 1 s cycle: 56 ms at every wrap. The same clips with the mode off: nothing over the limit with 8 and 16 tracks. This is a likely cause of the lost buffers in his logs (not proved on his Mac).
- Fix (patch): `plain` = no warp, no tempo / key following, pitch 0, speed 1, no speed-ramp fade. Plain and the file has the session's rate -> `WaveNode` (reads the samples as they are). Plain with another rate -> `WaveNodeRealTime` with the mode forced to `disabled`. With it: 24 tracks, worst 4.5 ms, median 0.46 ms.
- With `WaveNode` one more line is needed (WaveNode.cpp:2112, `+ 0.5` -> `+ 0.501`): a clip that starts exactly on half a sample (128 BPM, 1/32 grid) otherwise jumps back and forth by one sample.

### sound-2 [HIGH] [CONFIRMED, PROVED] engine/playback/graph/tracktion_WaveNode.cpp:952, 1101-1130, 436 - after a project is opened, the first Play has stretched clips up to 30 - 37 ms out of time, some silent; they stay so until a jump
- Steps: a project with clips at speed 1.1 that start at the beginning of their file. Open it, press Play.
- Why: the stretcher is filled while the graph is made, but the files are not mapped yet (a background thread does it); the reads fail (time limit 0 ms) and nobody notices: `primeStretcher` ignores the result of `readSourceAndPushFrames`. At Play, `setPosition (0)` sees "already at 0" (952) and returns, so nothing is filled again. The sinc converter keeps the silent block it got as well.
- Measured, 8 tracks: Polyphonic -30.3 / -10.9 ms, some clips without sound; Soloist +17 .. +37 ms, some -39 ms. The second Play and the render do not have it, so playback and render differ, and the tracks are shifted against each other.
- Fix (patch): remember that the fill failed (`primeFailed`, and `resetNeeded` in the converter) and fill again at the next `setPosition`. With it the first Play is the same as the render.

### sound-3 [HIGH] [CONFIRMED, PROVED] engine/playback/graph/tracktion_WaveNode.cpp:626, 952, 1311 - a warped clip that starts at the beginning of its file is out of time up to its first marker, in playback and in the render
- Steps: a recording used from its start, one stretch marker at 5 s dragged to 6.25 s. Listen to the first 5 seconds.
- Why: the stretcher is filled at speed 1; `setSpeed` comes after it and nothing is filled again, because the position did not change (`<= 10` samples). For warp, line 1311 aligns at a marker only when `now > 0`, so the marker at 0 is left out. The same for a plain stretched clip.
- Measured: Polyphonic 23.8 ms early, Soloist 10 ms early for the whole first part; a clip at speed 1.1 placed at 0:00 of the song, render: 8.7 ms late. Clips that begin later in their file are right (0.1 ms).
- Fix (patch): fill again when the speed is another one than it was filled with and nothing was played yet (`untouched`, `primedSpeed`); at 1311 `(now > 0 || w.stretchRatio != 1.0)`. With it 0.1 ms.

### sound-4 [HIGH] [CONFIRMED, PROVED] engine/timestretch/tracktion_TimeStretch.cpp, SoloistStretcher::getPrimeDiscard - Soloist (the default for vocals): a vocal clip from the start of its file is 13 - 16 ms early at speed 0.8, about 5 ms late at 1.1
- Why: the lead-in zeros are worked out for a lead-in of exactly one latency (`lat * (2 - ratio)`), but at the start of a file there is nothing before it (lead-in 0), and the discard is still `leadIn + latency`.
- Fix (patch; needs sound-3 too): `(int) std::llround (getLatencySamples() * (2.0 - (double) ratio) + leadIn * (double) ratio)`. For a full lead-in it is the same number as before. With both: -1.4 .. +2.8 ms, the same as for clips from the middle of a file (the method's own play).

### sound-5 [HIGH] [CONFIRMED, PROVED] engine/playback/graph/tracktion_WaveNode.cpp:574 - a clip whose speed is changed without the stretcher ("Resample", Stretch mode Off) has a small break in every block
- Steps: Tempo Match with "Resample" (src/Dialogs.h:514), or Stretch mode Off and speed 1.1 (tape speed). In playback and in the render.
- Why: `readPosition += numFramesToDo` counts output, not source. At speed 1.1 the next block seems to be 51 samples away, so the converter is moved and reset in each block.
- Measured, 1 kHz sine: distortion + noise -28.6 dB at speed 1.1, -28.5 dB at 0.7.
- Fix (patch): `readPosition += numFramesToDo * speedRatio;`. With it -120 dB (1.1), -142 dB (0.7), -129 dB (1.5).

### sound-6 [HIGH] [CONFIRMED, PROVED] engine/plugins/internal/tracktion_VolumeAndPan.cpp:174-199 - the pan law for mono is put on buses and instruments that have no clips: 3 dB too quiet, and the level jumps when a clip comes
- Steps: a new project (law -3 dB). (a) Send a stereo track at 0 dB to an empty bus, or route it into an empty track. (b) Play an instrument from the keyboard on a new track, then record: the recording plays 3 dB louder than what was played.
- Why: `stereo = anyClip && anyStereo`: a track without clips counts as mono. An aux bus never has clips. The comment in the header promises 0 dB for instruments and stereo material.
- Measured: source -15.05 dB, through the empty track -18.06 dB; instrument -3.01 dB before the first MIDI clip, 0 dB after it. Playback and render agree.
- Fix: without clips a track is stereo when it holds a synth or an `AuxReturnPlugin`, or when another track's output goes into it; only a live audio input stays mono. **Every bus in his existing projects would get 3 dB louder**, so the new rule must be for new projects only: a mark on the edit set in `newProject`, read in `refreshSourceChannels`; without the mark the old rule for buses. The instrument case (b) can be fixed for all: with clips the level is already 0 dB. He should be told.

### sound-7 [HIGH] [CONFIRMED, PROVED] engine/playback/graph/tracktion_AuxSendNode.cpp:20-34, src/PluginWindow.h (MaxEngineBehaviour) - a muted track that feeds a side-chain still sends to the reverb
- Steps: the kick is the side-chain key of the bass compressor and has a reverb send. Mute the kick: its reverb goes on, in playback and in the render.
- Why: a side-chain source is processed while muted, and `shouldProcessAuxSendWhenTrackIsMuted` is true by default: the send closes only when the track is neither heard nor processed.
- Measured: silence without the side-chain, -18 dB from the bus with it. The same code decides under Solo; that case was not heard in the test (the bus itself was silenced), it needs a soloed track that sends to the same bus.
- Fix: in MaxEngineBehaviour `bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin&) override { return false; }`. Built and measured: silence, the key goes on. (Check it together with the fix of mixer-23, solo on a bus.)

### sound-8 [HIGH] [CONFIRMED, PROVED] src/Session.h:431, src/PluginWindow.h:1260 - Low Latency does not lower the latency
- Steps: a linear-phase EQ (96 ms) on a track, press Low Latency. The status line says "2 plugin(s) that delay the sound are bypassed".
- Why: the plug-ins are only switched off. Switched-off plug-ins stay in the graph and keep their delay (`includeBypassedPlugins`, `canProcessBypassed`), so that nothing moves when one is bypassed.
- Measured: graph latency 99.46 ms before, 99.46 ms after.
- Fix: such a plug-in has to leave the graph. In `createNodeForPlugin` (EditNodeBuilder.cpp, at `if (! plugin.isEnabled() && ! params.includeBypassedPlugins)`): `if (! plugin.isEnabled() && (! params.includeBypassedPlugins || (bool) plugin.state.getProperty ("maxLLBypassed", false))) return node;`, and `e.restartPlayback()` at the end of `setLowLatency`. Not built.

### sound-9 [HIGH] [CONFIRMED] src/RenderDialog.h (renderPiece), src/RenderQueue.h - a render made while Low Latency is on leaves those plug-ins out, without a word
- Steps: Low Latency on for a vocal take, forgotten, render the song: the linear-phase EQ / limiter with look-ahead is missing in the file.
- Why: Low Latency sets `enabled` to false and the render builds only enabled plug-ins. Neither file mentions Low Latency. The mark is also saved in the project, so a queued render has it too.
- Fix: in `renderPiece`, before the parameters: a small scope object that switches the `maxLLBypassed` plug-ins on (no undo step) and off again after; the same in Bounce / Freeze. At the least a line in `notes`.

### sound-10 [MEDIUM] [CONFIRMED, PROVED] src/RenderDialog.h:990-996 (sourceTracks), Session.h:261 - stems do not add up to the mix when a track plays into another track
- Steps: Kick -> output "Drum Bus" (a track), fader -6 dB. "Stems: every track", put the files together again.
- Why: (a) a destination without clips and without the bus role gets no stem, and the Kick stem is taken directly: the Drum Bus fader and plug-ins are in no file. (b) A destination with a return gets a stem that already holds the Kick (the engine adds the tracks that play into it), and the Kick has one too: it is in there twice.
- Measured: (a) residual -5.7 dB against the mix; (b) the sum is 3 dB too loud.
- Fix: in mode 1 leave out tracks whose output goes into another audio track (their stem is the destination's, with a line in `notes`) and take in every track that something plays into, also without clips and without the role.

### sound-11 [MEDIUM] [CONFIRMED, PROVED] engine/model/tracks/tracktion_AudioTrack.cpp:1138-1145 - after Freeze the track is silent for up to about 4 seconds
- Steps: freeze a track, press Play at once.
- Why: `frozenIndividually` is set before the file exists; the file cache tries to open it, fails, and tries again only after 4 - 7 s (`lastFailedOpenAttempt`). Nobody tells it that the file is there now.
- Measured: first sound 2.9 - 3.2 s after Play (Play right after the freeze), 1.1 - 1.2 s (Play 1.5 s later), 0 s after 4 s.
- Fix: at the end of `freezeTrack`, before `changed()`: `edit.engine.getAudioFileManager().validateFile (AudioFile (edit.engine, r.destFile), true);`. Called from the test after the freeze: first sound at once.

### sound-12 [MEDIUM] [CONFIRMED, PROVED] engine/playback/graph/tracktion_EditNodeBuilder.cpp:602-650 - a clip at the session's own rate goes through a rate converter: not bit-exact, the top is cut, six times the CPU
- Why: the same way as sound-1: `HighQualityResamplerReader` works also at ratio 1.
- Measured at 48 kHz: 20 kHz 0 dB, 21 kHz -0.28 dB, 22 kHz -5.4 dB, 23 kHz -26 dB. 60 stereo clips, 30 s: 14.1 s of rendering against 2.4 s with the simple reader, 35 s with the stretcher of sound-1. Only the very top changes, but no null test against another DAW can come out clean.
- Fix: the patch of sound-1. After it the render is the file bit for bit (all 12 start / offset pairs tried, fractions of a sample too).

### sound-13 [MEDIUM] [PLAUSIBLE] engine/playback/graph/tracktion_WaveNode.cpp:952-965 - clips that really are stretched still fill their stretcher inside the audio block at every cut and every cycle pass
- Why: the patch takes away only the needless stretchers. Loops that follow the tempo and stretched vocals keep the cost measured in sound-1 (8 clips at the same place: 56 - 84 ms on the server for Polyphonic, 26 - 36 ms for Soloist). The second stretcher made on 24 December serves warp markers only.
- Fix: the same idea for clip starts and the cycle start: fill a second stretcher for the next known place on the StretchFiller threads, change places there. A larger job; decide after his next log with sound-1 fixed.

### sound-14 [GAP] [CONFIRMED] src/RenderDialog.h:1260 - a master render with a Solo left on gives only the soloed tracks and says nothing
- Why: the solo is lifted for stems only (`! j.master`), and only "Stems" reports muted tracks.
- Fix: keep the behaviour (other DAWs do the same), but add a line to `notes`: "Solo was on: only ... is in the file".

### Found here too, already reported by others (confirmed by measurement)
- render-settings-1 (no side-chain key in stems): bass stem -15.05 dB, in the mix -17.28 dB. - mixer-23 (solo on a bus is silent): -240 dB in playback and render. - render-settings-14 (freeze in a muted folder mutes the track): yes.
- mixer-4 (LUFS before the master fader): the order in `createMasterPluginsNode` confirms it; read, not measured.

# Part 2 - the inventory (signal path, element by element)

| element | what it does | verdict |
|---|---|---|
| plain clip, file at session rate | read from disk | sound-1, sound-12 |
| clip of another rate (44.1 in 48) | sinc converter | ok: -142 dB, also looped; playback = render |
| clip start / offset off the sample grid | rounding to a sample | ok (with the 0.501 of sound-1) |
| clip gain, fades | at the clip | ok: playback = render, bit for bit |
| speed-ramp fade | varispeed at the edge | ok after the ramp; the ramp itself not measured |
| looped clip | repeats without a seam | ok: -151 dB over the seam |
| reversed clip | plays backwards | ok: playback = render |
| speed, Polyphonic / Soloist / Beats | stretcher | sound-2, 3, 4, 13; timing right for clips from inside the file; Beats (SoundTouch) not measured |
| pitch | stretcher | ok: playback = render |
| speed without stretcher | varispeed | sound-5 |
| stretch markers | two stretchers, join 6 ms | sound-3 (first part); after a marker: read, ok |
| StretchFiller threads | fill on 3 threads | hand-over and closing read, no race found; failed reads: sound-2 |
| clip effects | plug-ins on the clip | read; not measured |
| plug-in node, bypass, de-click, silence gate | keeps the delay when bypassed, rests when stopped | ok (read) |
| latency compensation | all paths lined up | ok: a clip through 166 samples lines up; Low Latency: sound-8 |
| volume automation, reading | fine steps of 128 samples | ok: -88 dB between playback and render (block borders) |
| automation, writing (touch / latch) | records moves | not looked at |
| fader, pan, width, dual pan, polarity | gains, smoothed 15 ms | formulas and smoothing ok (read); which law: sound-6 |
| mute | track, with fade | ok; with a side-chain: sound-7 |
| solo, with sends | buses of the soloed track stay | ok for tracks; bus: mixer-23 |
| sends, post / pre fader, pre-FX | tap by place in the chain | level right except the pan law of the bus (sound-6) |
| track into track | sum before the destination's chain | level sound-6, stems sound-10 |
| folder bus | sum of its children | read; not measured |
| side-chain | key from another track | live and master render ok; stems: render-settings-1 |
| master chain, fader, master fades | in this order | ok; meters: mixer-4 |
| monitor (mono, polarity, DIM, reference) | playback only | ok: returns at once in a render |
| freeze / unfreeze | file instead of the clips | level ok, playback and render agree; sound-11 |
| render: warm-up, dropping the latency | half a second before the start | ok, starts on the sample |
| render = playback | the same graph | plain, 44.1, loop, speed, pitch, reverse: identical; exception: sound-2 |
| stems | one file per track | sound-10, render-settings-1 |
| rate conversion after the render | Resample.h, at the project's rate | order ok (read), quality not measured again |
| dither | once, 16 bit only | ok (read) |
| normalising, true peak, mono | after the render | read; ok |
| MP3 / M4A / OGG | encoder after a float / 24-bit file | read; not run |
| online render | block by block in real time | read; not run |
| metronome | click on the beat | ok: every beat, also the first one of each cycle pass; exact to the sample |
| count-in, pre-roll | time before the start | read only; not run |
| recording: latency offset | device + graph latency taken off | the code does it for audio and MIDI (read); no input in the test, not measured |
| device callback, output clipping | mutes one block at overload | read, ok |
| reading files on the audio thread | memory map, 3 ms limit in WaveNode, 0 ms in WaveNodeRealTime | sound-2, sound-11; page waits on the T9 cannot be measured here |

Not looked at: writing automation, warping by hand while playing, Melodyne (ARA) playback, hardware inserts, the Intel bridge's audio path and the DSP of our own plug-ins (the plug-ins area has them), PerfLog.h beyond its locks, real devices.

# The patch for sound-1, 2, 3, 4, 5 and 12 (paths inside tracktion_engine/modules/tracktion_engine, against 314ef0f)
Built on Linux and measured as written above. Not built with Apple clang. In EditNodeBuilder.cpp the merge of the other areas is changing the same file.
```diff
--- a/playback/graph/tracktion_EditNodeBuilder.cpp
+++ b/playback/graph/tracktion_EditNodeBuilder.cpp
@@ -451,7 +451,12 @@
                               && clip.getFadeInBehaviour() != AudioClipBase::speedRamp && clip.getFadeOutBehaviour() != AudioClipBase::speedRamp
                               && playFile.getSampleRate() > 0 && std::abs (playFile.getSampleRate() - params.sampleRate) > 0.5;
 
-    if (clip.canUseProxy() && ! clip.getWarpTime() && ! rateDiffers)
+    const bool plain = role != ClipRole::launcher && ! clipTimeRangeToUse.isBeats() && ! clip.getWarpTime() && ! clip.getAutoTempo() && ! clip.getAutoPitch()
+                        && clip.getPitchChange() == 0.0f && std::abs (clip.getSpeedRatio() - 1.0) < 1.0e-6
+                        && clip.getFadeInBehaviour() != AudioClipBase::speedRamp && clip.getFadeOutBehaviour() != AudioClipBase::speedRamp;
+    const bool sameRate = plain && std::abs (playFile.getSampleRate() - params.sampleRate) < 0.5;
+
+    if (sameRate || (clip.canUseProxy() && ! clip.getWarpTime() && ! rateDiffers))
     {
         assert (role != ClipRole::launcher);
         assert (! clipTimeRangeToUse.isBeats());
@@ -631,7 +636,7 @@
             auto modeToUse = timeStretcherMode;
             if (warpMap && modeToUse == TimeStretcher::Mode::disabled)
                 modeToUse = TimeStretcher::defaultMode;
-            if (rateDiffers)
+            if (rateDiffers || (plain && ! warpMap))
                 modeToUse = TimeStretcher::Mode::disabled;
             node = makeNode<WaveNodeRealTime> (playFile,
                                                toTime (clipTimeRangeToUse, clip.edit.tempoSequence),
--- a/playback/graph/tracktion_WaveNode.cpp
+++ b/playback/graph/tracktion_WaveNode.cpp
@@ -435,9 +435,11 @@
 
     void setPosition (SampleCount t) override
     {
-        if (std::abs (t - getReadPosition()) <= 1)
+        if (! resetNeeded && std::abs (t - getReadPosition()) <= 1)
             return;
 
+        resetNeeded = false;
+
         readPosition = (double) t;
 
         source->setPosition (TimePosition::fromSamples (t, destSampleRate));
@@ -518,7 +520,7 @@
 
     double speedRatio = 1.0, readPosition = 0.0;
     float gains[2] = { 1.0f, 1.0f };
-    bool failedToRead = false;
+    bool failedToRead = false, resetNeeded = false;
 
     SampleCount getReadPosition() const
     {
@@ -567,11 +569,12 @@
             || static_cast<decltype (numFramesToDo)> (numRead) != numFramesToDo)
         {
             destBuffer.clear();
+            resetNeeded = true;
             return false;
         }
 
         choc::buffer::copy (destBuffer, interleavedOutputScratchBuffer.getStart (numFramesToDo));
-        readPosition += numFramesToDo;
+        readPosition += numFramesToDo * speedRatio;
 
         return true;
     }
@@ -623,7 +626,7 @@
 
     void setPosition (SampleCount t) override
     {
-        if (std::abs (t - getReadPosition()) <= 10)
+        if (! (untouched && primedSpeed != playbackSpeedRatio) && std::abs (t - getReadPosition()) <= 10)
             return;
 
         readPosition = (double) t;
@@ -705,6 +708,7 @@
                 return false;
         }
 
+        untouched = false;
         readPosition += numFramesToDo * playbackSpeedRatio;
 
         return true;
@@ -756,10 +760,12 @@
         stepPrime (std::numeric_limits<int>::max());
     }
 
+    bool untouched = false; double primedSpeed = 1.0;
     int primeLeft = 0;       // Max Studio: output still to be thrown away
 
     void beginPrime()
     {
+        untouched = true; primedSpeed = playbackSpeedRatio;
         primeLeft = 0;
 
         if (latencySamples <= 0)
@@ -949,7 +955,7 @@
     {
         takeOver();
 
-        if (! notFilled && std::abs (t - getReadPosition()) <= 10)
+        if (! notFilled && ! primeFailed && ! (untouched && primedSpeed != playbackSpeedRatio) && std::abs (t - getReadPosition()) <= 10)
             return;
 
         notFilled = false;
@@ -1011,6 +1017,7 @@
             primeStretcher();
         }
 
+        untouched = false;
         assert (numChannels == (int) destBuffer.getNumChannels());
         const auto numFramesToDo = static_cast<int> (destBuffer.getNumFrames());
         int startFrame = 0;
@@ -1060,6 +1067,7 @@
     std::optional<juce::SharedResourcePointer<StretchFiller>> filler;
     std::shared_ptr<StretchFiller::Job> fillJob;
     bool notFilled = false, takenOver = false;
+    bool primeFailed = false, untouched = false; double primedSpeed = 1.0;
 
     void takeOver()
     {
@@ -1100,6 +1108,7 @@
     // to handle the stretcher's startup latency locally
     void primeStretcher()
     {
+        primeFailed = false; untouched = true; primedSpeed = playbackSpeedRatio;
         if (latencySamples <= 0)
             return;
 
@@ -1116,7 +1125,7 @@
         while (outputDiscarded < numToDiscard)
         {
             if (const auto numToPush = timeStretcher.getFramesRecomended(); numToPush > 0)
-                readSourceAndPushFrames (numToPush);
+                if (! readSourceAndPushFrames (numToPush)) primeFailed = true;
 
             // Only ever discard up to the target so the stretcher isn't left ahead of readPosition
             const int numThisTime = std::min (chunkSize, numToDiscard - outputDiscarded);
@@ -1308,7 +1317,7 @@
             reader->setSpeed (w.stretchRatio);
 
             for (auto& m : map)
-                if (toSamples (m.warpTime, sampleRate) == now && now > 0 && now != joinedInto)
+                if (toSamples (m.warpTime, sampleRate) == now && (now > 0 || w.stretchRatio != 1.0) && now != joinedInto)
                     reader->setPosition (toSamples (m.sourceTime, sampleRate));      // a marker right here: re-align
 
             auto part = destBuffer.getFrameRange ({ (choc::buffer::FrameCount) done, (choc::buffer::FrameCount) (done + n) });
@@ -2109,7 +2118,7 @@
     // N.B. floor rather than truncate so times before the clip start (which happen when a
     // block straddles it) round to the nearest sample like all the others
     return (int64_t) std::floor ((editTime - toDuration (editPosition.getStart() - offset)).inSeconds()
-                                  * originalSpeedRatio * audioFileSampleRate + 0.5);
+                                  * originalSpeedRatio * audioFileSampleRate + 0.501);
 }
 
 bool WaveNode::updateFileSampleRate()
--- a/timestretch/tracktion_TimeStretch.cpp
+++ b/timestretch/tracktion_TimeStretch.cpp
@@ -1144,7 +1144,7 @@
     // (the lead-in zeros above already line the output up for the plain sum; the fallback has its own)
     int getPrimeDiscard (int leadIn) const override
     {
-        return usingFallback() ? pitchFallback.getPrimeDiscard (leadIn) : leadIn + getLatencySamples();
+        return usingFallback() ? pitchFallback.getPrimeDiscard (leadIn) : (int) std::llround (getLatencySamples() * (2.0 - (double) ratio) + leadIn * (double) ratio);
     }
 
 private:
```
