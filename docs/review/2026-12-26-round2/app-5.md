# app-5 - delivery: render, stems, bounce, freeze, queue (0.1.180)
5 HIGH, 3 MEDIUM, 9 LOW. All CONFIRMED by running unless a line says otherwise.
How it was proved: /tmp/app5/a.cpp, a program linked with the build's own objects, calling the real RenderDialog::renderPiece, Project::loadForRender / openProject, setFrozen; playback through the hosted device;
the difference of two sounds in dB under the first one ("null"). And the app itself (Linux, 1600 x 1000, mouse and keys) for Bounce in Place, the Render window and the queue.
Test song: kick (volume rides), bass with Max Compressor keyed by the kick and playing into another track, 44.1 kHz vocal following the tempo (Soloist) with fades, pan ride, linear-phase EQ and a send, echo bus,
folder with a reversed clip and a sampler track, compressor and -1.5 dB on the master.

## What holds
- Mix render against live playback: bit for bit the same (first 11.5 s of 12) at 48 kHz 4/4 and 44.1 kHz 6/8 (buffer 512) and 96 kHz 6/8 (buffer 128). The same render twice, and the queue against the window: no difference.
- Stems add up to the mix without master effects and master at 0 dB: -150 dB, except finding 4.
- Frozen Kick / Vox / Rev / Midi against not frozen: -136 to -144 dB, except findings 4 and 5. A render while a track is frozen does not use the frozen file and is right.
- WAV / AIFF / FLAC x 16 / 24 / 32 x five sample rates, OGG and MP3 x five rates: right length, no offset. 24-bit at the song's rate -143.6 dBFS error; other rates -114 to -115 dBFS against another converter; MP3 320 -92.6 dBFS and in time.
- Loudness, measured again with ffmpeg: -16 and -23 LUFS reached exactly; where the peaks are in the way the file stops at -1.0 dBTP and it is said. Wrap = tail folded in (-117 dB). Mono = (L + R) / 2 (-117 dB). Online = offline (no larger than the float rounding, -115.7 dB).
- Cancel with Esc in the first of ten stems: everything stops, no file left, the Render window comes back.

## Findings
### app5-1 [HIGH] tracktion_AudioClipBase.cpp:2440 (beginRenderingNewProxyIfNeeded), :341 (initialise) - a reversed clip is silent, and every render of it hangs, when its helper file is no longer in the Temporary folder
- Steps: a project with a reversed clip; its Temporary/edit_.../render_*.wav is gone (another Mac; not used for 60 days; or after a day when the folder is over 750 MB / 1000 files - tracktion_TemporaryFileManager.cpp:184). Open it and play, or render it from the queue.
- What happens: the file is never made again. In the app the clip is empty (proof_blank_reversed.png); playback equals the mix without that clip (-143 dB). The render stands at 0.0 % for ever: in the app's queue 90 s, until Cancel was pressed (proof_queue_hang.png); the rest of the queue does not run.
- Why: the project is opened without proxies, so canUseProxy() is false and beginRenderingNewProxyIfNeeded returns at once - the reversing is only started there. isGeneratingPlaybackFile() still says "coming", so the render waits; during a render the clip's timer does nothing (isAllowedToReallocate).
- Fix: at the start of beginRenderingNewProxyIfNeeded: `if (shouldAttemptRender() && ! getAudioFile().isValid()) { if (! isTimerRunning()) startTimer (1); return; }`. And before a render starts (RenderView::render, before ScopedRenderStatus; also Freeze): call sourceMediaChanged() on clips that are still generating and pump messages until none is (limit 60 s, then an error that names the clip).
  Tried: sourceMediaChanged() on the clip after opening: the file is there within 1 s, playback and render have the sound. (The line in beginRendering... itself was not built.)

