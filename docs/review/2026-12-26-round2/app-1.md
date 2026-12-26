# app-1: vocal recording day (0.1.180, Linux, 2026-12-26)

Method: programs linked to the objects of the 0.1.180 build, using the real Project, TopBar, CompEditor and engine (`/tmp/app1`, `r.h` + one file per case). An own audio device plays at real-time pace and feeds the output
back into the input, late by exactly the latency it reports (in 700 + out 650 samples). The guide is white noise, so the place of a take is found to the sample by correlation. "lag" = samples the take lies late.
The app itself was run on Xvfb :101 for the Record menu and the messages; it has no audio input on Linux. Nothing ran on a Mac.

## Findings

### app-1-1 [HIGH] [CONFIRMED] graph/tracktion_CombiningNode.cpp:55-105 with tracktion_EditNodeBuilder.cpp:959-977 - one stereo clip anywhere on a track makes every mono clip on it 9 dB louder
- Steps: a mono vocal on a track; record one word over it from a stereo input (or drop any stereo file on the track, also a silent one far away).
- Happens (live, peak at the master, sine of 0.25): mono vocal alone -15.05 dBFS; after a punch at 6-8 s, measured at 1.6-2.3 s where only the old vocal plays: -6.02 dBFS. Same with a silent stereo clip at 16-18 s, with a 44.1 kHz file, and at speed 1.1.
  A render does the same: peak 0.1768 -> 0.5000; the stereo clip removed: 0.1768 again. A silent MONO clip: no change.
- Should: the vocal keeps its level.
- Cause: when a track has clips of both widths each mono clip gets a ChannelRemappingNode (1 -> 2). TimedNode::prepareToPlay gives ALL nodes of a clip the same buffer. The remap node adds channel 0 to channel 0 of the same memory (x + x), then
  that doubled channel to channel 1. Its ClearBuffers clears the node's own buffer, not the shared one. That is +6 dB. The other 3 dB are the pan law: a track with a stereo clip counts as stereo (VolumeAndPan.cpp, `sourceIsStereo`) and the mono law ends.
- Fix: do not remap inside the CombiningNode. In createNodeForClips call matchChannelCounts only for the SummingNode branch; in TimedNode::process, when the output has 1 channel and the destination more, add channel 0 to each destination channel.
  Then the 3 dB: give the upmixed mono clip the mono law's centre gain. Test: the four levels above must be equal.

### app-1-2 [HIGH] [CONFIRMED] audio_files/tracktion_AudioFile.cpp:143 with juce_WavAudioFormat.cpp:1345-1350 - after a crash up to the last 6 seconds of a take are not read; a take under 6 s comes back empty
- Steps: record, kill the app in the middle (SIGKILL), open the project, "Recordings found" > Add.
- Measured (48 kHz, stereo, 24 bit): killed at about 4 s: 1 138 540 bytes on the disk, reader says 0.0000 s. About 6 s: 1 691 500 bytes, 0.0000 s. About 11.5 s: 3 298 156 bytes, 6.0092 s. About 17.5 s: 5 027 692 bytes, 12.0145 s.
- Cause: the WAV header is brought up to date only every 48000 * 6 samples. The sound is in the file, but the data chunk says 0 or an old length; the reader mends only a chunk that is too LONG.
- Fix: (a) flush recordings every 24000 samples (a member set by the recorder, not the constant for all writers); (b) in the reader: when `data` is the last thing written and shorter than the rest of the file, and the rest is no known chunk,
  take the rest of the file. (b) also saves takes made by older versions. Until then such files must not be deleted: they can be mended.

### app-1-3 [HIGH] [CONFIRMED] devices/tracktion_MidiInputDevice.cpp:1297-1365 (applyRecording) with MidiClip.cpp:899 - a key let go in the count-in moves the MIDI clip: the end of what was played is hidden and silent
- Steps: count-in 1 bar, playhead at 6.0. Hold a key, press R, let the key go in the count-in, then play. The same after one key struck twice, overlapping; the same with Punch.
- Measured, 6 notes played at 6.4 to 8.4: nothing / a note / a chord in the count-in: clip 6.00-8.83, all heard. Key held before R: clip 4.13-6.94, 5 of 6 notes hidden. Same key twice: clip 4.43-7.25, 4 of 6 hidden. Punch 6-8: clip 4.78-6.60, 3 of 4 hidden.
- Cause: events before the start are deleted except note-offs. A note-off without its note-on stays, lies before the clip, mergeInMidiSequence pulls the clip's start back to it, and `setLength` then cuts the same amount off the end.
- Fix: after the deletion loop and updateMatchedPairs, remove every event with a time before startPos (all wanted notes were moved to startPos by then).

