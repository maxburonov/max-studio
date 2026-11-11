# Reaper v7.48 observations (Mac mini, 2026-11-11) - read from Preferences, not changed
- Main menu bar hidden by the user (only Apple/REAPER/Edit); huge custom toolbar (2 rows) with user actions (mix-chain presets, render, markers, routing copy/paste).
## Track/Send defaults
- new track: fader +0.0 dB; main (parent) send on; visible envelopes none (Volume, Pan, Volume pre-FX, Pan pre-FX, Mute selectable); envelope point shape Linear; automation mode Trim/Read; arm new envelopes on; show in mixer on; record config Input 12.
- volume envelope scaling: options "Amplitude scaling" or "Volume fader scaling" (selected: fader scaling); warn when changing.
- track meter display: Multichannel peaks.
- sends: send gain 0 dB; HW output gain 0 dB; send/hw output mode default "Pre-Fader (Post-FX)"; send MIDI off, audio on.
## Device
- default system devices, request 48000 Hz, block 512; projects may override device rate.
## Buffering
- auto thread count; thread priority Above Normal; behavior Automatic; media buffer 1200 ms, prebuffer 100%; media buffer w/ per-take FX UI open 200 ms.
- anticipative FX processing ON, render-ahead 200 ms; not on tracks without FX; not on tracks with open MIDI editors; allowed on tracks in touch/latch/write; live FX multiprocessing on 2 CPUs.
## Mute/Solo
- no automatic muting (option: when volume exceeds +24 dB); track mute fade 5 ms (100 ms max); muted tracks not processed (unless FX UI open option).
- pre-fader sends survive mute: off; pre-fader HW outs survive mute/unsolo: off.
- solo-in-front dimming -18 dB; solo default in-place (alt+click ignore routing); dedicated solo bus option (off).
## Playback
- tiny fade out on stop ON, tiny fade in on start off; reduce CPU of silent tracks ON; run FX when stopped option (4000 ms) off; scroll view to edit cursor on stop.
## Recording
- peaks built on the fly; new file every 1024 MB; prevent record if no armed tracks; record during pre-roll; use driver reported latency + manual offsets (ms + samples) in/out; filename pattern $track.
## Rendering
- render block size blank = device buffer; anticipative FX when rendering ON; default tail 0 ms; freeze renders whole track length if FX tails.
## Track control panels / faders
- fader range -88 .. +24 dB(?? read "-88"), shape "REAPER v3 (scale=2.3)"; pan display 100%L .. 100%R.
## Track meters
- update 60 Hz; decay 120 dB/s; min -62 dB, max +6 dB; GR from plug-ins shown scaled x2; sticky clip indicators ON; reset peak indicators on play/seek ON; meters post-fader by default (option pre-fader); show input when rec-armed.
## Automation
- recording return speed 100 ms; action transition time 100 ms; auto-add envelopes when tweaking in write modes; record at processing position (what you hear); latch reset when looping; after write: remain in write mode.
## Project settings > Advanced (seen with full control, Cancel)
- item mix behavior: items always mix; track mixing bit depth 64-bit float (default); feedback in routing off; auto-bypass FX with tails threshold -100 dB (off); preserve pitch on rate change; envelope smoothing of abrupt volume/pan/width changes 4.0 ms (max 100); default track channels 2; parent send channels All.
- pan mode list: "Stereo balance / mono pan (default)", "Stereo pan" (selected here; pan + width knobs), "Dual pan". Pan law field "+0.0 (default)" dB with "Gain compensation (boost pans)" option and taper "Sine taper".
- project: 48 kHz, 128 BPM, timebase Time; playback resample Sinc 64pt, render resample r8brain free; pitch shift elastique Pro.
## Track menu > Meters (per track): Stereo peaks, Multichannel peaks, Stereo RMS, Combined RMS, LUFS-M, LUFS-S (readout=max), LUFS-S (readout=current); LUFS uses first two channels only; "display gain reduction for plug-ins that support it".
## Routing
- Routing matrix (View): rows = source tracks, columns = master/parent + tracks (+ HW outs); click cell = create send; tooltip "[Channels 1-2] -> (0.00dB center - post fx)"; cell shows a mini level.
- Send controls window: volume (dB box), pan box, mute, phase, mono buttons, tap mode, vol / pan sliders, envelope button, audio channels src 1/2 -> dst 1/2, MIDI channel; Delete.
- Send tap modes: Post-Fader (Post-Pan), Pre-Fader (Post-FX), Pre-Fader (Pre-FX).
## Mixer strip (this theme), top-down: FX/insert list area; sends list (dest number + mini send knob); FX button; pan + width knobs (stereo pan mode); input selector; input FX; monitor mode; rec arm; vol readout; peak readout (-inf); M, S; folder/routing indicators; fader + meter (scale 0..-60); phase; automation mode; track number. Docked mixer, user had it narrowed to one strip (= "selected-track strip" use).
## FX chain window: list of FX with enable checkbox; plug-in UI embedded or floating; bottom: Add / Remove, status "CPU% chain / CPU% total, latency x/y spls".
- Add FX browser: filter box; tree All Plugins > VST/VSTi/VST3/VST3i/AU/AUi/CLAP/CLAPi/JS/Instruments/Cockos; FX Chains; user Folders; "Container" (nested chain) as an FX.
- Plug-in wrapper header (every plug-in): preset list, "+" menu, Param menu (last touched, show in track controls, show envelope, parameter modulation / MIDI link, learn, alias, default controller mappings), pin connector ("2 in+out": track ch -> plug-in in matrix, plug-in out -> track ch matrix, track channels, plug-in channels, multi-mono), UI (generic) toggle, wet/dry knob, bypass checkbox.
