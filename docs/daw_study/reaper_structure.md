# 300 - Reaper: how it is built inside (from settings files and windows, no code)

Method: the user's REAPER v7.48 resource folder (`~/Library/Application Support/REAPER`) - the 42 plain-text
`.ini` files were copied by Finder into `~/Music/Max Studio Test/DAW Study Reaper/ini` (license file left out,
originals untouched) and read as text; folder names seen in Finder; project format seen in a project saved by
REAPER (`probe.rpp`). Binary caches (peak files, plug-in states) were not opened. The `Effects` folder holds JSFX plug-ins as source
code - not read (brief: no code of theirs); the user said "ochiq fayllarini o'qib chiqaver" (20:24) - plain
settings / data files read, code left out. 2026-11-11 20:15-20:35.

## 1. Resource folder = the whole user state, as folders of plain files
Folders: AutomationItems, ColorThemes, Configurations, CSI (control surfaces), Cursors, Data, Effects (text
plug-ins), FXChains, KeyMaps, LangPack, MetadataCaches, MIDINoteNames, MouseMaps, OSC, presets,
PreviousConfigFiles, ProjectTemplates, QueuedRenders, ReaImGui, ReaPack (script package manager), reaper_www_root
(web remote), Scripts, TrackTemplates, UserPlugins (extensions) + ~45 ini files at the top.
-> **Max Studio:** one "Max Studio Support" folder with the same split: Templates/{Project,Track}, FXChains,
Presets, KeyMaps, Themes, Scripts, Peaks, and settings as readable text (JSON) files - easy to back up / move
to another Mac (the user works on several Macs).

## 2. Everything is an action (the core idea)
- Every command has a number (e.g. 40290) or a named id (extensions `_FNG_...`, scripts `_RS<hash>`).
- **reaper-kb.ini** (1.8 MB here): 396 `KEY` lines (context, key code, action), 325 `ACT` lines = user macros
  (a name + a list of action ids run in order), 8313 `SCR` lines = registered scripts.
- **reaper-menu.ini**: 22 menus / toolbars, each a list `item_N=<action id> <label>` - context menus (track
  panel, item, envelope, ruler, MIDI ...) and floating toolbars are all user-editable lists of actions.
- **reaper-mouse.ini**: mouse modifiers per context (~45 contexts: item, item edge, fade, crossfade, envelope
  point / segment, ruler, track, MIDI note ...), each with click / drag / double-click variants -> an action.
- Result: keys, menus, toolbars, mouse behaviour and macros are all data over one action registry.
-> **Max Studio:** build a single `ActionRegistry` (stable string ids, e.g. `track.insert`, `view.mixer`) that
menus, shortcuts, toolbars, mouse-modifier tables and macros all reference; store keymaps and toolbars as text.
This is the main structural lesson of the study.

## 3. Project file (.rpp): nested text chunks
`<REAPER_PROJECT ...` with key lines (SAMPLERATE, PANLAW, PANMODE, TEMPO, RENDER_*), then `<TRACK` chunks
(NAME, VOLPAN vol pan ..., MUTESOLO, AUXRECV src mode vol pan ..., MAINSEND, `<FXCHAIN` with per-plug-in
`<VST`/`<JS` chunks), and `<ITEM` chunks (POSITION, LENGTH, FADEIN/OUT, `<SOURCE WAVE FILE "...">`).
Envelopes are `<VOLENV2` / `<PANENV2` chunks with `PT time value shape` lines. Plug-in state and render format
are base64 blobs inside the text. Missing keys take defaults (our hand-written test projects with only a few
keys loaded fine). Values are plain numbers (volume linear 1.0 = 0 dB, pan -1..1).
-> **Max Studio:** keep our project format human-readable (JSON / XML), defaults for missing keys, plug-in
state as base64, a format version field, and tolerant loading (unknown keys kept and written back).

## 4. Plug-in management
- Scan caches per format and CPU architecture (vstplugins_arm64 / 64, auplugins_arm64, clap-macos-aarch64 /
  x86_64): file name -> date stamp, unique id, display name "Name (Maker)".
