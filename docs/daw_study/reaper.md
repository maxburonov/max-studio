# 300 - Reaper study (reference DAW #1)

**Method.** REAPER v7.48 (the user's own install, Mac mini), driven by computer use. Two sources only:
1. what the app shows: windows, settings pages, menus, meters (read, Cancel - nothing of the user's changed);
2. **renders of our own test signals, measured to the sample** (32-bit float WAV, 48 kHz). The test projects are
   our own text `.rpp` files (Reaper's plain-text project format, used as a documented file format); signals,
   projects and scripts are in `docs/daw_study/reaper_tools/`, renders on the Mac in
   `~/Music/Max Studio Test/DAW Study Reaper/`.
No code, binaries or internal files were looked at. Each item: **what it does / how measured / what Max Studio does**.

Date: 2026-11-11 19:42-20:20. Gain values below are linear amplitude ratios read from the renders
(DC 0.5 in -> out / 0.5; stereo test = 1 kHz in L, 2 kHz in R, each channel separated by a DFT), 6 decimals.

---

## A. Measured (renders)

### A1. Track fader = plain linear gain, 64-bit float mix, no clipping inside
- Fader 0.5 -> output exactly 0.250000 (DC 0.5 in); fader 2.0 -> 1.000000. A +3 dBFS float sine passes a track
  unchanged (peak +3.000 dBFS). Master summed 4 x 0.5 impulses to **2.000000 (+6 dBFS) unclipped** in a float render.
- Project setting: track mixing 64-bit float.
- **Max Studio:** same (float path end to end, fader = exact linear gain). Already our design.

### A2. Mono item on a stereo track
- A mono file on a 2-channel track is copied to both channels at unity (L = R = source), *before* pan.

### A3. Pan law - default mode "stereo balance / mono pan", sine taper (measured, table)
Mono source (or each channel of a stereo source in balance mode); p = pan (-1 = left). Right side is the mirror image.

| pan | gain L, law 0 dB (default) | gain R, law 0 dB | gain L, law -3 dB | gain R, law -3 dB | law -6 dB L / R |
|---|---|---|---|---|---|
| -1.00 | 1.000000 (+0.00) | 0 (-inf) | 1.000000 (+0.00) | 0 (-inf) | 1.000 / 0.000 |
| -0.75 | 1.188245 (+1.50) | 0.236357 (-12.53) | 0.981380 (-0.16) | 0.195209 (-14.19) | 0.875 / 0.125 |
| -0.50 | 1.230443 (+1.80) | 0.509666 (-5.85) | 0.924758 (-0.68) | 0.383047 (-8.33) | 0.750 / 0.250 |
| -0.25 | 1.159586 (+1.29) | 0.774811 (-2.22) | 0.832410 (-1.59) | 0.556198 (-5.10) | 0.625 / 0.375 |
| -0.10 | 1.073025 (+0.61) | 0.916450 (-0.76) | 0.761301 (-2.37) | 0.650213 (-3.74) | 0.550 / 0.450 |
| 0.00 | 1.000000 (+0.00) | 1.000000 (+0.00) | 0.707946 (-3.00) | 0.707946 (-3.00) | 0.500 / 0.500 |

What the numbers show:
- The pan law value = gain of each side at centre (0 dB -> 1.0, -3 dB -> 0.707946, -6 dB -> 0.5). Hard pan is always 1.0.
- **-6 dB law is exactly linear** ((1-p)/2, (1+p)/2). **-3 dB law is the sine / cosine (constant-power) law**
  within 0.01 dB (the L/R ratio equals cot((p+1)pi/4) exactly).
- **0 dB law (the default)** keeps the sine L/R ratio but scales it up so that centre = 1.0: the near side gets
  **+1.80 dB at 50 % pan** (non-monotonic: 0 dB at centre, +1.8 dB at 50 %, 0 dB at hard). Scale factor
  s(p) = 1 + (c/0.7071 - 1) w(p), w(0) = 1, w(-0.1) = 0.99253, w(-0.25) = 0.95270, w(-0.5) = 0.80109,
  w(-0.75) = 0.51066, w(-1) = 0 - the same w(p) fits the -3 dB law (checked: 0.8003 vs 0.8011 at p = -0.5).
  Closed form not identified; (1-p^2)^0.77 is within 0.0185 of w (not exact). For an exact copy: table + cubic
  interpolation.
- Pan envelope uses the same law; it interpolates linearly in pan value (pan envelope stored with the opposite sign).

### A4. Pan mode "stereo pan" (pan + width; the user's projects use it)
Stereo source, law 0 dB, pan p < 0 (mirror for p > 0), output in terms of the mono gains gL(p), gR(p) of A3:
- out L = gL(p) * (L + |p| R) / (1 + |p|)  -  the right channel is folded into the left in proportion to |p|;
- out R = gR(p) * R.
Measured, e.g. p = -0.5: L<-L 0.820295, L<-R 0.410148, R<-R 0.509666 (formula: 1.230443/1.5 = 0.820295,
x0.5 = 0.410148). p = -1: out L = (L + R)/2, out R = 0. Holds for -3 and -6 dB laws too (-6: L<-L stays 0.5).
- Mono source in stereo-pan mode: identical to A3.
- "Dual pan" mode: the track pan value is not used (separate L / R pan knobs, default hard L / hard R = pass-through).
- **Max Studio:** default pan = mono pan with a selectable law; recommend **-3 dB constant-power as our default**
  (no +1.8 dB bump at half pan); offer 0 / -3 / -4.5 / -6 dB; for stereo tracks offer balance (default) and
  stereo-pan (pan + width) with the fold-in rule above. Width control is a later item (not measured yet).

### A5. Send tap points (signal order)
Source track: fader 0.5, pan -0.5, no FX; three receives:
| send mode | received L | received R | meaning |
|---|---|---|---|
| Post-Fader (Post-Pan) | 0.307611 | 0.127416 | = source output exactly (fader x pan) |
| Pre-Fader (Post-FX) - **default** | 0.500000 | 0.500000 | before fader **and before pan** |
| Pre-Fader (Pre-FX) | 0.500000 | 0.500000 | before FX, fader, pan |
Signal order (confirmed): **item -> [pre-FX tap] -> FX -> [post-FX tap] -> fader -> pan -> [post-fader tap] -> main send / master**.
- **Max Studio:** same three taps; pre-fader taps are pre-pan too; send default = post-fader for effect sends
  (Reaper's default is pre-fader post-FX - to confirm with the user which default we want).

### A6. Latency compensation (PDC)
ReaFir (FFT EQ, reports 4096 samples). Impulse at sample 24000 on track 1 (with ReaFir) and track 2 (dry); bus 3
fed by a post-fader send from track 1, bus 4 from track 2; render master + stems:
**all five files have the impulse at sample 24000** (track stem, its send / bus, master). Full compensation of
tracks, sends and buses, in render. FX chain window shows "CPU % / latency x/y spls".
- **Max Studio:** must match: per-track latency reported, all paths (sends, buses, master) aligned to the sample;
  show per-chain latency in the FX window and per-track PDC in the performance view (A? / B7).

### A7. Volume automation curves (render, DC in)
Envelope 1.0 -> 0.25 over 1 s, per point shape, gain at t = 0, 0.1 ... 1.0:
- linear: 1.0 -> 0.25 **linear in amplitude** (0.925, 0.85, ...).
- square: holds 1.0 until the next point.
- slow start/end: smoothstep 3t^2 - 2t^3 (0.979, 0.922, 0.838, 0.736, 0.625 ...).
- fast start: 1 - (1-t)^3; fast end: t^3; bezier with tension 0 = linear.
- Envelope in "fader scaling" mode: interpolation is linear in **fader position**, not in amplitude or dB.
  From the 1.0 -> 0 (-inf) envelope the fader curve is (u = position, 1 = 0 dB):
  u 0.9 -3.40 dB, 0.8 -7.04, 0.7 -10.98, 0.6 -15.37, 0.5 -20.39, 0.4 -26.39, 0.3 -34.01, 0.2 -44.63, 0.1 -62.73.
  Fit: gain = u^(3.0687 + 0.6391 u), max error 0.10 dB over these points.
- Sample-accurate: in the linear 1.0 -> 0.25 render every sample differs from the last by -7.81e-6
  (= 0.375 / 48000), no flat blocks - the gain ramps per sample, not per buffer.
- **Max Studio:** volume automation stored in dB, drawn and interpolated in our fader taper; per-sample gain ramps;
  point shapes: linear, hold, S-curve (smoothstep), fast start (1-(1-t)^3), fast end (t^3), bezier.

### A8. Rendering to integer, clipping, dither
- +3 dBFS sine rendered to 24-bit PCM: **hard clipped** at +/-1.0 (22 000 samples at full scale), no limiter /
  soft clip; error vs an ideal hard clip < 1 LSB (0.55 LSB rms).
- 16-bit with "Dither master": error 0.60 LSB rms, values within +/-1 LSB of the ideal, mean ~0 - a ~TPDF +/-1 LSB
  dither. **Dither keeps running in digital silence** (tail -96.3 dBFS rms, 25 % of samples non-zero).
  Separate options: dither master, noise-shape master, dither stems, noise-shape stems.
- **Max Studio:** integer export = hard clip + optional TPDF dither (on by default for 16-bit), optional noise
  shaping; warn when the float mix exceeds 0 dBFS before an integer export (Reaper does not warn).

### A9. Loudness meter check (BS.1770)
1 kHz sine, both channels -23 dBFS peak: master peak readouts -23.0 / -23.0, **LUFS-S readout -23.0**
(expected -23.0 LUFS by ITU-R BS.1770: -3.01 dB sine RMS + 3.01 dB for two channels, K-weighting ~0 dB at 1 kHz).
- **Max Studio:** our loudness meter must read -23.0 on the same file (add to tests).

---

## B. Seen on screen (settings and windows; not changed)

### B1. Defaults (Preferences > Project > Track/Send Defaults)
New track 0 dB, main send on, automation Trim/Read, envelopes linear, sends 0 dB pre-fader (post-FX), audio on,
MIDI off; track meter default "multichannel peaks". Volume envelope scaling option: amplitude or fader scaling.

### B2. Engine (Device, Buffering)
48 kHz / 512 requested; media read-ahead 1200 ms; **anticipative FX processing**: playback tracks processed
200 ms ahead on worker threads, the audio callback mixes finished blocks; live-monitored tracks run in real time
(multi-CPU), off for tracks with open MIDI editors and (option) automation write; also used for rendering.
Muted tracks are not processed (CPU 0). Silent tracks: CPU reduced. Tiny fade-out on stop.
- **Max Studio (perf.log work):** render-ahead of non-live tracks into ring buffers by a worker pool is the main
  CPU / dropout lever; mute = no processing; silence detection skips work.

### B3. Mute / solo
Mute fade 5 ms; solo in place by default (soloed track's sends stay audible), alt-click = solo ignoring routing;
solo-dim option (-18 dB); pre-fader sends do not survive mute by default.

### B4. Faders / pan display
Fader range here -88 .. +24 dB (user setting), taper "v3 (scale 2.3)" selectable; pan shown 100%L .. 100%R.

### B5. Track meters (Preferences > Track Meters, Track menu > Meters)
60 Hz update, fall **120 dB/s**, scale -62 .. +6 dB, plug-in GR shown x2, sticky clip, peak readout reset on
play / seek, post-fader (pre-fader option), armed track shows input. Per-track meter types: stereo peaks,
multichannel peaks, stereo RMS, combined RMS, LUFS-M, LUFS-S (readout max or current; first two channels only),
plug-in GR. Master here: L / R peak bars + LUFS bar with LUFS-S readout.
Not measured yet: rise time and real fall rate on screen (needs a timed screen capture; the setting says 120 dB/s).
For comparison (to re-check against the standard text before coding): IEC 60268-10 PPMs fall ~20 dB in 1.5-2.8 s,
i.e. ~7-13 dB/s - a DAW sample-peak meter is not a PPM.
- **Max Studio:** meter type per track (peak / RMS / LUFS-M / LUFS-S), fall rate setting (default 120 dB/s for
  tracks is fast; we may use ~20 dB/s for a calmer master display - user's choice), sticky clip, peak hold reset
  on play.

### B6. Routing
Routing matrix (sources x destinations incl. master/parent and hardware outs; click = send, cell tooltip
"[Channels 1-2] -> 0.00 dB center - post fx"). Send window: dB, pan, mute, phase, mono, tap mode, channel map,
MIDI channel. Mixer strip: inserts list, sends list (destination + mini level), pan + width, input, input FX,
monitor mode, arm, volume / peak readouts, M / S, phase, automation mode.

### B7. FX
FX chain window: list with per-FX enable, embedded or floating UI, Add / Remove, status "CPU % / latency spls".
Browser: filter, tree by format (VST/VST3/AU/CLAP/JS ...), FX chains, user folders, **Container** (nested chain).
Every plug-in gets the same header: presets, parameter menu (show in track controls, envelope, **parameter
modulation / MIDI link**, learn, alias), **pin connector** (track channels -> plug-in inputs / outputs matrix,
multi-mono), generic UI, **per-plug-in wet/dry knob**, bypass.
Performance Meter: CPU cur/avg/range graph, RT CPU, disk read/write, RAM, and a per-track table (FX CPU, #FX,
**PDC**, media CPU).
- **Max Studio:** add to every plug-in window header: wet/dry, bypass, preset, pin / channel map, parameter
  menu (automate, modulate, learn). Performance window with the same per-track columns.

### B8. Automation behaviour (Preferences > Automation)
Touch return 100 ms, write at the heard position (latency-compensated), latch reset on loop, envelope smoothing
of abrupt steps 4 ms (project setting).

### B9. Recording / rendering options seen
Record: peaks drawn while recording, new file every 1024 MB, driver latency + manual offsets (ms + samples),
pre-roll recorded. Render sources: master mix, selected tracks (stems), master + stems, via master, regions
matrix, items, razor areas; formats WAV 8/16/24/32-bit PCM, 32/64-bit float, ADPCM ...; tail length; offline
full speed.

---

## A10. Folders = buses (render)
Folder parent fader 0.5, child 1 DC centre, child 2 DC hard left, one track outside the folder (fader 0.25):
child stems 0.5/0.5 and 0.5/0 (their own output), parent stem **0.500000 / 0.250000** = (sum of children) x 0.5,
master **0.625000 / 0.375000** = parent + outside track. Children's main send goes to the parent, not the master;
the parent is a full track (fader, pan, FX) acting as a bus. -> Max Studio: folder track = bus, same rule.

## A11. UI fader scale (screen, user taper "v3 scale 2.3", fader travel ~315 px in the mixer)
Fader cap centre measured on screen for set volumes (two runs, +/-2 px), offset from the 0 dB position
(+ = up): +24 dB +67, +18 +54, +15 +51, +12 +46, +9 +40, +6 +37, +3 +30, +2 +24, **0 dB 0**, -3 -50, -6 -72,
-10 -90, -12 -97, -18 -116, -24 -130, -30 -143, -40 -162, -48 -176, -60 -194 px.
The taper is steepest around 0 dB (about 12 px/dB just above and 17 px/dB just below unity, ~2 px/dB at -40 dB,
~1.7 px/dB above +12) - fine control near unity; the 0 dB position has a tick mark.
-> Max Studio: our fader taper gives the most travel per dB around 0 dB as well; tick at unity.

## A12. Meter ballistics (screen, timed with the clock window in the same captures)
1 kHz -6 dBFS step: the track meter shows the full level in the first capture 15 ms after play starts (instant
attack, display at 60 Hz). After the tone stops the bar falls ~9 dB per capture, captures ~85 ms apart
(clock steps of 0.17 beat at 120 BPM) -> **~100 dB/s, +/-20 %** (capture timing), consistent with the 120 dB/s
setting; the peak-hold line stays at -6 (sticky) after the bar falls.

## A13. CPU (Performance Meter, Mac mini, REAPER 64-bit)
64 tracks, each a looped mono noise item + 4 text plug-ins (3-band EQ, compressor, delay, limiter; 256 FX):
stopped: CPU 2.5 %, RT CPU 1.1 %; playing: **CPU 9.6 %, RT (audio thread) CPU 2.4 %**, FX 6.4 %, media 2.8 %,
~0.10 % FX CPU per track, disk read 11.7 MB/s (= 64 x 48 kHz x 4 bytes, files streamed, not kept in RAM),
RAM 718 MB. The audio thread stays low because playback tracks are processed ahead on worker threads
(anticipative FX). -> Max Studio: run the same 64-track test project in our perf.log mode and compare
(target: audio-thread load of the same order).


### A13b. The same test in Max Studio (hook audioperf, 2026-11-11 20:58, same Mac mini M4 10 cores, 48 kHz / 512)
64 tracks x (mono noise clip -20 dBFS) x 4 plug-ins (our EQ + compressor, built-in delay + compressor), master -60 dB:
| | Reaper | Max Studio |
|---|---|---|
| stopped, process CPU (% of all cores) | 2.5 % | **9.2 %** |
| stopped, audio thread | RT 1.1 %, FX 0 % | callback load **12.7 %** |
| playing, process CPU | 9.6 % | **14.9 %** |
| playing, audio thread | RT 2.4 % | callback load **10.2 %** (max 14.2 %) |
| plug-ins running | 256 | 425 (256 + ~2.6 helpers per track) |
| xruns | - | 0 |
After 302 stage 1 (2026-11-11 22:04, same test, build ee07919): stopped callback load **1.3 %** (max 1.6 %), process
CPU **2.7 %** of all cores, resting tracks 64; playing callback 9.2 % (max 12.5 %), process 12.9 %, **xruns 2** - both
in the first second after Play (perf.log 22:04:08.8 "2 buffers DROPPED"): the graph rebuilt by the wake (238 ms
between the end of the stopped measurement and PLAY start) and the 64 files read from cold. To fix next.
Silence gate instead (build cae35b2, 22:15): stopped callback **4.6 %** (max 5.9 %), process **4.5 %**, 257.9 plug-in
calls skipped per block (all 256 effects + 4OSC's chain); playing callback 9.3 % (max 13.4 %), process 13.2 %,
**xruns 0**. What still runs when stopped: the ~169 helper plug-ins (volume / pan, meters) and the graph itself.
Volume / pan and meters resting too (build 3355d14 + 3622629, 22:40): stopped callback **4.7 %** (max 6.0 %), process
4.7 %, 330.5 plug-in calls skipped per block - no gain: what is left when stopped is the graph itself (node scheduling
over 10 audio threads), not the plug-ins. Playing 9.4 % / process 13.3 %, xruns 3 (previous run 0: one run each,
not enough to tell a cause; to repeat).
2 audio threads while stopped (build a527233, 23:06 and 23:07, two runs): stopped process CPU **2.4 % / 2.9 %** of
all cores (Reaper 2.5 %), callback load 5.7 % / 7.4 % (higher than with 10 threads: the audio thread now does the
blocks itself, so its share of each block grows while the total CPU falls - compare process CPU, not callback load,
across thread counts); playing callback 10.9 % / 9.4 %, process 14.0 % / 12.9 %, xruns 3 / 0. The 3 were 9 s into
playback (perf.log 23:06:27.8 "load 11 %, 3 buffers DROPPED"), not at Play. Since the silence gate: xruns 0, 3, 3, 0
over four playing runs, never at the start - cause not found yet.
0.1.3 (23:39-23:41), four runs, two with the view following the playhead and two without: xruns 0 in all four
(playing process 15.6 / 12.9 % follow on, 15.9 / 13.0 % follow off; stopped 2.3-3.8 %). With drops in 3 of the 8
runs before (each 8-9 s into playback), four clean runs do not tell whether the scrolling is the cause; the drop
log (time into playback, longest callback gap, main-thread work) stays on to catch the next one.
Not the same plug-ins (ours are modelled, Reaper's were small text effects), so "playing" is not a clean comparison;
"stopped" is: Reaper runs no FX when stopped, Max Studio keeps the whole graph running (12.7 % load with nothing
playing). Also seen in perf.log at start: a 353 ms screen stop in MainComponent::legacyMenu -> TrackHelpers::defaultEq
-> PluginChoice::all -> categoryFor (menu rebuild tokenising the plug-in list).
Levers, biggest first: (1) stop processing tracks without live input / monitoring when the transport is stopped
(Reaper default; option "run FX when stopped" with a tail time); (2) render-ahead of non-live tracks on worker threads
(Reaper's anticipative FX: audio thread 2.4 % vs our 10.2 %); (3) fewer helper plug-ins per track (volume / pan / meter
in one node); (4) cache the plug-in category list used by the menu.

## A14. Dual pan, per-track pan law, groups / VCA (render + project file)
- Track line `VOLPAN vol pan law panL panR`: field 3 = **per-track pan law** (-1 = project default; 0.5 -> centre
  0.5 and the linear -6 dB curve: mono at pan -0.5 gives 0.375 / 0.125 for DC 0.5); fields 4 / 5 = the **left /
  right channel pans in dual-pan mode** (default -1 / +1). Measured in dual-pan mode: right channel at +0.5 ->
  R<-R 1.230443, L<-R 0.509666 (the same mono pan curve as A3); right channel at 0 -> 1.0 / 1.0; pan law does not
  change hard-panned channels. In stereo-pan mode fields 4 / 5 are not used (the width value is stored elsewhere;
  not found yet).
- Groups: Track Grouping Matrix (View) - per group and per track: media / razor edits, volume, **VCA**, pan, width,
  mute, solo, record arm, polarity, automation mode, plus flags volume reverse, VCA follow pre-FX, pan reverse,
  width reverse, "do not lead when following"; each cell = lead and / or follow. Stored per track as
  `GROUP_FLAGS` (pairs of lead / follow group bit masks; VCA lead / follow are fields 21 / 22).
- **VCA measured:** VCA lead fader 0.5 (a track with no audio) -> follower (DC 0.5, fader 1.0) outputs 0.250000;
  follower with its own fader 0.5 -> 0.125000. VCA gain multiplies the follower's own fader; the follower's fader
  does not move.
- -> Max Studio: groups with per-parameter lead / follow; VCA = gain multiplier (follower fader stays), optional
  "VCA follow pre-FX"; dual-pan mode and per-track pan law as options.

## B10. Internal structure, ini files, windows, waveforms
See `docs/daw_study/reaper_structure.md` (resource folder, action registry, .rpp format, plug-in caches,
screensets, extension state, render presets, waveform / peak caches and display modes).

## C. Not done yet (next steps)
1. Width control value storage (stereo-pan mode) - not found yet.
2. Same 64-track test in Max Studio (perf.log) for a direct comparison.
3. Then the same study for Logic.

0.1.30 (2026-11-13 23:51, one run, automatic audio threads = 4 + audio workgroup since 0.1.24): stopped process CPU
**1.9 %** of all cores (Reaper 2.5 %), callback 3.4 % (max 3.5 %), 476 plug-in calls rested per block. The "playing" line
of that run is NOT valid: the transport had not started (audio threads 2, 275 calls rested, no PLAY start in perf.log) -
the hook now waits for real playback and logs "AUDIOPERF transport playing" (0.1.31); the playing run is to repeat.
0.1.31 (2026-11-14 00:11, two valid runs; device Mac mini Speakers out + BlackHole 2ch in = two devices joined):
stopped process **3.0 / 3.2 %**, callback 7.0 / 7.3 %; playing (4 audio threads) process **19.5 / 19.6 %**, callback
**34.4 / 34.5 %** (max 38.1), xruns 2 / 0. Playing is HEAVIER than 2026-11-11 (13 %, callback 9-11 %, 10 threads) and
Reaper (9.6 %). Changed since then: 4 automatic audio threads instead of 10, the audio workgroup (0.1.24), and the
device (input on another device). Next: one run with Audio threads = All, one with the input device = the output
device, to tell which.