### app-1-4 [MEDIUM] [CONFIRMED] devices/tracktion_InputDevice.cpp:28-37, 278-284 - R on, I on, R off, I off, R on: the singer does not hear himself
- Measured at the output (mic -14 dBFS peak, heard = -18.0): R on -18.0; I on -18.0; R off -18.0; I off silent; R on again: SILENT, also 3 s later and while recording. Any rebuild of the graph brings it back.
- Also the other way: monitoring switched on while armed, then R off: the mic stayed open (-18.0) until Play.
- Cause: the graph is rebuilt only when `wasLivePlayActive` differs, and setMonitorMode (which rebuilds by itself) does not bring that mark up to date.
- Fix: in setMonitorMode set the mark of every instance from isLivePlayEnabled; keep one mark per target track, not one for the input.

### app-1-5 [MEDIUM] [CONFIRMED] devices/tracktion_InputDevice.cpp:34, Arrange.h:1140-1154, ChannelStrip.h:887-900 - the I button in the middle of a take ends the take
- Measured: recording, monitor mode changed: 300 ms later recording 0, playing 0. The take so far is kept.
- Fix: while recording rebuild the graph without stopIfRecording (a rebuild alone does not hurt a take: 5 rebuilds, lag 0 at both ends). Or refuse with "Stop the recording first".

### app-1-6 [MEDIUM] [CONFIRMED] devices/tracktion_WaveInputDevice.cpp:410-414, TopBar.h:947 - Low Latency (or a plug-in with delay added / removed) during a take: the rest of the take lies wrong
- Measured, a 20 ms delay on another track: Low Latency switched on in the take: start 0, end -960 samples (20 ms early). Plug-in added: end +960. Removed: end -960. A plug-in without delay, a new track, mute, arming a second track: 0.
- Cause: the graph's delay is read once, when the take begins.
- Fix: in acceptInputBuffer compare context.getLatencySamples() with the value the take was started with and drop / add that many samples at the change. Smallest step: Low Latency says "Stop the recording first".

