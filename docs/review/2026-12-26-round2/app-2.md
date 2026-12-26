# app-2: vocal editing (0.1.180, Linux, 2026-12-26)

Method: test programs that include the real `src/Main.cpp` and link the objects of the 0.1.180 build (`/tmp/app2/*.cpp`, compiled at -O0), so the real main window, commands, menus' actions and engine run. Commands were sent
through the command manager, mouse and keys by xdotool on Xvfb :102 (no window manager). Sound = the engine's offline render at 48 kHz, 32 bit, compared sample by sample. Undo = the text of all tracks before the action, after Undo and
after Redo. The app itself was run for the hooks splitgap, gluetest, warptest, warpsib, stretchtest, autofxtest, logictest and matchref. There is no audio device: nothing was judged by ear, nothing ran on a Mac.
Test sounds are synthetic: a 220 Hz tone (0.5), white noise, clicks, tone "words" (0.4 s every 0.7 s), the synthetic singers of matchref. No real vocal was used.

## Findings

### app-2-1 [HIGH] [CONFIRMED] Project.h:1585-1631 (AutoFades), Main.cpp:13251 (deleteMarqueeRange), 13181 (deleteClipsRippling) - a breath or a gap cut out of a clip leaves hard edges: a click
- Steps: a. split, split, select the middle, Delete. b. drag a range over the clip, Delete. c. split, nudge the right half away. "Short fades on new audio clips" is on (default).
- Happens, largest step between two samples at the edge (inside the tone it is 0.0144): a. left 0.4987, right 0.4885, both clips without a fade. b. left 0.4987, right 0.0046 (fade in 5 ms). c. left 0.4987, right 0.4995.
  With b. on a clip whose right rest is shorter than 1.5 s neither side gets a fade. The tone was cut near its peak on purpose: that is the worst case; in a quiet breath the step is as small as the sound there.
- Should: what the setting says: "Fades on the edges of new / cut audio clips, so they never click". The audio editor's "Cut it out" does it right (4 ms on both sides).
- Cause: AutoFades only looks at a clip when it is ADDED. The left part of a split is the old clip and is never looked at; the right part is looked at while it still joins the left one, so it gets nothing, also later when the neighbour is
  deleted or moved. The "one-shot" rule (< 1.5 s: no fade in) also takes short words.
- Fix: one function `edgeFades (track, time)`: audio clips that end or start at `time` without a clip that continues them get the short fade (undoable) where they have none. Call it at both edges in deleteMarqueeRange, for every removed
  clip's start and end in deleteClipsRippling, and for the old and new edges after a move / nudge. The one-shot rule only for a clip whose offset is 0 (the start of its file).

### app-2-2 [HIGH] [CONFIRMED] Main.cpp:8615-8665 (renderGlue, `p.usePlugins = false` at 8644) - Glue drops a clip's Take Volume line without a word
- Steps: a clip with a Take Volume line falling from 1.0 to 0.2 over 8 s, split at 4 s, both selected, Cmd+J.
- Measured, level at each second with the track's fader: before -15.3 -17.8 -20.6 -23.9 -27.9 -32.9 -39.6 -44.2 dB; after Glue -12.0 dB in all eight. The status says only "Glued into 1 clip".
- Cause: the line is a modifier of the track's volume parameter; Glue renders without the track's plug-ins, then removes the clips and the line with them. Take Pan and Take Pitch are built the same way (read, not run).
- Bounce in Place of the same clip (default settings) keeps the line: -15.3 ... -44.2 dB.
- Fix: in renderGlue, when a clip has a take curve with points: return "a clip has a Take Volume / Pan / Pitch line: use Bounce in Place, or reset the line first" (nothing is changed). Better later: render the volume line into the file.
  The same check for Merge to stereo (Tools.h mergeToStereo reads the file, gain and fades only; read, not run).

### app-2-3 [MEDIUM] [CONFIRMED] Main.cpp:13148-13178 (rippleAfter) - Ripple does not close the gap when the deleted clip was crossfaded with the next one
- Steps: Ripple per track, three clips in a row, delete the middle one.
- Measured gap left: no crossfade 0 s; crossfades of 5 ms (what Comp makes at its joins) 2.995 s; of 200 ms 2.8 s. Ripple "all tracks" with 200 ms leaves the same 2.8 s.
- Cause: only clips that start at or after the deleted clip's END move. A crossfaded next clip starts before it, so it counts as one that stays, and as nothing else moves the shift is 0.
- Fix: in deleteClipsRippling, before the removal, for every gap: when a clip that stays on that track starts inside the gap and ends after it, end the gap at that clip's start. Then rippleAfter gets the right `from` and `amount`.

