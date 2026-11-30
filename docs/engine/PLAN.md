# Max Engine — our own engine instead of Tracktion Engine

User, 2026-11-19 01:42 / 02:01 / 02:04: "Bir oy ketsa ham sekinlik bilan o'zimizni dvijokka o'tishimiz shart" —
the goal is quality (faster, steadier, better sound), and in the end the engine is ours.

## Where we start (measured 2026-11-19)

- Tracktion Engine in the repo: tracktion_engine 396 362 lines, tracktion_graph 15 691, tracktion_core 4 878
  (`find … -name '*.cpp' -o -name '*.h' | xargs cat | wc -l`).
- Our code: src 82 446 lines, maxdsp 19 259.
- Our use of it: 134 different `te::` names, about 3 000 uses. Main.cpp 1 033, Arrange.h 445, Project.h 162,
  Session.h 127, ChannelStrip.h 122 (`grep -c "te::"`). The most used: TimePosition 374, WaveAudioClip 246,
  Track 240, Clip 219, AudioTrack 197, Edit 175, IDs 157, BeatPosition 155, Plugin 139, TimeDuration 137,
  AutomatableParameter 102, AuxSendPlugin 64, FolderTrack 57, TimeStretcher 48, ExternalPlugin 48, Renderer 39.
- CPU baseline (Logs/audioperf*.txt, the Mac mini, 64 tracks x 4 plug-ins, 48 kHz, buffer 512, 0 xruns):
  playing, follow playhead on: callback load avg 33.7 %, max 37.1 %, process 19.3 % of 10 cores (4 audio threads);
  follow off: avg 9.2 %, max 13.6 %, 13.0 % of 10 cores (10 threads); stopped: avg 6.9 %, max 7.9 - 8.5 %.
- Licences: Tracktion Engine GPL3 / commercial; JUCE AGPLv3 / commercial. JUCE stays (windows, audio devices,
  plug-in formats), so its licence question stays (TODO 305).

## How we go (the old engine keeps working until the new part is measured better)

Every step: the new part behind a switch (Settings > Engine), A/B against Tracktion, and only moved to the default
when it is measured equal or better. No step breaks old projects.

**The yardstick (first):** a set of test projects and their renders by Tracktion — audio clips (gain, fades,
offsets, reversed), pan, sends / returns, folder buses, automation (volume, pan, plug-in parameters), MIDI into an
instrument, plug-ins with latency (delay compensation), tempo changes, warped / stretched clips. Our engine's render
of each is null-tested against Tracktion's (the residual in dB; mixing paths without stretch must null to the
floating-point floor), and the CPU test (audioperf) is run on both.

| # | Part | What it replaces | Done when (measured) |
|---|------|------------------|----------------------|
| 0 | Yardstick: test projects, reference renders, null + CPU harness | — | runs on the server and the Mac in one command |
| 1 | Time and tempo: positions, beats, the tempo map (ramps, signatures) | te::TimePosition / BeatPosition / TempoSequence maths | Catch2: ours = Tracktion's to 1 sample on the test maps |
| 2 | **Playback graph**: compiled from the project, lock-free, multi-threaded, delay compensation; clip reader (gain, fades), plug-in node, mixer, send / return, folder bus, meter | tracktion_graph + the engine's node building | null vs (0) on every test project; CPU under the baseline above; 0 xruns |
| 3 | Audio files: reading, a read-ahead cache, the waveform pictures | te::AudioFile, the engine's reader cache | the same audio; opening a big project faster (time measured before / after) |
| 4 | Automation and MIDI playing in the graph | the engine's automation / MIDI nodes | null on the automation / MIDI test projects |
| 5 | Render (offline) on the same graph as playing | te::Renderer | render = playing, sample for sample; render speed vs Tracktion |
| 6 | Plug-in hosting: our wrapper on JUCE's formats + Max Bridge (state, latency, sidechain, bypass keeping latency) | te::ExternalPlugin, PluginList | every plug-in the user has loads (perf.log OPEN list); load time measured |
| 7 | Recording and input monitoring | te::InputDevice, recording | round-trip latency measured, punch in / out tests |
| 8 | Time-stretch / warp, ours (now Signalsmith Stretch - MIT, and SoundTouch - LGPL, through Tracktion) | te::TimeStretcher | listening + measured artefacts vs today's |
| 9 | The project model (tracks, clips, plug-ins, automation, undo) + opening every old project (.tracktionedit) | te::Edit and the rest | every project on T9 opens the same (a compare of tracks / clips / plug-ins / renders) |
| 10 | The UI moved file by file onto our model; Tracktion taken out | the remaining te:: uses | no te:: left; all self-tests pass |