### app5-2 [HIGH] tracktion_NodeRenderContext.cpp:376, 389, 463 - the drive gets full: a cut-off file is reported as finished
- Steps: render 12 s, 24-bit WAV, onto a drive with 1 MB free.
- What happens: a 1048576 byte file, 3.64 s of 12 s; no error, no note, render.log says "done". AIFF the same (3.73 s). In the queue it is "Done"; Bounce in Place uses the same function and then mutes or deletes the original.
- Why: writeAudioBlock returns failed, renderNextBlock answers `return true` (= finished) without setting owner.errorMessage. (Mono / other sample rate go through finishFile, which does say it.)
- Fix: at both places `{ owner.errorMessage = TRANS ("The file could not be written: is the drive full?"); return true; }`. In RenderView::render also compare the length of the file with the asked range (not with Trim).

### app5-3 [HIGH] tracktion_FloatAudioFileFormat.cpp:172 - the drive gets full during a render with a level (Peak / LUFS) or during Freeze: endless loop
- Steps: as app5-2 with "Peak -1 dB"; or Freeze with the Temporary folder on a full drive.
- What happens: the program never comes back (stopped after 25 s and, in another run, 300 s; Freeze after 30 s). The stack stands in FloatAudioFormatWriter::flush. From the lines: Cancel cannot help, it is looked at only between blocks; Freeze renders inside the click, so the window stands still.
- Why: `while (output->getPosition() < headerSize) output->writeByte (0);` - when nothing can be written the position does not move. write() also ignores the result of writeFloat.
- Fix: `if (! output->writeByte (0)) return false;` (writeHeader and flush return bool), and in write(): `if (! output->writeFloat (val)) return false;`. Needs app5-2 so that the error is said.

### app5-4 [HIGH] RenderDialog.h:1610 (BusFeed) - side-chain ducking is lost in the stem and the Freeze of a track that other tracks play into
- Steps: Bass with a compressor keyed by the Kick, the Bass's output is the track "Low". Stems: every track (the Bass is in the stem of Low). Or freeze Low.
- What happens: in that stem the Bass is not ducked. Stems against the mix -23.8 dB (without the routing -151.6 dB); live with Low frozen against not frozen -30.7 dB. With the Kick routed into Low too it is right.
- Why: the fix of round one collects keys only from the tracks that are asked for, not from those that play into them.
- Fix (built and measured: -151.6 dB): after line 1610
  `juce::BigInteger inputs = tracks; for (bool more = true; more;) { more = false; for (int i = 0; i < all.size(); ++i) if (auto* at = inputs[i] ? nullptr : dynamic_cast<te::AudioTrack*> (all[i])) if (auto* dst = at->getOutput().getDestinationTrack()) if (auto k = all.indexOf (dst); k >= 0 && inputs[k]) { inputs.setBit (i); collect (*at, false); more = true; } }`
  and `juce::BigInteger in = inputs, feeders;` in place of `in = tracks`.

