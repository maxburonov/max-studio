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
