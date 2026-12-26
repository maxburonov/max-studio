# Fixed: code10-9.md (fixer c9, branch fix-c9, 2026-12-26)

Method: programs linked to the real engine (0.1.179 objects, "after" = this worktree's playback unit), hosted device, real-time pace, Linux; in /tmp/c9fix (loop, mid, t1, t2, t5, t6, t10, two). Nothing ran on a Mac.
number | state | what was changed | by hand

- c9-1 | fixed, audio | the input block gets the place of the block that is about to be played (EditPlaybackContext::getUnloopedStartOfNextBlock). A track's own output as input keeps the old way: its stream time was right already (the proposed fix would have moved it) | cable output -> input, click, REC while playing: the recorded click lies on the click
- c9-1b | fixed, new | REC while a cycle goes round (or when the device's latency is shorter than the wait): silence was put before the take and the first block dropped with it, one more buffer early | the same in a cycle, REC in the 2nd pass
- c9-1c | fixed, MIDI | a note lies where the song was HEARD when the key was hit; it was off by 2 x output latency - 1 buffer. The same for the overdub heard in the next pass, and Capture MIDI | play along with the click, look at the notes
- c9-2 | fixed | Project.h: dm.setCpuLimitBeforeMuting (1000.0). A block that is too slow still crackles | record with the CPU at its limit: the take has no holes
- c9-3 | fixed | the gain ramp does not start from the last pass at a clip's start (plain and stretched) | cycle over a kick, unmute it: the first hit is whole
- c9-4 | fixed | a new graph knows a track heard through a soloed bus as playing | solo a reverb bus, edit while playing: no click
- c9-5 | fixed | the three reasons are returned as errors | recording folder gone, REC: the message names the folder, nothing records
- c9-6 | fixed | a take that was prepared and never started deletes its empty file (WaveRecordingContext's destructor) | two inputs, one cannot record: no empty file in Audio

## Numbers, before -> after
Audio loop-back, clicks every 0.5 s, latency reported by the device and taken off by itself; samples off (minus = early), every click the same:
case | buffer 512 | buffer 128
from stop | 0 -> 0 | 0 -> 0
REC while playing | -512 -> 0 | -128 -> 0
count-in | -512 -> 0 | -128 -> 0
cycle from stop, all takes | 0 -> 0 | not run
cycle, REC in pass 2, all takes | -1024 -> 0 | -256 -> 0
count-in and cycle, all takes | -512 -> 0 | not run
Punch, REC while playing | -512 -> 0 | not run
REC off while the song goes on | -512 -> 0 | not run
with a plug-in delay of 2400: from stop / playing / count-in | 0 / -512 / -512 -> 0 / 0 / 0 | not run
a track's output: from stop / playing / count-in | 0 / -512 / 0 -> 0 / 0 / 0 | not run
Punch 0.8 - 2 from stop was 0 before in my run (the tester had -512 in his); 0 after. Its file starts and clip edges are right (2 - 4 stays 2 - 4).

MIDI, a key hit at the moment the click leaves the output, mean samples off (single notes scatter by up to about 165, the server's timing):
case | before | after
buffer 512, output latency 608: playing / cycle / cycle pass 2 / count-in / punch | +704 / +703 / +704 / +715 / +719 | -1 / +4 / +10 / 0 / -1
buffer 512, output latency 608, from stop | +704 by the formula (measured only with plug-in delay 2400: +727) | -2 (with the delay: +1)
buffer 512, output latency 0: from stop / playing | -513 / -519 | -1 / -1
buffer 128, output latency 224, playing | +340 | -7
Capture MIDI while playing / after stop | +333 / +224 | 0 / -1

CPU: 60 blocks of 14 ms in a take: 28 holes, 299 ms gone -> 0 holes, 4.0 s of 4.0 s.
Clip gain at the start of the next pass (first 2 ms): unmuted -14.1 (tester) -> -9.0 dB; 0 -> -24 dB: -12.8 (tester) -> -33.0 dB. Plain and stretched.
Solo of a bus, 4 rebuilds: biggest step 0.327 (tester) -> 0.046 (a clean sine 0.046), drops 3 (tester) -> 0.
Takes, cycle split, silence at the start, punch, stop, track deleted, context taken down (t2, 15 cases): as before but for the shifted place, 0 breaks. 232 random actions in 40 s: 0 bad blocks.
Syntax check: main and engine clean.

## Not proved
- The live waveform: read only. It is fed the very blocks the file gets, so it follows the file.
- On a Mac nothing was measured; how exact it is there depends on the latency the interface reports.
- The very first case after the test device is opened runs without the device's latency (1232 off, before and after alike): left out as a fault of the test; the same case run again gives 0.
