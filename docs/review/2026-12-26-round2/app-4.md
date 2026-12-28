# app-4: mixing (version 0.1.181, 2026-12-26)

How it was tested: small programs that link the objects of the 0.1.181 build (/tmp/app4/a.cpp, b.cpp, d.cpp; their output in /tmp/app4/log_*.txt), 48 kHz, 512 samples, render and live playback through a hosted device;
and the app itself (/tmp/app4/MaxStudio, display :104, test clock 44.1 kHz) with mouse and keys. Tones of 0.25 peak: a stereo clip alone gives -15.05 dBFS RMS. "Touch return" was 150 ms (the app's default) where it says so.
Only this file was written in the project. The older reports were searched by keyword after the tests, not read through.

## Part 1: findings

### app-4-1 [HIGH] [CONFIRMED] tracktion_EditNodeBuilder.cpp:1527 (AuxSendNode), tracktion_TestNodes.h (ReturnNode) - a pre-fader or dry send of a mono clip reaches the bus on the LEFT side only
- Steps: a mono vocal on a track, a send set to "Pre-fader" (no insert on the track) or "Pre-FX (dry)", to a reverb bus.
- What happens: the bus gets the vocal on the left, nothing on the right. Post-fader is right.
- Proof (render = live), bus only, L / R: post -18.06 / -18.06; pre -15.05 / -inf; dry -15.05 / -inf; pre with a reverb on the bus -16.37 / -39.90; a stereo clip pre and dry -15.05 / -15.05. With a compressor in front of the pre-fader send both sides are there (-16.75 / -15.93): the insert makes it stereo.
- Why: the signal has one channel until the fader (or an insert) makes two of it; the return adds channel by channel. The same cause as the mono mic of app-1-1, at another place.
- Should: the same sound on both sides.
- Fix: where the return's sends are summed, a send with one channel is added to all channels of the return, and a return whose sends are all mono has two channels. (Widening the node in front of AuxSendNode with MonoToStereoNode is shorter, but gives the inserts behind a dry send two channels.) Mixes with such sends get the right side back: tell the user.

### app-4-2 [HIGH] [CONFIRMED] tracktion_AutomatableParameter.cpp:1209, 1557, 1583 - taking hold of an automated fader in Touch makes the level jump; Write plays another level than the one it writes
- Steps: a track with volume automation at -10 dB whose fader stood at 0 dB before; Touch; Play; press on the fader and hold it still.
- What happens: the sound goes up by 10 dB until the mouse moves, while the line and the tip at the fader say -10.0. In Write it is so from Play on.
- Proof: program, track / bus folder / plain folder alike: playing -25.1 dBFS, held still -15.2, let go -25.2; the line stays at -10. Write: fader 0.0, heard -15.1, the line written starts at -10. App: header fader of a track held for 1.2 s: tip "-10.0 dB", the strip's level box 0.0, its peak box from -22.0 to -12.0.
- Why: while a parameter "records", the automation is not read and `currentParameterValue` (the value last set by hand) plays. Since round one (arrange-12) the press begins the recording, before the first move.
- Fix: when recording begins (parameterChangeGestureBegin and punchInWriteParam) and the mode is not Read, first `currentParameterValue = currentBaseValue.load()` if the parameter has automation points; then set isRecording.

### app-4-3 [HIGH] [CONFIRMED] tracktion_AutomationRecordManager.cpp:463-469 - a ride with a pause is written as a slope: it plays back differently from what was heard
- Steps: Latch (or Touch, Write), fader to -6 at 1 s, hold it there, to 0 dB at 3.9 s.
- What happens: written points 0.99 = -10, 0.99 = -6, 3.94 = 0: one straight line over the whole pause.
- Proof: heard while writing -6.0 at 1.2, 2.5 and 3.8 s; the line gives -4.8 at 1.5, -2.7 at 2.5, -0.8 at 3.5 s: up to 5.2 dB off. Track and bus folder alike. App: held still 1.2 s, then moved: the line climbs from the press on (/tmp/app4/g7.png: a point at about 1.9 s, the next at about 3.4 s).
- Why: `lastChangeFlushed` keeps the time of the last MOVE. The next flush removes everything from there on, with it the point that held the value, and adds only the new moves.
- Fix: in flushAutomation, when there are new changes and the first one is later than `lastChangeFlushed->time`, put `Change { first.time, lastChangeFlushed->value }` in front of them; the same in both halves of the loop branch.

### app-4-4 [HIGH] [CONFIRMED] Session.h:631 (makeFolderBus) - the first insert on a plain folder takes its level off twice; after reopening the song it is louder again
- Steps: a plain folder with its fader at -10 dB, "+ insert", Max EQ (flat).
- What happens: the mix of the folder drops by 10 dB, the fader still says -10. Saved and opened again, the level is right, that is 10 dB louder than what was mixed meanwhile.
- Proof: app: true peak -22.0 before, -32.0 after. Program: heard -10.0 before, -20.0 after, the VCA still plays at -10.0. The saved file has the VCA at 0 dB; opened again it renders with a peak of -22.04. One Undo is right.
- Why: the VCA is set back with `vca->state.setProperty (volume ...)`. The parameter follows its property only during Undo / Redo (AutomatableParameter.cpp:1256), so only the saved text changes. This is the fix of c4-8.
- Fix: `vca->setVolumeDb (0.0f)` in place of the setProperty line (it writes the property too).

### app-4-5 [HIGH] [CONFIRMED] tracktion_AutomationRecordManager.cpp:320-327 - Touch does not go back to the old level: after letting go the line slopes to the next old point, however far away
- Steps: volume line at -10 from 0 to 12 s (a point at each end), Touch, ride to -2 from 1 s, let go at 2.2 s.
- What happens: -2 at 2.39 s, then a slope up to 12 s. On an empty line (fader at -6) everything after the ride stays at the ride's last value (-2.0). "Touch return time" (Settings, 150 ms) has no effect. Latch and Write do the same at Stop.
- Proof: points 0.00 = -10, 0.99 = -10, 0.99 = -8.4, 1.18 = -2, 2.39 = -2, (12 = -10); measured without the return time: -4.0 at 7.0 s where -10 was. Track and plain folder alike; the bus folder was measured without the return time only, same result. Write over a line with a step (-10, from 2.1 s -4), stopped at 3.5 s: -9.6 at 4.0 s, -6.3 at 8.5 s where -4 was.
- Why: the old points under the pass are removed and nothing is put at its end; the return is worked out from the changed curve, and from the time of the last move, not of the release.
- Also at the start of a cycle: cycle 1-4 s, Touch from about 2.5 s over the end of the cycle: the line BEFORE the cycle changes too (-5.6 at 0.5 s where -10 was), a slope from the old point at 0 to the ride at 1 s.
- Fix: keep a copy of the curve when the pass begins (AutomationParamData); at punch-out add the last value at the time of the release and the old curve's value there + return time (at least 1 ms); with an empty old curve `originalValue`; in a cycle also the old value right before the cycle's start.

### app-4-6 [MEDIUM] [CONFIRMED] Main.cpp:13179 (rippleAfter) - Ripple "All tracks" leaves the automation of the folders where it was
- Steps: a step at 6 s on a bus folder, a plain folder and a track; Ripple: all tracks (Option+P twice); delete a clip of 2 s before it.
- What happens: the clips and the track's line move to 4 s, both folders' lines stay at 6 s.
- Proof (app, saved file): track 3.90 = -10, 4.00 = 0; Bus and VCA folder 5.90, 6.00 as before. Insert Silence, Cut Section and a tempo change do move the folders' lines (program: the same points on folder and track).
- Why: the loop goes over the clip tracks only; folders have a line since 0.1.181.
- Fix: after the loop, when `only == nullptr`: for every folder with `ArrangeView::canAutomate`, `removeRegionAndCloseGap` over the smallest shift of the tracks inside (none when one of them stayed).

### app-4-7 [MEDIUM] [CONFIRMED] Arrange.h:1218-1226, Panels.h:18-25, ControlSurface.h:129 - Touch on a folder: the header's fader, the plain folder's strip and the FaderPort (plain folder) do not say when they are held
- Steps: folder in Touch, Play, move the header's fader, hold it still, let go after 3.5 s.
- What happens: writing ends 2 s after the last move although the fader is held; let go right after the move, it writes on for 2 s.
- Proof: moved until 1.47 s, let go at 4.98 s: the line leaves -2.0 at about 3.5 s (-2.8 at 4.5 s); with the gesture it holds until 4.98 s. Bus and plain folder. The bus folder's strip in the mixer has the gesture (bindVolume). The strip of a plain folder and the FaderPort: by the code, not run.
- Fix: `heldParam.begin (volume or VCA volParam)` in onDragStart and `end()` in onDragEnd, as for tracks; the same in FolderStrip (fader and pan); beginGesture / endGesture for a VCA in ControlSurface.

### app-4-8 [MEDIUM] [CONFIRMED] tracktion_AutomationRecordManager.cpp:138 (punchInWriteParams) - a Write pass has no undo step of its own: Undo takes the edit before it back too
- Steps: rename a track (or any edit), Write, Play, Stop without touching a fader, Undo.
- Proof: one Undo "Rename" brings back the old line AND the old name; track, bus folder, plain folder. With a fader move in the pass, "Fader" goes first and leaves 5 of the pass's points, then "Rename" takes the rest and the name.
- Fix: `beginNewTransaction ("Write automation")` before punchInWriteParams, only when a parameter will be written.

### app-4-9 [MEDIUM] [CONFIRMED] tracktion_VolumeAndPan.cpp (addMonoClipGains), tracktion_CombiningNode.cpp - the new mono rule sits before the inserts: on a mixed track the PAN knob changes the pre-fader sends, the side-chain key and the compressor
- Steps: a mono vocal; a stereo (or MIDI) clip anywhere on the same track; a pre-fader send, a key for a compressor elsewhere, or a compressor on the track; turn the pan.
- Proof: pre-fader send L / R at pan 0: -18.06 / -18.06, pan -1: -15.05 / -17.15, pan +1: -17.15 / -15.05 (without the stereo clip it does not depend on the pan; its right side is missing, app-4-1). Compressor before the fader, out: pan 0 -26.40 alone, -24.08 with the stereo clip; pan -1 -23.39 / -22.65.
  Track as side-chain key, the keyed track goes down by 4.42 dB at pan 0 and by 5.72 at pan -1 or +1. done-app1 names the 3 dB for a compressor, not the pan, the sends or the key.
- What holds: the level behind the fader, see the inventory.
- Fix (a choice): in front of the inserts only the law's centre gain, the same for every pan: sends, keys and compressors stand still again, a hard-panned mono clip on a mixed track is then up to 3 dB lower than alone. Or keep it and send / key without the law. The first is small and predictable.

### app-4-10 [MEDIUM] [CONFIRMED] Project.h:1776 (SoloSends) - solo a vocal whose reverb bus sits in a folder: every track of that folder is heard too
- Steps: folder F with tracks a and b and the reverb bus; vocal x with a send to it; solo x.
- Proof: heard a 0.0 dB, b 0.0 dB (should be silent), x as before; with the bus outside F: a and b silent. Bus folder and plain folder, render and live.
- Why: the folders above the bus are made solo-safe, and a solo-safe folder keeps all its tracks.
- Fix: leave out `keep.insert (f)`, keep `addSendsOf (*f)`. A folder is let through already when one track in it is solo-safe (measured: a solo-safe alone in F, x soloed: a heard, b not).

### app-4-11 [MEDIUM] [CONFIRMED] Session.h:623 - an insert on a plain folder that has automation: its fader and its line are two different things from then on
- Steps: a plain folder with a volume line at -10 (possible since 0.1.181), first insert.
- Proof: heard stays -10.0, the fader shows 0.0 dB and does not follow the line; the line's list has "Volume" twice (VCA with the points, Volume & Pan without); fader to -5: heard -15.0. A Touch ride on the fader goes to the other, hidden line (by the code).
- Fix: in makeFolderBus copy the VCA's points and value to the new fader, clear the VCA's curve and set it to 0 dB, in the same undo step; `maxAutoParam` to the new Volume.

### app-4-12 [LOW] [CONFIRMED] ChannelStrip.h:581 - the peak box in the left strip keeps the peak of the track that was selected before
- Proof: app: track b peaked at -10.6; then track a (peak -12) and the folder Plain (master true peak -32.0) selected: the box says -10.6 for both.
- Fix: `meter.resetPeak()` in the strip where another track is attached (not on a rebuild for the same track).

### app-4-13 [LOW] [CONFIRMED] Routing.h (outputTargetName, goesToMaster) - a track in a bus folder says Output "Master"
- Proof: track in a bus folder at -20 dB: heard -20.0, the box says "Master" (strip and left panel too). A folder bus in a folder does show its parent.
- Fix: in outputTargetName return the name of the nearest bus folder above when the output is the default.

### app-4-14 [LOW] [CONFIRMED] Arrange.h:2160, 1359 - names: the parameter box of a plain folder says "VCA" (its line says Volume); every folder is labelled "Folder · bus", also a plain one
- Fix: `Automation::displayName` for the VCA in refreshParamBox; "bus" only for isSubmixFolder().

### app-4-15 [LOW] [CONFIRMED] Automation.h:14, 42 - the copy of a folder or track shows Volume where the original showed Pan or a plug-in
- Proof: bus folder with Pan shown, copied: the copy shows Volume (points and mode are copied). Why: the choice is kept by the plug-in's ID, the copy has new ones. Fix: also keep the place in the plug-in list, use it when the ID is not found.

### app-4-16 [LOW] [CONFIRMED] - points drawn while stopped: the fader does not move until Play or the playhead is moved
- Proof: points at -10 around the playhead, 0.5 s later the parameter is still 0.00: track, bus folder, plain folder. Fix: after an edit of the line in Stop, `updateToFollowCurve (playhead)`.

### Gaps
- [GAP] A plain folder has no strip in the mixer (F3): its -10 dB is not seen there, the tracks in it show 0.0.
- [GAP] A track dropped under an EMPTY folder's row lands beside it, not in it (Arrange.h reorderDrag, `inside` needs a first track): tried in the app.

## Part 2: inventory
element | tried | verdict
---|---|---
Folder line: Read, bus (volume, pan), plain folder, plain in bus, bus in plain | render and live at 8 places | ok, both equal, levels as drawn
Fader follows: playing, playhead moved | track, bus, plain | ok; points drawn in Stop app-4-16
Touch, Latch, Write | with and without a held fader, over a cycle's end | app-4-2, 3, 5, 7, 8
Range on a folder line: Option+drag, Copy, Paste, drag up / down, Delete | app and program | ok
Paste onto a track, onto pan | program | ok
Undo of points, paste, delete, a Touch / Latch pass | program, paste in the app | ok, one step
Insert Silence, Cut Section, tempo change with folder lines | engine calls, not the menu | ok
Ripple, all tracks | app | app-4-6
Save and reopen: folder volume, pan, effect line, plain folder, mode, shown line | render before / after | ok, residual -338 dB; the plug-in's line only heard, not looked at
Copy of a folder with automation | engine's copy | app-4-15
First insert on a plain folder | app and program | app-4-4, 11
Mono beside stereo: pan 5 places, pan automation, stereo and dual pan, polarity, fader bypassed, in a plain folder, into another track, frozen and then panned, muted stereo clip, left channel of a stereo file | against the clip alone | ok within 0.01 dB
the same with width 0 / 50 % and pan 0.5 | | up to 0.85 dB off (named in done-app1); 150 % and pan 0 ok
the same with sends, side-chain, compressor | | app-4-9
Sends post / pre / dry, mono and stereo, to a bus, with reverb | render and live | app-4-1
Side-chain: key mono / stereo | program | works; app-4-9
Solo: track, folder, folder with a muted track, muted folder, folder bus with its reverb, reverb bus alone, solo-safe track / folder / bus | bus and plain folder, render and live | ok; bus in a folder app-4-10
Groups: bus folder + track: level, mute; while the bus's automation plays | program | ok; plain folders are not in groups (as documented)
Output of a track in a bus folder set to another track | program | ok; name app-4-13
Mixer window with folders | looked at | gaps
Meters: master, true peak, header, strip | app | ok; app-4-12
The app's own checks: solosend, folderlevel, busstrip, sendlevel, busorder, mastertest | run | no failure reported

## Only on a Mac (hand tests)
1. FaderPort: a track with automation, Touch, hold the fader still for 3 s while it plays: the level must not jump (app-4-2), the motor must not fight the hand.
2. FaderPort on a plain folder in Touch (app-4-7).
3. A mono vocal with a pre-fader send to one of his own reverbs: is the right side there (app-4-1; third-party reverbs may make their own right side from the left).

## Not reached
Sends' own automation; automation of a plug-in's knobs from its window on a folder; the master's inserts, mono, dim; the FaderGang (several selected faders) and exclusive solo by hand; Routing window; 44.1 / 96 kHz and other buffer sizes for these tests; 100 tracks;
recording automation while audio is recorded; adding or removing the stereo clip while it plays; each fix of round one in this area one by one.
