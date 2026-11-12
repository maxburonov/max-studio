# Ableton Live 12 Suite (trial) - what we saw (308)

Windows PC, 2026-11-12 12:51-12:55, by watching the program only (menus, Settings, key map mode). The trial was not yet
started (saving / export off), the demo set was open. Nothing measured yet: the audio device was MME/DirectX, 4096
samples (92.9 ms), so CPU numbers here would not compare with the Mac audioperf runs.

## Menus - things worth noting
- Edit: Cut / Paste / Duplicate / Delete **Time** (whole song section, all tracks); Split; Consolidate (clips -> one);
  **Fit to Time Range**; Quantize + Quantize Settings; **Extract Groove(s)** (timing of a clip as a groove);
  **Apply Transformation / Generator** (MIDI tools); **Simplify Envelope**; Freeze / Freeze and Flatten; Rename, Info text.
- Create: Insert Take Lane; **Capture MIDI** (what was played while not recording); Insert / Capture Scene;
  **Slice to New MIDI Track**; **Convert Harmony / Melody / Drums to New MIDI Track** (audio -> MIDI); Create Fade.
- Playback: Play from Insert Marker; Return Play Position to the start; Move Insert Marker to Playhead;
  **Hear Metronome Only While Recording**; Back to Arrangement.
- View: **Second Window**; Clip / Device view; MIDI note / envelope / **expression editor** (MPE); **Groove Pool**;
  Tuning (tuning systems); Automation mode (A); Expand all tracks; **Fold to Notes / Fold to Scale**;
  **Zoom to Time Selection (Z)**; Overview strip.
- Options: **Edit Key Map (Ctrl+K)** / Edit MIDI Map (Ctrl+M); Delay Compensation on/off; **Reduced Latency When
  Monitoring**; Draw mode (B); Step input; Highlight Scales; Chase MIDI notes; **Lock Envelopes** (automation stays
  in place when clips move); Solo in place / Solo switches; Audio Engine On (Ctrl+Shift+Alt+E).
- Track menu: Freeze; Insert / Show Take Lanes; **Link Tracks** (edit several tracks' takes together);
  **Save as Default Audio Track**; Assign track colour to clips.

## Key Map mode (Ctrl+K)
Every on-screen control (faders, mute / solo, transport, device knobs ...) is lit; click one, press a key = that key now
drives that control. A side list shows Key / Path / Name / Min / Max (a key can set a knob between two values).
The same for MIDI (Ctrl+M). -> We have MIDI controller mappings; **a key on any control** is new for us.

## Settings
- Display: Move clips with arrow keys; **Permanent scrub areas**; Follow behaviour (scroll / page); outline view in focus.
- Audio: driver, buffers, input / output latency shown, **Driver error compensation (ms)**, **test tone** and
  **CPU usage simulator** (load test without a project).
- Record / Warp / Launch: file type / bit depth, count-in, exclusive arm / solo, **Create Fades on Clip Edges** (short
  declick fades on every clip edge, on by default), auto-warp long samples, default warp mode.
- Plug-ins: multiple plug-in windows, auto-hide, auto-open.
- File & Folder: analysis files; **Similarity search analysis** (browser: "Show similar files", Ctrl+Shift+F);
  decoding cache with a size limit.

## For Max Studio (checked against our code; the user decides)
Already there: declick fades (edit.autoFades), Zoom to selection, metronome only while recording, Cut Section /
Insert Silence between locators, Capture MIDI, Basic Pitch melody -> MIDI.
New for us:
1. A key on any on-screen control (key map mode like our MIDI learn; min / max per key) - medium.
2. Paste / Duplicate Time over all tracks (we have cut / insert) - small.
3. Similar-sample search in the media browser (needs an audio fingerprint) - larger.
4. Audio -> MIDI for drums and chords (melody is there) - larger.
5. Lock envelopes (automation stays when clips move) - check what we do now first.
6. Second window (arrange on one screen, mixer on the other) - medium.
Comping: the user comps by muting clips with W (2026-11-12), so take lanes are not a priority.