The order is for quality first: the playback graph (2) is where speed and steadiness live, so it comes right after the
yardstick and the time maths it needs. The project model (9) is the longest part (most of the 3 000 uses) and comes
when the sound is already ours.

Time: an estimate, not a measurement — parts 0 - 2 are the first weeks; the whole move is longer than a month.
After each part the user gets a build with the switch to try.

## Rules

- Our code, standard C++20 (`maxengine/`, namespace `maxengine`), JUCE only where the OS or plug-in formats need it.
- Nothing taken from closed products. Tracktion Engine is open source (GPL3): we read it to know what must keep
  working, but write ours ourselves.
- Every claim of "faster" or "the same sound" comes with the number and how it was measured.

## Progress

**2026-11-21 (0.1.73; the app itself unchanged - the engine grows beside it):**

- Part 0, the yardstick - working: `tests/engine/run.sh <maxengine_tool> [<max_yardstick>]`. 17 audio cases and 10
  tempo cases (`tests/engine/make_cases.py`), each rendered by Tracktion (`tools/yardstick`, target MaxYardstick,
  `-DMAX_YARDSTICK=ON`) and by Max Engine, then null-tested.
- Part 1, time and tempo - `maxengine/Tempo`: on all 10 tempo cases (steps, ramps, bent and flat-ended curves, time
  signature changes, the beat as the signature's note, a point every beat as Grid to Audio writes) 173 beats each:
  seconds equal Tracktion's to 0 in 9 cases and to 2.1e-8 s in one; the same bar and beat in every row.
- Part 2, the playback graph - first form, `maxengine/Player`: clips (gain, 4 fade shapes), fader, pan (Max Studio's
  rule: the law for mono sources, balance for stereo and under the 0 dB law), mute / solo, master.
  Null against Tracktion (residual under the reference's RMS): 6 cases identical to the last bit; 7 cases 143 - 155 dB
  under (float rounding); 1 clip-edge case identical; 3 cases with clips starting between frames WITH fades 89.6 -
  95.6 dB under - there the reference's first fade block depends on its block size, ours does not (Player.cpp).
  Threads: 1 / 3 / 7 workers x blocks 512 / 64 / 333 give the same samples to the last bit; ThreadSanitizer: no race.
  Speed, the server (2 hardware threads), 64 tracks: 0.225 ms per 512-frame block on one thread (2.1 % of the
  block's 10.67 ms; worst 0.708 ms), 0.152 ms with one worker. Offline, 64 tracks x 64 s, whole process: Tracktion
  4.56 - 4.72 s (0.54 s of it start-up), ours 1.14 - 1.34 s, the two renders 139.8 dB apart. NOT yet a fair race:
  ours has no plug-ins, automation, meters, sends or folders yet - the number to keep is the one after those are in.

Next: sends / returns, folder buses and delay compensation in the Player (cases first), volume / pan automation
(part 4), reading files in pieces instead of whole (part 3), then the switch in Settings > Engine for playing a
project's audio tracks through it.

**2026-11-21, later (still 0.1.73; the app unchanged):**

- The Player is a graph in parallel steps now: every track / folder / bus track is a node, a node runs after the
  ones that feed it, nodes of one step run on the workers. Added: folder buses (nested too), sends before / after the
  fader into bus tracks (a bus sending on to another bus; a loop of sends is refused), mute / solo through folders,
  volume and pan automation (gains worked out every 32 timeline frames, straight between: the block size changes
  nothing).
- Yardstick: 35 audio cases + 10 tempo cases. 30 audio cases pass (16 identical to the last bit, 11 at the rounding floor - 131.2 to
  154.7 dB under the reference -, 3 between-frame fade cases 89.6 - 95.6 dB as before), 10 tempo cases pass, 5 differ ON PURPOSE
  (`tests/engine/expected_differences.txt`):
  - a PRE-fader send from a track with a MONO source: the reference puts it on the bus's left side only; ours on
    both. (To check in the app on the Mac: a mono vocal with a pre-fader send to a reverb bus - TODO 351.)
  - automation: the reference plays it about 15 ms late (measured, case 25: the exact curve delayed by 721 frames
    fits the reference to -96 dBFS; ours is -168 dBFS from the exact curve). Offline at block 512; in real time not
    measured yet.
- Also seen in the reference (kept the same in ours for now, to decide - TODO 351): a bus track (no clips) takes the
  pan LAW as a mono source does (-3 dB in the centre under the -3 dB law), and soloing a track silences the bus track
  its send goes to (the bus is not soloed with it).
- Threads: the same samples at 1 / 3 / 7 workers (folder + two chained buses in the test), ThreadSanitizer clean.
  One hang of the test run (1 in ~110, not caught again): the workers' wake-up was a std::counting_semaphore; now a
  condition variable with a 2 ms cap, quit set under its mutex; 150 runs of the suite passed after. Cause not proven.
- Speed (server, 64 tracks, one 512 block): median 0.14 - 0.30 ms (1.3 - 2.8 % of the block) over several runs. The
  WORST block cannot be judged on this shared server (a single-thread run showed 10.7 ms once - the machine itself);
  jitter is to be measured on the Mac, on the audio thread.

Next: delay compensation (needs plug-in nodes first: a test "plug-in" with latency in the yardstick), reading files
in pieces (part 3), the offline render behind the app's Render as the first way to HEAR it (part 5), then the
Settings > Engine switch.

**2026-11-21, third round (0.1.74 - the first thing of the engine IN the app):**

- Processors and delay compensation: `maxengine/Processor` (the interface a hosted plug-in will sit behind; test
  ones built in: gain, polarity, delay, latency). Compensation: the latest input of a node sets its time, clips are
  simply read that much later, feeds and the master's inputs wait in delay lines; automation is read at the
  signal's own time. A project with latency-reporting delays on tracks, a folder and a bus renders the SAME samples
  as without them (to the last bit, 0 / 3 threads, blocks 512 / 100). Against Tracktion's latency tester: 3 cases
  identical or at the floor from frame 4096 on (its tester fades in over its first block: up to 274 frames differ at
  the very start, nothing after).
- Part 3, files in pieces: `maxengine/Source` - a file is read in chunks (16384 frames) around the places it is
  played, ahead of them, by a loader thread; the audio thread only copies what is there; a chunk that is late plays
  as silence and is counted (`Player::underruns()`), nothing waits for the disk; chunks nobody is near are freed two
  blocks after they were let go. Tests: any place read = the file's samples (16 / 24 bit / float, mono); each chunk
  read once while playing through; real time with 2 workers = the offline render to the last bit with 0 underruns; a
  30 ms-per-read disk gives silence + a count and no block over 25 ms. Readers: WAV is ours; the app gives its own
  for the other formats. Sources at another sample rate than the project: not yet (refused).
- Clips are copied in runs now: 64 tracks, one 512 block, one thread: median 0.032 ms (0.3 % of the block), was
  0.14 - 0.30. The yardstick's numbers did not change by a digit.
- Yardstick: 38 audio + 10 tempo cases: 33 + 10 pass, 5 differ on purpose. Catch2: 21 cases, 187 assertions; 40 runs
  of the suite in a row pass; ThreadSanitizer clean (real-time loader included).
- IN THE APP: Action List > "Max Engine: Check This Project" (`src/MaxEngineCheck.h`). The open project is rendered by
  today's engine and by Max Engine and null-tested; the report: the difference in dB, the seconds each took, and what
  of this project Max Engine does not play yet (plug-ins, MIDI, stretched / pitched / reversed / looped clips, files
  at another rate ...). It changes nothing in the project or in how it plays.

Next: the app's plug-ins behind `Processor` (first Max Studio's own, then hosted ones), then MIDI into instruments,
sample-rate conversion, the stretch; the real-time device callback and the Settings > Engine switch.

**2026-11-21, fourth round (0.1.75):**

- A track's chain in its own order (`Track::chain`): inserts, sends (each a tap where it sits) and the fader in any
  order - a plug-in after the fader, a send between two plug-ins; master inserts; `ProcessContext` gives a processor
  the timeline time of its block (its own latency taken off) and whether the song runs.
- The app's plug-ins in Max Engine (`src/MaxEngineCheck.h`, `TeProcessor`): Max Studio's own and hosted ones are run
  through the engine's `Processor` (automated ones in the same 128-frame pieces today's engine cuts). Not yet:
  instruments (MIDI), rack instances, side-chain inputs.
- Files at another sample rate (`maxengine/Resample`): windowed sinc (Kaiser, 32 zero-crossings, table of 4096 steps)
  worked out from the file's own frame positions, in the reader - not on the audio thread. Measured against exact
  sines: 44.1 -> 48 kHz error 130.6 / 134.4 / 127.8 / 117.3 dB under the sine at 100 Hz / 1 / 10 / 18 kHz; 48 ->
  44.1: 138.3; 96 -> 48 at 15 kHz: 136.6; a 30 kHz tone going 96 -> 48 kHz: 125.1 dB down (no aliasing).
- "Max Engine: Check This Project" run in the app on the server (the 105 loop on 3 tracks, 9 s, 44.1 kHz):

  | project | today vs Max Engine |
  |---|---|
  | no plug-ins | 94.8 dB under the render (all of it today's engine: it leaves -119 dBFS on the file's own samples; ours plays them exactly, -176 dBFS) |
  | + Max Compressor / Channel EQ / Glow (32 frames latency) / G-Bus / a send to a bus | 90.2 - 94.7 dB |
  | + Max Verb on a bus | 76.6 dB (today's own run-to-run difference with the verb: 76.7 dB) |
  | comp + EQ + Glow + G-Bus + Verb + G-Bus on the master | 78.2 dB |
  | + Max Tape | 40.8 dB - its wow / flutter is random by design |
  | a 48 kHz sine file in the 44.1 kHz project, each against the exact sine | 1 kHz: today 138.7 dB, ours 138.1; 10 kHz: today 126.9, ours 137.3 |

- Learned on the way (each cost a wrong first reading - recorded so it is not met again):
  - today's engine runs the plug-ins 0.5 s (rounded up to blocks: 22528 frames at 44.1 kHz) BEFORE a render's start,
    the song not running; a plug-in with a free-running part (Max Verb's modulation) is that far on at bar 1. Our
    render has a pre-roll for it now (`RenderOptions::preRollFrames`); without it the verb case was 14.5 dB.
  - the yardstick's plain clips go through the engine's simplest rate converter, which the app does NOT use for
    such clips - its rate numbers (31 / 11 / 3 dB) say nothing about the app; the in-app numbers are the ones above.
  - `getVolumeDb()` of a fader goes through float; the check reads positions in double.
- An app bug found by it and fixed (0.1.75): a NEW Max Verb put on a bus track is meant to start all wet (review
  AE10) - the project's state said 100 %, but the parameter that is played stayed at 25 % until the project was
  opened again (then it jumped to 100 %). Both are set now.

**Round five (2026-11-22, 0.1.81): side-chains; today's engine and the top of the band.**
- Side-chains (keys). `Insert::sidechain` names the track whose output - after its inserts and fader - an insert
  hears; `Processor::processKeyed` gets it (null = silent). The keyed track runs after its key in the graph; a loop
  of keys, a track keyed by itself and a keyed master insert are refused. Delay compensation: the key waits in a
  delay line when it is the earlier one; when it is the later one the whole keyed track starts later.
- A rule read in today's graph builder and kept: the key is taken BEFORE the source track's mute, so a muted (or
  not soloed) track still keys - unlike a send, which a track that is not heard does not feed.
- Tests: Catch2 29 cases / 308 assertions (two for keys: the arithmetic, order, mute, refusals, the project file;
  and five placements of latency around a chain of keys - the same samples to the last bit at 0 / 3 threads and
  512 / 100 frames; run 20 times). The yardstick's 43 cases as before.
- In the app: "Max Engine: Check This Project" plays side-chained plug-ins - the key laid out by the plug-in's
  wires into a wider buffer, as today's engine does (wires with a source channel under 2 from the track, the others
  from the key; no wires: no key, there too). A key from anything but another audio track is listed as not played.
- **Found: today's engine turns the top of the band down in every clip**, also in files at the project's own rate
  (the app's check on the server, 44.1 kHz, the vocal and white noise, 16-bit and float files alike): against the
  file itself 0.00 dB up to 18 kHz, -1.0 dB at 19 - 20 kHz, -7.5 dB at 20 - 21 kHz, -29 dB at 21 - 22 kHz. Max Engine
  reproduces the file to 150 dB. Why in today's code is not read yet (a clip seems to go through its rate
  converter's filter always). It is what was called "today's engine's own -119 dBFS" on the 105 loop, which has
  little up there.
- So the check's report gained a second line, the null below 16 kHz (`maxengine::lowPassed`, 127 taps), shown when
  the whole-band number is much worse: plain project, the vocal - 59.1 dB whole band, 129.4 dB below 16 kHz; white
  noise - 11.3 dB and 117.2 dB.
- Side-chain in the app (the plain compressor on track 2 keyed by track 1, `MAXSTUDIO_EC_FX=sc`; `scmute`: the key
  track muted), below 16 kHz: the vocal 124.0 / 121.6 dB; bursts of noise with nothing above 12 kHz 124.2 / 121.3 dB
  (there the side-chain changes the render by -41.8 dB re its level, the same in both engines - the compressor
  works only lightly at these settings, so this is not a hard test of its depth). With full-band white noise as
  the key: 34.5 / 30.6 dB - today's key has lost its top band (the finding above), so its compressor hears a lower
  level; not a fault of the key path, which the 12 kHz case shows.

Next: instruments and MIDI (so real projects can be checked whole), rack instances; why today's engine filters a
clip at its own rate (read its WaveNode); then real time: the device callback on the Player and the Settings >
Engine switch.

## Round six (2026-11-30): MIDI into instruments, in the engine alone

- `Project`: a track may hold `midiClips` (`start`, `length`, `mute`, `notes[start, length, note, velocity, channel]`; JSON
  `"midiClips"`). A track with MIDI clips is stereo and its first insert is normally an instrument.
- `Processor`: `acceptsMidi()` and `processMidi(l, r, n, events, count, ctx)` (events sorted, `frame` is inside the block;
  the default `processMidi` calls `process`). Built-in test instrument `"sine"` (params `db` default -12, `release` frames
  default 48, `latency` frames reported and really delayed): a sine per key, level = `db` x velocity/127, a straight
  release, voices add up.
- `Player`: events per track are built once from the clips (note on at `round((clip.start + note.start) * sr)`, note off at
  `round(end)` cut at the clip's end and never before on + 1; a note starting at or after the clip's end, with velocity 0,
  or in a muted clip is not played; off before on at one frame, so a repeated key re-triggers); each block the insert
  gets the events of `[timelineFrame, +n)` by binary search; a seek (`setPosition`) resets MIDI-accepting inserts, so no
  note hangs. Delay compensation covers instruments like any insert (clips and MIDI are read at `b0 - inLatency`).
- Tests (`tests/test_midi.cpp`, 6 cases, 35 in all, 1358 assertions, all pass; Release, server): a note starts at its
  frame (first sample at 7201, phase 0 gives 0 at 7200), ends at its off frame + 48 release steps, peak = 10^(-12/20)
  within 0.002, 440 Hz counted as rising zero crossings (87-89 in 0.2 s); velocity 64 / 127 level ratio within 0.01;
  an octave up doubles the crossings; two notes = the sum of the two alone (< 1e-6); cut at the clip's end; muted clip /
  track silent; the same samples (exact `==`) at threads 0 and 3 and blocks 512 / 100 / 333 / 1; a 700-frame instrument
  latency plus a 123-frame effect elsewhere change no sample (exact `==`); a seek frees a held note, hard-right pan
  leaves the left side at exactly 0.
- Not measured yet: the app side (Tracktion MIDI sequences -> `MidiClip`, hosted instruments), timing against today's engine.

Next: app side of MIDI in "Max Engine: Check This Project" (src/MaxEngineCheck.h), then rack instances, the real-time
device callback and Settings > Engine switch.

## Round seven (2026-12-01): Max Engine in real time (0.1.125)

- `src/MaxEngineLive.h`, `MaxEngineLive::Session` (an `AudioIODeviceCallback`): Action List > "Max Engine: Play This Project (experimental)" and
  "Max Engine: Stop". At Play the open project is built with the check's `build()` at the device's sample rate and played by OUR `Player`
  (`realTime = true`: files read ahead by the loader thread, `process()` never waits for the disk; up to 3 worker threads), added as a second
  callback to the app's device (JUCE sums callbacks; today's engine is silent meanwhile). Today's engine is taken down for the project with
  `Edit::ScopedRenderStatus` for as long as Max Engine plays - the plug-in instances are the project's own - and put back at Stop. While
  it plays the project cannot be replaced (`openProject` refuses under a render): Stop first. The playhead follows what is heard (30 Hz);
  the end of the project (+2 s) or a device sample-rate change stops it; the status line reports the disk underruns at Stop.
- Today's Play button, recording, the click, loop and the app's meters are NOT connected to it (meters follow today's engine). A snapshot:
  edit, Stop, Play again.
- Rack instances: the app does not use Tracktion racks anywhere (only the check listed them as "not played"), so no work was spent on them.
- NOT run (syntax check only): needs the Mac. Test hook MAXSTUDIO_SHOT=enginelive prints ENGINELIVE lines (start, position and underruns after 3 s, stopped).
  What to look at: does it make sound; does the playhead move; underruns 0; does Stop bring today's engine back (Play button works again).

## Scope check (2026-12-01, user: "we are building the DAW as if from the beginning")
What exists: project model, playback graph, delay compensation, tempo map, sample-rate conversion, MIDI into instruments, the check, an experimental real-time session.
What full replacement of Tracktion would still need (and the app's model, ~15k lines in Main.cpp, is Tracktion's Edit): plug-in hosting and state, automation, edit file format and undo, clip editing, time-stretch / pitch, recording, MIDI devices and control surfaces, the meters, the transport. That is a rewrite of the app's core, not a next step.
Proposal given to the user: freeze Max Engine at "check + experimental live play"; keep it only where it gives a concrete gain (e.g. the measured 19 - 22 kHz roll-off of today's engine, exact repeatable renders); do not start the Settings > Engine switch or further parts without a stated reason. Waiting for his decision.