### app-2-4 [MEDIUM] [CONFIRMED] Project.h:1604-1628 with Clipboard.h pasteClips - a range cut and pasted back at the same place leaves a dip at its end
- Steps: a 10 s clip, range 3-6 s, Cmd+X, playhead at 3.0, Cmd+V.
- Measured: the first 3 ms after 6.0 s: before -9.6 dB, after -19.8 dB; the largest difference to the original 0.393 at 6.001 s. At 3.0 s nothing changed.
- Cause: the right part got its 5 ms fade in when the range was cut. The pasted part joins it without a break, but the fade stays.
- Fix: when AutoFades finds that the new clip joins a clip with the same origin before / after it, take the fade of that neighbour away at the joint if it is not longer than `edit.fadeMs`.

### app-2-5 [MEDIUM] [CONFIRMED] Tools.h:362 (readClipAudio) and 407 (stripSilence) - Strip Silence on a looped clip cuts out what is heard
- Steps: words of 0.4 s every 0.7 s, clip 8 s long, loop of 2.8 s from 0.5 s in the file, Strip Silence.
- Measured: 83 796 samples above -34 dB (1.75 s) are gone, the first at 1.43 s. Plain, speed 0.8, reversed, pitch +3 and stretch markers: 0 lost.
- Cause: the file is read on from the clip's start as if it did not loop, so the silences belong to other places.
- Fix: in stripSilence return 0 when `c.isLooping()` and say "glue the loop first"; or read the loop round. The transient finder reads the same way (Audio Quantize of a loop: not run).

### app-2-6 [MEDIUM] [CONFIRMED] BatchFades.h:57-58 - Batch Fades applied again moves the cut when the crossfade sits before or after it
- Steps: two clips that meet at 4.0 s, crossfade 200 ms, "before the cut", Apply four times (as one does while trying lengths).
- Measured: the crossfade ends at 4.0, 3.9, 3.8, 3.7 s. "After the cut" goes the other way: it starts at 4.0, 4.1, 4.2, 4.3 s. "Centred" stays.
- Cause: the cut is taken as the middle of the overlap, whatever the place was.
- Fix: keep the cut on the right clip (`maxXfadeCut`, seconds from its start, undoable) and use it while it lies inside the overlap; else the middle.

### app-2-7 [MEDIUM] [CONFIRMED] AudioEditor.h:547-560 with 701 - after "Gain" or "Fade in" on a part, Undo empties the audio editor
- Steps: open a clip in the audio editor, select a part, Gain -6 dB, Cmd+Z.
- Happens: the song is as before, but the window shows "Double-click an audio clip to edit it here" (picture `/tmp/app2/ed1.png`). The same after "Fade in over it". After "Cut it out" the editor stays on the clip.
- Cause: the editor goes over to the new middle piece; Undo removes that piece, and the timer sets the editor to nothing.
- Fix: remember the track and the time shown; at line 701, when the clip is gone, take the audio clip of that track under that time (keepView), and only if there is none show nothing.

### app-2-8 [MEDIUM] [CONFIRMED] Main.cpp:16455 (nudgeClips, `cutUnder (clips, {})`) - layers off: a nudge of 10 ms destroys the clip's crossfade
- Steps: Settings > Overlapping clips: layer them = off (not the default). Two clips with a 200 ms crossfade, nudge the right one +10 ms, then -10 ms.
- Measured: the left clip is cut at 3.91, then at 3.90 s, its fade out is gone, the right one keeps its 200 ms fade in: -15.6 dB before the joint, -39.9 dB right after it (20 ms windows).
- Cause: a drag passes the clips that already lay over the moved one as `keep`; the nudge passes none. With layers on (default) nothing is cut.
- Fix: collect `keep` as mouseUpStd does (laidOver) before the move. The Move / Shuffle actions (Main.cpp:16291) also pass none (read, not run with layers off).

### app-2-9 [LOW] [CONFIRMED] Handling.h (HeldDrag) with Main.cpp:16585, 16774 - Esc does not give up a drag while Option is held
- Steps: Option-drag inside a clip (slip) or at its edge (stretch), press Esc with Option still down.
- Happens: the slip (0.4 s) and the stretch stay, one undo step. All other drags tried came back with no undo step.
- Cause: Option+Esc is not the key Esc, so the command behind Esc is not called. - Fix: in the main window's keyPressed: key code Esc with any modifier while `HeldDrag::active()` -> `HeldDrag::escape()`.

### app-2-10 [LOW] [CONFIRMED] tracktion_ClipOwner.cpp:855-868 (split) - a cut inside a long fade changes the level
- Steps: fade in of 2 s, split at 1.0 s. Measured: just before the cut -15.4 -> -9.3 dB, just after it -15.1 -> -9.2 dB. The same with a fade out.
- Cause: the left part's fade is shortened to its new length and reaches full level at the cut; the right part starts at full level.
- Fix: two plain fades cannot draw it. Say it in the status line ("the fade ends at the cut now"), so it is not a surprise.