### app5-5 [HIGH] tracktion_EditNodeBuilder.cpp:1131 - a frozen track stops dead at the end of its last clip: reverb, echoes and the release of a synth are gone
- Steps: one short clip with Max Verb on the track, freeze, play.
- What happens (level in the 0.5 s after the clip's start / the next 0.5 s): Max Verb live -19.7 / -37.0 dB, frozen -20.3 / silence; 4OSC with 1.5 s release -15.2 / -27.4, frozen -17.5 / silence; Delay -21.9 / -27.7, frozen -21.9 / silence. Cut at a level of -10 to -54 dBFS.
- Why: the frozen file is played for getLengthIncludingInputTracks() only, although the file is longer (3.11 s for a 1.2 s track). Besides, the file itself ends early: Delay reports no tail, and the end allowance stops at the first quiet block (Max Verb with long pre-delay: file 1.2 s).
- Fix: line 1131: the range up to the file's own length (`TimePosition() + TimeDuration::fromSeconds (AudioFile (...).getLength())`). In AudioTrack::freezeTrack render 10 s more and cut the silent end, as Bounce does (RenderDialog::cutSilentEnd). (Not built.)

### app5-6 [MEDIUM] Main.cpp:6675 - Bounce in Place: a send before the fader comes out quieter by the fader
- Steps (in the app): track with its fader at -12 dB and a pre-fader send at 0 dB, Bounce with the default settings.
- What happens: the bus was at -25.75 dB, after the bounce -37.75 dB: 12 dB too quiet. A send after the fader is exact.
- Why: the file already has the fader in it, and the copied pre-fader send takes its sound from the file.
- Fix: when the track has an enabled send before its fader (and "Keep the sends" is on), bounce it as with "With volume and pan" off: the fader, pan and rides go to the new track, the file is without them. The sound is the same and both kinds of send are right.

### app5-7 [MEDIUM] RenderDialog.h:737, 849 - "Online render" and "Also an MP3" are not visible in the Render window
- Steps: open Render at its default size (Linux, text size as delivered). The loudness chips need two rows, so nothing is left for the last row of WHERE; its two switches have no height. With the window 78 px taller (s19.png) they are there.
- On the Mac the letters have other widths: to be looked at by hand (below). A larger text size makes it worse.
- Fix: work the height out: in the constructor `setSize (780, 642 + jmax (0, levelChips.heightFor (780 - 60) - 28))` and a minimum height for the window.

### app5-8 [MEDIUM] Arrange.h:2584 (thumbnail made at :2427) - after a project is opened, a reversed clip is drawn forwards
- Steps: open a project with a reversed clip. Its picture shows the hit at the start, the sound (and the bounce below it) swells to the end: proof_reversed_drawing.png.
- Why: the thumbnail is made from getPlaybackFile(), which is the already reversed file, and is then mirrored once more.
- Fix: make the thumbnail from getOriginalFile() when the clip is reversed (the mirroring then is right); check AudioEditor.h:169 for the same. (Clip just reversed in a running session: not tried.)

### app5-9 [LOW] RenderDialog.h:1828, tracktion_Renderer.cpp (performNormalisingAndTrimming) - the time stamp (BWF) is missing in many files
- A 24-bit WAV at the song's rate has bext with time_reference 96000 for a start at 2 s. With another sample rate or any level there is none (also mono and wrapped tail: the same writer, from the lines). Fix: hand p.metadata plus the BWF start (at the new rate) to finishFile; the same in the engine's second pass.
### app5-10 [LOW] RenderDialog.h:1391 - no tags: title, tempo, date are in no file
- "bpm" is set but arrives nowhere (looked at with ffprobe: WAV, FLAC, AIFF, OGG; the MP3 has no title either). Fix: ID3 title / BPM through LAME (id3tag_set_title, TBPM), acid chunk or INFO for WAV.
### app5-11 [LOW] RenderDialog.h:1820 and the engine's Ditherer - 16-bit files sit half a step too low
- Mean error -0.50 LSB in both ways to 16 bit (24-bit steps cut off, not rounded). Not audible; fix: add 0.5 / 32768 before writing.
### app5-12 [LOW] tracktion_Renderer.cpp:480 - "Peak -0.1 dB" gives -0.144 dB, "Peak -1 dB" gives -1.044 dB in stereo at the song's rate; mono gives exactly -0.1 / -1.0. Fix: take the factor 1.005 and the 2 / 32768 out.
### app5-13 [LOW] tracktion_EditNodeBuilder.cpp:418 - a render started less than about 0.15 s after Reverse (300 s clip), or in the same step after Save As, has silence in place of the clip, without a word
- By hand hardly reachable, by a macro or Max AI step it is. The waiting of app5-1 cures it.
### app5-14 [LOW] Main.cpp:6522 (BounceWindow) - Return does nothing in the Bounce window unless the name field has the cursor (pressed twice in the app); with several tracks that field is off, so Return can never work. Fix: keyPressed: Return = Bounce, as in the Render window.
### app5-15 [LOW] RenderQueue.h (updateButtons) - buttons that are off look the same as buttons that are on
- s16c.png: all pieces done, "Render all" bright blue; s24.png: nothing selected, "Render selected" and "Remove selected" as if on. Fix: draw a disabled FlatButton at 40 %.
### app5-16 [LOW] RenderDialog.h (ranges) - "Each marker region": what lies before the first marker is not rendered and nothing says so (markers at 2, 6, 9 s: files from 2 s on). Fix: a line under the strip: "0:00 - 0:02 before the first marker is not in".
### app5-17 [LOW] MaxComp.h - the second Play from the start is not quite the first one
- Kick + keyed bass: overall 0.185 dB apart, -20 dB under the signal at the start, gone after about 12 s, although 20 s of silence ran through in between. Without Max Compressor the second Play is equal (below -140 dB after the first 0.5 s). Renders always start fresh and are equal. Fix: reset the detector and gain when playback starts.

Seen, not a fault: a range that starts in the middle of a stretched clip has the stretcher in another phase than the whole song (hits 0.42 - 0.58 ms apart); compressors, echoes and reverbs start cold at the start of a range.

## Inventory
| element | result |
|---|---|
| Source: master mix, stems of every track, stems selected, one mix | ok, stems: app5-4 |
| Range: song, cycle, selection, selection without one (cycle, said), clips, no clip (nothing) | ok (names and times of the jobs) |
| Range: markers, two of the same name, "/" and "?" in a name | ok / app5-16 |
| Tail 0 / 1 / 4 s, wrap | ok (2 and 8 s not tried) |
| Trim silence | ok, also with -14 LUFS |
| WAV, AIFF, FLAC, OGG, MP3; 16 / 24 / 32; five rates | ok; 32 with AIFF / FLAC gives 24, said |
| M4A | not reached (needs macOS) |
| Quality 256 / 192 / 128 | not reached |
| Mono, dither, master effects off | ok / app5-11 |
| Seven levels | ok / app5-12 |
| Online render | ok; the switch: app5-7 |
| Also an MP3 (from 96 kHz) | made, 48 kHz; the switch: app5-7 |
| $project $region $track $bpm $key $date, empty name | ok (key empty in the test song) |
| Name taken (queue, file made meanwhile) | ok, new name |
| Replace a file of the same name, folder menu, Render into the project's folder | not reached |
| Add the result to the project | not reached |
| Render button, Esc in a render, window afterwards | ok |
| Return in the Render window | not reached |
| Queue: add ten stems, open, Render all, statuses after a restart, whole song from the File menu, Cancel | ok / app5-1, app5-15 |
| Queue: Render selected, Remove selected, missing plug-in | not reached |
| Bounce: keyed bass into a track, stretched vocal, reversed, sampler, pre-fader send | ok / app5-6; Undo brings all back, the render is the same |
| Bounce: source kept / deleted, tail in the clip, 24-bit, normalised, without effects, without volume, only some clips | not reached |
| Freeze: Kick, Low, Vox, Rev, Midi; unfreeze | ok / app5-4, app5-5; Bass is refused with a reason |
| Freeze from the button in the app, freeze point elsewhere, Freeze with rides of a plug-in | not reached |
| Full drive | app5-2, app5-3; OGG, FLAC and MP3 fitted in, so not tried there without a level |
| Solo left on, muted folder | not tried again (round one) |
| Tempo changes inside the song, Glue, Match to Reference render | not reached |

## By hand on the Mac
1. Render window at its normal size: are "Online render" and "Also an MP3" at the bottom? Also with text size 120 %.
2. M4A at 96 kHz and 320 kbps: is a file made, does it play?
3. Freeze a vocal with a reverb plug-in of another maker, listen to the last word.
4. A project with a reversed clip copied to another Mac: does the clip sound?
