# 300 - Reaper study (reference DAW #1)

Method: computer use on the Mac mini (REAPER v7.48, the user's own install), background mode. Only what the app
shows on screen (windows, settings pages, meters) and, later, renders of our own test signals measured here.
No code, no internal files read. Each item: **what it does / how it was seen or measured / what Max Studio should do**.
Status 2026-11-11 19:55: part 1 (settings pages, read only, nothing changed) done; parts needing keys, menus and
renders wait for full-screen control and a shared folder.

## 1. Defaults for new tracks and sends (Preferences > Project > Track/Send Defaults)
- New track: fader 0.0 dB; main (parent) send on; no envelopes shown; envelope points linear; automation mode
  Trim/Read; new envelopes armed; track shown in mixer. Seen: settings page.
- Volume envelope scaling is a choice: "amplitude" or "fader scaling" (the envelope moves like the fader taper);
  a warning when changing it, because the sound changes. -> Max Studio: volume automation drawn in the fader's
  taper (so half way up the lane = half way up the fader), stored as dB; no second mode needed at first.
- Track meter default: multichannel peaks.
- Sends and hardware outputs: 0 dB, default tap point **pre-fader (post-FX)**; audio on, MIDI off.
  -> Max Studio: new sends default post-FX pre-fader (the usual cue / reverb-send choice is post-fader; we offer
  both, our default stays post-fader for effect sends, pre-fader for cue mixes - to be decided with the user).

## 2. Audio engine / buffering (Preferences > Audio > Device, Buffering)
- Device rate requested 48 kHz, block 512; a project may override the device rate.
- Media read-ahead buffer 1200 ms (prebuffer 100%); 200 ms when a per-take FX window is open.
- **Anticipative FX processing**: tracks are processed ahead of the play position (render-ahead 200 ms) on worker
  threads, so the audio callback only mixes finished blocks; not used on tracks without FX, on tracks with an open
  MIDI editor, or (optionally) on tracks being written by automation; live (armed / monitored) inputs run in the
  callback, multiprocessed over 2 CPUs. Rendering uses the same scheme.
  -> Max Studio (perf.log work): playback-only tracks (no live input, no record-armed monitoring) can be rendered
  ahead into a ring buffer by a worker pool; the callback mixes; live-monitored tracks stay real time. This is the
  biggest single CPU / dropout lever seen so far.
- Muted tracks are not processed at all (CPU 0), unless the FX window is open.
- Silent tracks during playback: processing reduced. Tiny fade on stop (no click); no fade on start (default).

## 3. Mute / solo
- Track mute fade 5 ms (max 100 ms). Solo is "in place" by default (sends from a soloed track still reach their
  reverb bus); alt-click = solo ignoring routing. Solo-in-front option: others dimmed by -18 dB instead of muted.
- Pre-fader sends do NOT survive their track's mute by default (option).
  -> Max Studio: mute = 5 ms gain ramp; solo in place by default (soloed track's send targets stay audible);
  alt-click solo-exclusive-of-routing; "solo dim" option (-18 dB default).

## 4. Faders and pan (Preferences > Appearance > Track Control Panels)
- Volume fader range -88 .. +24 dB (as set on this install), shape "v3 (scale 2.3)" - a selectable taper.
- Pan shown as 100%L .. 100%R. (Pan law: project setting, not yet seen - needs project settings window.)
  -> Max Studio: fader +12 dB top is our choice already; taper to be measured from their fader by pixel position
  vs dB read-out (part 2).

## 5. Track meters (Preferences > Appearance > Track Meters)
- Update 60 Hz; decay (fall) **120 dB/s**; scale -62 .. +6 dB; plug-in gain reduction drawn x2 (1 dB GR = 2 dB on
  the meter); clip indicators sticky; peak indicators reset on play / seek; meters post-fader (pre-fader option);
  armed track shows its input.
  Compare: IEC 60268-10 type I PPM return is 20 dB in 1.7 s (~11.8 dB/s), type II 24 dB in 2.8 s (~8.6 dB/s); a DAW
  sample-peak meter is not a PPM - 120 dB/s is a fast "digital" fall. (Standards values from the standards'
  published summaries, to be re-checked before coding.)
  -> Max Studio: peak meter fall selectable (fast ~120 dB/s default for tracks, slower for master), peak-hold
  number reset on play / seek, sticky clip until clicked, GR meters with a x2 scale option.

## 6. Automation (Preferences > Editing Behavior > Automation)
- Write-mode return speed 100 ms (after letting go, the value glides back to the envelope over 100 ms).
- Automation recorded "at the processing position (what you hear)" - i.e. compensated for buffer / anticipative
  latency. Latch resets when looping; after writing the track stays in write mode.
- Plug-ins: interpolation between envelope points once per buffer block by default ("0 ms"), sample-accurate for
  plug-ins that support it; output buffers pre-zeroed; denormal reduction option.
  -> Max Studio: 100 ms touch return; automation written at the heard position; volume / pan automation
  interpolated per sample in our own mixer (not per block).

## 7. Recording, rendering (settings seen)
- Record: peaks drawn while recording; files split every 1024 MB; driver-reported latency used plus manual
  in / out offsets (ms + samples); pre-roll recorded.
- Render: block size = device buffer unless set; anticipative FX on; tail 0 ms default; freeze renders full length
  if FX have tails.

## Still to do (needs full-screen control + a shared folder for WAVs)
- Windows and workflow: mixer, routing matrix, FX chain, sends, folders / buses, templates, shortcuts.
- Signal order and latency compensation, measured with test signals and renders.
- Pan law (project setting) and fader taper, measured to the sample.
- Meter rise / fall / hold measured with sine, impulse and bursts.
- Speed: CPU and redraw on a heavy project.