### app-2-11 [LOW] [CONFIRMED] Main.cpp:13643 (forSelectedAudio) - "Strip silence: 1 clip(s)" when nothing was stripped, "Normalize: 1 clip(s)" when the target was not reached
- A clip without silence: that text, nothing changed (and an empty undo step was begun). A -40 dB clip normalised to -1 dB: the gain stops at +24 dB, the peak is -16 dB, the text is the same.
- Fix: let the functions return what they did: "No silence of 0.25 s found", "Normalize: +24 dB is the most a clip can have (peak -16 dB)".

### app-2-12 [LOW] [CONFIRMED] RegionTools.h (Move::shuffleLeft) - Shuffle opens a crossfade
- Two clips with a 200 ms crossfade and a third one, Shuffle Left: the pair goes from 3.9 / 4.1 to end 4.1, start 4.1, each keeps its 200 ms fade: a fade to nothing and up again. Shuffle Right is built the same way (read).
- Fix: `at += len` minus the overlap the clip had with the next one when both fades were a crossfade.

## Inventory
| Tried | Result |
|---|---|
| Split: command, Option-click, 20 at once, tone in 44.1 / 96 kHz files | ok; 20 Undo = as before, 20 Redo = 21 clips; largest difference by a split 0.0009 (resampling) |
| Split while playing (hook splitgap) | ok, 0 breaks in the tone |
| Split, range cut + paste back on speed 0.8 / stretch markers / pitch +3 | hits stay within 0.90 ms, none lost |
| Split inside a fade | app-2-10 |
| Delete of a clip, of a range (keys and mouse) | Undo exact; app-2-1 |
| Ripple per track / all tracks, a clip and a range | app-2-3; the range closes |
| Fade in / out by mouse, double-click removes, Esc, clip shorter than its fades and longer again | ok |
| Crossfade by the lower edge, both sides; two files | ok, one undo step |
| Batch Fades: before / centred / after, repeated | app-2-6 |
| Fade curve menu, tape start / stop | not reached |
| Trim left / right by mouse, also with stretch markers; Esc | ok |
| Clip gain up / down / reset, Normalize, Gain Staging | ok; app-2-11 |
| Stretch by Option + either edge, Esc | ok; app-2-9 |
| Slip by Option drag, slip commands | ok; app-2-9 |
| Word Stretch: click, drag, Esc; Add Stretch Marker; Warp to grid, triplets, 6/8 feel | Undo exact |
| Audio Quantize 100 %, 50 %, 6/8 | Undo exact; the sound of the cuts not measured |
| Copy / paste: same track, other track, crossfaded pair, range, stretch markers, take volume line, other project at 93 BPM | ok (pasted whole clips null); app-2-4 |
| Cut, Duplicate, Clips to track above / below, move by mouse in time / over a clip / to a track | ok |
| Nudge 10 ms and a grid step; Shuffle | app-2-8, app-2-12 |
| Cmd+Z in the middle of a mouse move | refused with a message, one Undo afterwards = as before |
| Copy / Paste / Duplicate Time | ok, Undo exact |
| Glue: plain, stretched, pitched with gain, crossfaded | residual -44.5 to -46.9 dB, the largest differences in the last 5 ms (a second short fade out); app-2-2 |
| Bounce in Place with a take volume line; Reverse, and back | ok; reversed = the mirror exactly |
| Strip Silence: plain, speed, reverse, loop, pitch, markers | app-2-5 |
| Audio editor: gain, cut, fade on a part, across a joint | -6.00 dB inside, 0.00 outside; app-2-7 |
| Mute, Hear Only This Clip, Mono / Stereo, Clip Pitch, Trim and Select actions | Undo exact where something changed |
| Match to Reference: hook (0 failed; tuned notes 34.8 -> 1.1 cents off), trimmed clip with gain and fade | ok, levels within 0.2 dB, Undo exact, Previous Take goes back |
| Auto FX: hook (0 failed), a vocal cut into 18 pieces | ok, the same 17 phrases, Undo takes it all away |
| Melodyne link without the plug-in: Edit, Remove, Unlink | ok: says why, changes nothing |
| Save, new project, open: fades, crossfade, markers, speed, pitch, gain | the same clips, difference 0 |

Fixes of round one tried again and holding: arrange-19, arrange-29, arrange-41, control-11 (but app-2-9), c3-1, midi-46 (but app-2-7).
Not reached: comping by hand, Tempo Match, Tempo Detect, Follow Key / Chord / Tempo as sound, Chop, Stem Splitter, External Editor, Mouse Actions other than the standard ones, the fade menus, clip FX, real vocals, listening.

## Hand tests, only on the Mac (a few minutes)
1. Melodyne: edit a note, then split, Cmd+D, copy to another track, Cmd+Z after each: the edit stays in every piece. Item > Unlink Melodyne Copy, change one: the other stays.
2. Cut a breath out of a real vocal by a range + Delete, listen to both edges alone and loud (app-2-1).
3. Match to Reference > Open in Melodyne: the markers stand at the places it names.
4. Option-drag inside a clip, Esc with Option held (app-2-9).