- **reaper-fxtags.ini**: category (Dynamics, EQ, Room ...) and developer for each plug-in -> the browser tree.
- **reaper-fxfolders.ini**: the user's own folders of plug-ins.
- **reaper-fxoptions.ini** (1296 lines): per-plug-in compatibility flags (bridging, safe mode ...).
- reaper-pinstates.ini (channel-pin memory), reaper-defpresets.ini (default preset per plug-in),
  reaper-recentfx.ini, reaper-jsfx.ini (text plug-in index).
-> **Max Studio:** plug-in scan cache keyed by file + mod date (rescan only changed), category / maker tags,
user folders, per-plug-in options (default preset, compatibility), recent list.

## 5. Windows, docking, layouts
- **reaper-screensets.ini**: 10 saved window layouts (which windows, where, which docker tab).
- REAPER-wndpos.ini: last position of every dialog; REAPER.ini keeps each window's rect / visible / docked
  (e.g. `[mastermixer] dock=1 wnd_width=545`).
- Windows seen: arrange + track panel, mixer (dockable, can be one strip wide), master strip (floating or in
  mixer), routing matrix, FX chain / FX browser, send window, Media Explorer (file browser with metadata columns:
  BPM, key, tags, peak dB, loudness, preview transport), Track Manager (table of all tracks: visible in TCP / MCP,
  FX, input FX, PDC, offset, channels, R / M / S, lock, freeze), Performance Meter, Peaks Display Settings,
  Preferences, Project Settings, Render.
-> **Max Studio:** dockable panels + saved layouts (at least 5 slots), Track Manager-style table and a file
browser with loudness / key / BPM columns are worth copying as ideas (our own look).

- Screensets: each slot stores the main window rect, the left panel size, the track panel / mixer layout names,
  which tab each docker shows, and the position list of every extension window (here slot 0 "VAX DEFAULT").

## 6. Extension / script state
- **reaper-extstate.ini**: key-value sections per script / extension (53 sections here) - scripts keep their
  settings in the host, not in their own files.
-> **Max Studio:** a small key-value store API for our scripts / helpers.

## 7. Render presets
reaper-render.ini: named presets `<RENDERPRESET "name" rate channels ...` + base64 format blob
(e.g. "MP3 320", "vax 48000 24"). -> Max Studio: named export presets (format, rate, bit depth, dither).

## 8. Waveforms (peaks) - how they are made and shown
Settings (Preferences > Media > Peaks Generation, REAPER.ini):
- Peak caches are built **on import, on project load, and when media comes online**; several files **in
  parallel**, **longest media first**; stored in a `peaks/` subfolder next to the media, or (this install) in
  one alternate folder (`~/Documents/REAPER Media/REA PEAKS`) - separate small files per media file.
- **Desired cache resolution 300 samples per second** (default 300), i.e. one min / max pair per 160 samples at
  48 kHz for the overview; at closer zoom the audio itself is read.
- Extra peak kinds built only when needed: loudness (LUFS), spectral, spectrogram.
- Display (seen with our test signals): **linear amplitude** (a -6 dBFS signal fills half the lane, -12 dBFS a
  quarter), **min / max per pixel** (a 1-sample impulse and 1 ms bursts stay visible at full height), filled
  waveform with a centre line; at sample level "dots and lines"; vertical waveform zoom in dB (0.0 = off);
  waveform scaled by pre-FX volume / pan and take envelopes; drawn while recording; minimum lane height 8 px.
- Display modes: normal peaks, **spectral peaks** (waveform coloured by its dominant frequency), **LUFS-M /
  LUFS-S peaks** (waveform coloured by momentary / short-term loudness, colour scale -48 ... 0 LUFS, green ->
  yellow -> orange -> red), normal / spectral + LUFS graph, **spectrogram** (dB colour scale, log frequency,
  curve / contrast / brightness), normal or spectral + spectrogram.
-> **Max Studio:** multi-resolution peak files (e.g. 300 /s overview + 1/16 and 1/256 levels) built in a
background pool at import, longest first, in our Support/Peaks folder keyed by file hash; draw min/max per pixel,
switch to real samples (lines + dots) when < 1 sample per pixel; optional colour modes (frequency colour and
loudness colour) as a "2026" feature; waveform reflects clip gain.
