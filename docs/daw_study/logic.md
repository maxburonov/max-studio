# 300 - Logic Pro study (reference DAW #2)

Method: Logic Pro 12.0 (the user's install, Mac mini M4), computer use. Settings pages read (Cancel / Escape,
nothing of the user's changed); measured by our own test signals (docs/daw_study/reaper_tools/gen_tests.py) in our
own project `~/Music/Max Studio Test/DAW Study Reaper/logic_probe.logicx`, exported with File > Export > All Tracks
as Audio Files (WAVE 16-bit - the bit depth list would not open from computer use; DC 0.5 averaged over 0.5 s, so the
gain error from 16-bit is ~0.0005 dB), "Include Volume/Pan Automation" on, normalize "Overload Protection Only"
(no level over 0 dBFS, so not active). Each item: **what it does / how measured / what Max Studio does**.
2026-11-11 21:04-.

## A. Measured

### A1. Pan laws (mono DC 0.5 on a stereo output; gain = out / 0.5)
Logic pan values -64 ... +63. Laws offered (Project Settings > Audio > Pan Law): 0 dB, -3 dB, **-3 dB Compensated
(default)**, -4.5 dB, -4.5 dB Compensated, -6 dB, -6 dB Compensated.

| pan | 0 dB L / R | -3 dB L / R | **-3 dB Compensated** L / R | -6 dB L / R |
|---|---|---|---|---|
| -64 | 1.00000 / 0 | 1.00000 / 0 | **1.41254 (+3.00) / 0** | 1.00000 / 0 |
| -48 | 1.00000 / 0.06250 | 0.96558 / 0.21753 | 1.36395 (+2.70) / 0.30731 (-10.25) | 0.87451 / 0.12646 |
| -32 | 1.00000 / 0.25000 | 0.90479 / 0.40869 | 1.27802 (+2.13) / 0.57733 (-4.77) | 0.74890 / 0.25281 |
| -16 | 1.00000 / 0.56250 | 0.81757 / 0.57349 | 1.15485 (+1.25) / 0.81006 (-1.83) | 0.62311 / 0.37903 |
| -8 | 1.00000 / 0.76562 | 0.76410 / 0.64594 | 1.07928 (+0.66) / 0.91248 (-0.80) | 0.56018 / 0.44208 |
| 0 | (1.0 / 1.0) | (0.708 / 0.708) | **1.00000 / 1.00000** | (0.5 / 0.5) |
| +32 | 0.23462 / 1.00000 | 0.39752 / 0.90936 | 0.56152 / 1.28448 | 0.24493 / 0.75677 |
(centre values for 0 / -3 / -6 from the law's definition, not measured in this run; -3 dB Compensated centre measured.)

What the numbers show:
- **"Compensated" = the same curve raised so the centre is 0 dB**: -3 dB Compensated = -3 dB law x 1.41254 (+3.00 dB)
  (e.g. 0.90479 x 1.41254 = 1.27806). So with the default, a hard-panned mono signal is **+3 dB louder** than centred.
- **0 dB law = balance-like**: the near side stays 1.0; the far side = (1 - |p|)^2 with p = pan / 64
  (-32 -> 0.25, -16 -> 0.5625, -8 -> 0.7656, -48 -> 0.0625 exactly).
- **-3 dB law**: close to constant power (L^2 + R^2 = 0.98 ... 1.00) but not the pure sine law (at -32 sine would be
  0.9239 / 0.3827; Logic 0.9048 / 0.4087).
- **-6 dB law**: close to linear (L + R = 1.001 ... 1.002), not exactly (at -32 linear 0.75 / 0.25; Logic 0.7489 / 0.2528).
- **Asymmetric pan scale**: -64 ... -1 and +1 ... +63: the right side reaches full at +63, and +32 behaves like
  position 33/64 (0 dB law: (1 - 33/64)^2 = 0.23462 measured exactly).
- -> Max Studio: our default stays -3 dB constant power with centre at -3 dB (no +3 dB jump when panning hard);
  offer a "compensated" variant (centre 0 dB) for users coming from Logic; a symmetric pan scale.

### A2. Fader
Fader typed to "-6,0" dB -> gain **0.50220 = -5.98 dB** (exact -6.00 dB would be 0.50119): the fader value is
quantised to Logic's own fader steps, so a shown "-6.0" is 0.02 dB off. -> Max Studio: the shown dB value and the
applied gain must agree to < 0.005 dB (we store dB as a float).


### A3. Sends and signal order (render)
Three sources, each mono DC 0.5, pan -64 (hard left), fader "-6,0" (track output L 0.70935 = 0.50220 x 1.41254,
R 0), each with one send at "0,0" to its own bus / aux; aux tracks made with Mixer > Options > Create Tracks for
Selected Channel Strips (Ctrl-T) and exported with the tracks:
| send mode | aux L | aux R | meaning |
|---|---|---|---|
| Post Pan (default) | 0.69214 | 0 | after fader and pan |
| Post Fader | 0.48999 | 0.48999 | after fader, **before pan** (mono stays mono, centred on the stereo aux, no pan-law gain) |
| Pre Fader | 1.00000 | 1.00000 | before fader and pan |
- New sends start at **-inf** (silent) and in **Post Pan** mode. Send menu: Independent Pan, Post Pan, Post Fader,
  Pre Fader, No Send, Bus (256 buses, with search), Copy Fader to Send, Copy Pan to Send, Sends on Faders.
  Choosing a bus creates the aux channel strip automatically (Aux 1, 2, 3 ...).
- Not explained yet: the Post Pan and Post Fader sends typed to "0,0" gave -0.21 dB (0.9757) while the Pre Fader send
  gave exactly 1.0.
- Signal order: region -> (pre-fader tap) -> fader -> (post-fader tap) -> pan -> (post-pan tap) -> output.
  Compared with Reaper: Reaper's pre-fader taps are also before pan, Reaper has no "post fader, pre pan" tap;
  Logic's default tap is post pan (Reaper: pre-fader post-FX).
- -> Max Studio: send taps pre-FX / post-FX pre-fader / post-fader pre-pan / post-pan; new sends at 0 dB (not -inf)
  in post-pan mode; creating a send to a new bus creates the bus track.


### A4. CPU - the same 64-track test (2026-11-11 21:30-21:45)
New project: 64 audio tracks, each the 120 s mono noise file (-20 dBFS rms) + 4 Logic plug-ins (Channel EQ, Compressor,
Tape Delay, Limiter; 256 plug-ins), Stereo Out at -60 dB, Mac mini M4, buffer 256. Built with Mix > Search and Add
Plug-in (inserts into the selected track's next slot) and Track > Other > New Track With Duplicate Settings and Content
(Option-Shift-Cmd-D) x 63. Read from Logic's Performance Meter (double-click the CPU / HD meter in the display): one
bar per processing thread.
- stopped: one thread ~5 %, the others ~0 % (nothing processed while stopped);
- playing: 9 threads at ~5 % each, one ~0 % (bar heights read on screen, +/- 2 %).
Logic's meter is the load of its processing threads (not process CPU), closest to Reaper's "RT CPU" and our
"audio callback load". Side by side (same test, same Mac): Reaper audio thread 2.4 % playing / 1.1 % stopped;
Logic ~5 % per thread playing / ~0 % stopped; **Max Studio callback 10.2 % playing / 12.7 % stopped**.
Both reference DAWs stop processing when stopped; Logic spreads the 64 tracks evenly over its threads.

## B. Seen (settings, windows)
- Start: Audio Units are scanned at every launch with progress (1476 here); a missing audio interface falls back to
  the built-in output "for this session" with a dialog.
- New project: Empty Project / Live Loops; details: musical grid, Flex Time, tempo, key, time signature,
  input / output, 48 kHz, frame rate, Spatial Audio, surround format. New track dialog: MIDI, Pattern, Session Player
  (Drummer / Bass / Keyboard), Audio (Mic or Line / Guitar or Bass), number of tracks.
- Menus: Logic Pro, File, Edit, Track, Navigate, Record, Mix, View, Window, Help (Max Studio's menu bar already
  follows this order). Track > Other: new track with duplicate settings (and content: Option-Shift-Cmd-D), with next
  channel, with same channel, for overlapped / selected regions.
- Export: regions, audio files as, selection, tracks / all tracks as audio files (range "Trim Silence at File End",
  AIFF / WAVE / CAF, bit depth, bypass effect plug-ins, include audio tail, include volume / pan automation, include
  tempo, normalize "Overload Protection Only" by default, filename pattern built from tokens: track name / number,
  project, group, bar / time range, date ...). Bounce: regions in place, tracks in place, replace all tracks,
  project or section.
- **Audio settings**: buffer 256 -> "12.9 ms roundtrip (7.6 ms output)" shown; recording delay in samples;
  processing threads 10 (shows "4 high-performance cores"); process buffer range; multithreading "Playback & Live
  Tracks"; summing High Precision 64-bit; **sample-accurate automation for volume, pan, sends, plug-in parameters**;
  software monitoring; dim -20 dB; **plug-in latency compensation "All"**; playback pre-roll; low-latency monitoring
  mode (limit 5 ms); comping crossfade 20 ms.
- **Automation settings**: ramp time 200 ms; write mode changes to Touch; write for volume / send / pan / plug-in /
  mute; pencil with Option = stepped; snap offset -5 ticks; move automation with regions: Ask.
- **Meters (View > Mixer)**: peak hold 800 ms; **return time list: Very Slow 4, EBU Slow 6.3, IEC Type II / EBU
  Normal 8.6, IEC Type I 11.8 (recommended, default), Fast 20, Faster 30, Very Fast 50 dB/s**; channel order for
  surround. (Reaper: 120 dB/s.) -> Max Studio: meter fall as a choice with these standard values, default IEC
  Type I 11.8 dB/s for the master, a faster one for track meters.
- Mixer strip top-down: Setting, Gain Reduction, EQ thumbnail, Input, Audio FX, Sends, Output, Group, Automation mode,
  icon, Pan knob (double-click = type a value), dB readout (double-click = type) + peak readout, fader + meter,
  R / I, M / S, name; Stereo Out with Mastering slot and Bnc; Master (VCA-like) with M / D (dim).
- Number format follows the system locale ("0,0").

## C. Next
PDC, stereo balancer law, automation curve shapes, meter on screen, windows (Smart Controls, Library, Browser, Editors), project package structure (as seen in
Finder), key commands.