### app-1-7 [MEDIUM] [CONFIRMED] playback/tracktion_DeviceManager.cpp:407-506 - playback stops by itself when the list of MIDI devices changes
- Steps: play; a MIDI port appears or goes (keyboard plugged in, switched off; another program's port). Here it was the first scan after the start.
- Measured: playing 1 before "Updating MIDI I/O devices", 100 ms later playing 0, playhead back at 4.0. During a recording it waits (session-6 holds).
- Fix: remember which transports play and where, and start them again after reloadAllContextDevices().

### app-1-8 [MEDIUM] [CONFIRMED] TopBar.h:1525-1538 - Stop during the pre-roll leaves a clip in front of the place he wanted
- Measured: pre-roll 1 bar, playhead at 6.0, stopped after 1.2 s: a clip 4.00-5.17 stays, over whatever is there, and both play.
- Cause: finishPreRoll trims only clips that reach past the start. Fix: a new clip that ends at or before `origin` is removed (its file stays on the disk).

### app-1-9 [MEDIUM] [CONFIRMED] TopBar.h:1492-1503, MidiInputDevice.cpp:714-716 - with pre-roll, what is played in the pre-roll is merged into the MIDI clip that is already there
- Measured: old clip 4-8, pre-roll 1 bar, playhead at 6: notes at 4.5, 5.0 and 5.5 (played in the pre-roll) are in the old clip and are heard.
- Cause: the recording really starts a bar earlier; only NEW clips are trimmed. Fix: give the engine the real start as the punch-in for MIDI, or drop recorded MIDI before `origin`.

### app-1-10 [MEDIUM] [CONFIRMED] MidiInputDevice.cpp:1425-1428 - Capture MIDI in a running cycle puts earlier passes in the wrong place
- Measured: cycle 3.75-6.25, played along for 6.2 s, captured: one clip 0-5.18 with notes from -0.5 to 5.0; two notes lie before 0 and are lost to view. Without a cycle it is right (within 28 samples at 48 kHz, server timing included).
- Fix: while looping, fold the notes into the cycle as a cycle recording does (one clip on the cycle, merged or as takes by the "MIDI in a cycle" setting).

### app-1-11 [MEDIUM] [CONFIRMED] devices/tracktion_WaveInputDevice.cpp:102-106 - the project's folder is gone, R again: the take is recorded somewhere else and its clip is silent
- Measured: folder removed during a take: on Stop "The recorded file is not there" (good). R again: it records; the file went to the program's current folder (/tmp/app1/Vox_Take_1.wav), the clip looks for another path: silent.
- On a Mac started from the Finder the current folder is "/", so probably a refusal naming "/" instead of the drive (not measured).
- Fix: when editFile's folder is not there, return an error "The project's folder is not there: ..."; never the current folder.

### app-1-12 [MEDIUM] [CONFIRMED] Arrange.h:6592 (cutUnder) is not used by recording - "Overlapping clips: layer them" OFF has no effect on a punch: old and new vocal both play
- Measured with the setting off: old 0-20 and new 10-12 both stay whole, both sound. (With the setting ON this is as chosen on 2026-11-19; still, while he sings a punch the old word is in his headphones and afterwards both play.)
- Fix: after a recording, with the setting off, cutUnder for the new clips, in the same undo step. Worth a question to the user: should a punch always replace?

### app-1-13 [MEDIUM] [CONFIRMED] Main.cpp:6253-6290 - after a crash "Their place in the song was not saved": it was
- Measured: the killed file's BWF time reference was 480000 for a take begun at 10 s and 192000 for a cycle at 4 s; the sound placed there lies on the song with lag 0. The app puts every file at 0:00.
- Fix: start the clip at `bwav time reference` / sample rate; on a track named like the file; change the text.

### app-1-14 [LOW] [CONFIRMED] devices/tracktion_WaveInputDevice.cpp:1021-1060 (splitRecordingIntoMultipleTakes) - takes of a cycle drift when the cycle is not a whole number of samples
- Measured at 97.3 BPM, 2 bars, 48 kHz: takes 1-7 lag 0, 1, 1, 2, 2, 3, 3. 131.7 BPM at 44.1 kHz: 0 up to take 8, then 1. Cause: cut by the length in seconds, played by whole samples. Fix: loopLength = the playhead's rounded sample count / sample rate.

### app-1-15 [LOW] [CONFIRMED] TransportControl.cpp:1474, WaveInputDevice.cpp (endPos, "shortest") - Punch started 50 ms before the end of the range records behind it
- Measured: range 6-8, start 7.95: clip 7.95-8.45. Fix: `>= end - 0.5 s` counts as past the range (then it starts 1 s before it, as at 8.5).

### app-1-16 [LOW] [CONFIRMED] TopBar.h:40 (TempoEdit::setBpm), 555, 580, 613 - the tempo can be changed during a take
- Measured: 120 -> 90 in the take: the playhead went from 5.47 to 7.42 in 0.12 s, recording went on; the rest of the take no longer fits the song. Fix: "Stop the recording first", as for the cycle.

### app-1-17 [LOW] [CONFIRMED] everything around "no input" - R with nothing armed: while the message is open the bar shows REC and red digits though nothing records; the text ("Recording is only possible  when at least one active input device ...") does not say what to do
- Proof: picture /tmp/app1/v2.png. Fix: check before `recording = true`; "Nothing is armed: click R on the track you want to record".

### app-1-18 [LOW] [CONFIRMED] Comping.h:226-275 - pieces are never joined again: 40 comp strokes over 4 s leave 71 clips (the sound is right). Fix: neighbours with the same take, gain and no gap become one clip.

## Seen once, cause not found (not a finding)
One take of 2.5 s came out 0.197 s long (/tmp/app1/b pdc, first run, a 21 ms delay on another track). Not again in 45 further runs of the same case, 60 of a shorter one and 370 takes in a row, partly with the CPU loaded.
If the user ever says "the take was cut short": look here first.

## Recording alignment (done-c9): it holds
Lag 0 samples at the start and at the end of every take, unless stated in app-1-6 / 14:
case | 48 kHz | 44.1 kHz | 96 kHz
---|---|---|---
from stop; REC while playing; count-in; pre-roll; Punch from stop and while playing; cycle, 4 takes | 0 | 0 | 0
buffer 64 and 1024: from stop, while playing, cycle | 0 | - | -
plug-in delay 1008 samples on the guide (4 cases), on the vocal track (from stop) | 0 | - | -
REC in pass 3 of a cycle; playing before the cycle; cycle + count-in | 0 | - | -
MIDI, key hit when the click is heard, 48 kHz: within 42 samples in every case (server timing included); 96 kHz: up to 320 on single notes.

## Fixes of round one tried again
session-3, 6 (device lost, sample rate changed, MIDI scan in a take), 7 (disk full), 9, 10, 33 (one step "Recording", also with pre-roll), c3-2 (playhead returns), c9-1, c9-1b, c9-1c, arrange-7 (comp joins): hold.
Not tried again: session-2, 11, 20, 21, c9-2, c9-6.
c9-5: holds only when the folder cannot be written; see app-1-11.

## Inventory
element | result
---|---
Record button / startRecording, stop, R twice quickly x10 | worked (takes under 10 ms give a message box)
Count-in 1 bar, at 6.0 and at 0; with cycle, Punch, pre-roll 2 bars | audio worked; MIDI app-1-3
Count-in 1 beat, 2 beats, 2 bars | in the menu, not measured
Pre-roll 1, 2, 4 bars (also clipped at the song's start) | worked; stopped early app-1-8; MIDI app-1-9
Punch: stopped before it (no clip), inside it, started inside, after it | worked; app-1-15. Punch with cycle on: refused with a message
Cycle takes: 1 pass, 2 (short second), 4, 7, 10 | worked, last full pass plays; app-1-14
Cycle switched on / off in a take (from outside the buttons) | take ends and is kept, as done-session says
Locate during a take | take ends and is kept, lag 0
Undo, redo of a take, its file after Undo | worked, one step
Comp window: choose by drag, undo x3, redo x3, trimmed clip, clip at -6 dB, 40 random strokes at 48 and 44.1 kHz | 0 of 398 places wrong, no dip at joins; app-1-18
Two tracks armed on one input | worked
Input monitoring auto / on / off, muted track | app-1-4, app-1-5; armed and playing back, mic and take are both heard
Disk full in a take and in a cycle (file size limit) | stopped, said, 5.2 s kept / 3 takes kept
Project folder removed in a take; R again | said; app-1-11
Device lost, another takes over | take kept, lag 0. No device left: REC stays lit with a standing playhead until Stop, then the take is kept
Sample rate changed in a take | take kept, lag 0
Save, Save As in a take | worked, lag 0, file stays in the old folder
Kill in a take, plain and cycle | app-1-2, app-1-13
MIDI plain, REC while playing, cycle merged and as takes, Punch, Capture while playing and after Stop | worked; app-1-3, 9, 10
Not reached: the R key by itself (xdotool gave no reaction, no window manager there: proves nothing), record trigger level, input gain in the file, Low Latency's own choice of plug-ins, retrospective audio (no command in the app), Chord Pads as an input, FaderPort / Komplete Kontrol record keys, MIDI "replace" mode, ripple of the live waveform,
the click's level and accent, 3/4 and 6/8 count-in, takes on Next / Previous / Explode, the recovery dialog itself on screen, takes longer than 20 s.

## Hand tests on the Mac (short)
1. Cable from output to input, click track, record 4 bars: the recorded click lies on the click (depends on what the interface reports).
2. Unplug the interface during a take: is the clip there, what does the status line say?
3. Song on T9, pull the drive during a take, press R again: which message?
4. Play, switch the keyboard off and on: does the song stop (app-1-7)?
5. Record 10 s, force-quit Max Studio, open again: how long is the recovered take (app-1-2)?
