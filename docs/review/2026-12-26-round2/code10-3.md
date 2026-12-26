# Code tester 3 of ten: arrange, comping, warp, groove, audio quantize, audio editor, batch fades, grid to audio, tools, common, top bar
Snapshot /home/claude/wt/read (0.1.178). 11 files, 14 871 lines, every line read. "App" = the Linux build of 0.1.178 (/home/claude/msbuild, 05:17) driven with real mouse and keys
on a display of my own; "program" = /tmp/c3/p.cpp (the code's own formulas, or its own header). Pictures and scripts: /tmp/c3.

## Findings

### c3-1 [HIGH] [CONFIRMED, app] Tools.h:283-326, 343, 405, 570 - Strip Silence on a clip with stretch markers cuts out what is sung and keeps the silence
- Steps: a 4 s clip: tone 0-1 s, silence 1-3 s, tone 3-4 s. Word Stretch: drag the second tone from 3.0 to 1.75 s. Clip menu > AI & Convert > Strip Silence.
- What happens: the part from 1.0 to 3.0 s goes, with nearly the whole second tone in it (it plays there now); the piece that is left on the right is silence (/tmp/c3/w1.png before, y1.png after).
- Why: ClipPart / partOf carry offset, length, speed and reversed, but not the stretch markers. readClipAudio reads the file as if there were none, and the cuts are made at song times.
- The same cause, by reading: Quantize with Cut (quantizeAudio), Shift+W and Option+Cmd+click (Arrange.h:4257), Read Groove from Clip (Groove.h:322), Tab to Transient (Main.cpp:13028; its key has no markers either),
  Chop (Main.cpp:11754), Audio to MIDI (AudioToMidi.h:98). Word Stretch itself (flexTransients) does it right.
- Fix: ClipPart gets `std::vector<std::pair<double, double>> warp` (source, warp; file seconds), filled in partOf when getWarpTime() and there are 2 markers or more, and added to key(). In readClipAudio, when it is not empty:
  read the whole source span of the clip, and fill out[i] for the content time offset * speed + i / rate from the source time interpolated between its two markers.
  Warp::warpToGrid must go on with the unwarped hits (it makes the markers anew from the source): there `auto p = Tools::partOf (c); p.warp.clear(); auto hits = Tools::clipTransients (p, sensitivity);`.
  The Main.cpp:13028 key needs the markers too. Chop must turn its times back into file times (warpTimeToSourceTime).

### c3-2 [HIGH] [CONFIRMED, program; not in the app: the server has no input to record from] TopBar.h:1572-1579, 1466-1495 - after a take with Count-in or Pre-roll the playhead comes back before the place where the recording was started
- Steps: Count-in 1 bar (or Pre-roll 1 bar), cycle off, playhead on bar 9 (16.00 s at 120 BPM), Record, Stop. Record and Stop again.
- What happens (the timer's lines fed with what the engine does): count-in: 13.85 s after take 1, 11.70 after take 2, 9.55 after take 3. Pre-roll: 14.10, 12.20, 10.30. Without either: 16.00 each time. So the second take starts 1 1/8 bars too early and off the bar line.
- Why: the engine puts `position` on the count-in's start (tracktion_TransportControl.cpp:1585); with a pre-roll startRecording does it itself (:1492). The timer sees a jump of more than 0.35 s while playing and takes it for a click
  on the ruler: `lastLocate = pos`. "Return to start position on stop" (on as standard) then goes there. At bar 1 nothing shows, so a test from bar 1 misses it.
- Fix: in startRecording, after the isRendering() block: `if (! t.isPlaying()) { lastLocate = t.getPosition(); stoppedAt.reset(); locateMs = Time::getMillisecondCounterHiRes(); }` and at :1578 `if (jump && ! wrap && ! t.isRecording())`.
- Hand test on the Mac: the steps above.

### c3-3 [MEDIUM] [CONFIRMED, app] GridToAudio.h:51-60, 87, 288, 572 - Grid to Audio on a loop that follows the tempo cuts its end off
- Steps: drop "Loop 100bpm.wav" (8 beats, 4.8 s) into a 140 BPM project (it follows the tempo by itself, "follow on drop"). Functions > Stretch & Tempo > Grid to Audio, Apply. The same way: let the clip go on the Tempo lane.
- What happens: the window shows 6 of the 8 beats ("6 beats, 2 bars"); after Apply the clip plays beats 1-6 only, beats 7 and 8 are behind its right edge (/tmp/c3/g2.png, g3.png). A trimmed start moves as well.
- Why: the analysis and the picture use getSpeedRatio(), which is 1 for a clip that follows the tempo, and apply() calls setAutoTempo (false) without giving the clip the length and offset it needs at its own speed.
  Tempo Detect had the same fault and was corrected (code-4, Main.cpp:11864-11873); this place was not.
- Fix: one function for both, called with the undo step open and before anything is measured: `was = Tools::fileRate (c); pos = c.getPosition(); c.setAutoTempo (false); k = was / Tools::fileRate (c); c.setPosition ({ { start, length * k }, offset * k })`.
  Because the window can be cancelled: let analyse() and Preview work with these numbers (clipLen * k, offset * k) and do the change itself in apply(), in place of line 288.

### c3-4 [MEDIUM] [CONFIRMED, program with the real header] maxdsp/QuantizeGrid.h:23-34, used by Warp.h:460-500, Tools.h:564-600, AudioQuantize.h - in 5/8, 7/8 and 9/8 audio is quantized beside the drawn grid
- Steps: 7/8, grid 1/4, a clip from bar 2 on, Warp Transients to Grid or Audio Quantize.
- What happens: a hit that sits exactly on a drawn line is pulled off it: beats 7, 9, 11, 13 go to 6, 8, 10, 12 (an eighth early). The same in 5/8 and 9/8, with swing also at 1/8 in 7/8, and behind a change of signature. 4/4 and 6/8 are right.
- Why: lineFor counts its pairs of lines from beat 0 of the song. The arrange (arrange-11), the piano roll and the audio editor's markers (midi-6 / 7) count from the bar line; the audio quantize got only the note value.
- Fix: QuantizeGrid gets `double origin = 0.0, barEnd = 0.0;`. lineFor: `start = origin + floor ((beat - origin) / pair) * pair`, and when barEnd > origin no line lies past barEnd and barEnd itself is one. The callers set both for every hit from
  Tools::barAtBeat (ts, b) before leftAlone / target (warpToGrid, quantizeAudio's targetOf, previewMoves and both loops of paintPreview).

### c3-5 [MEDIUM] [CONFIRMED, app] Arrange.h:6586-6598, 3291 - with "layers" off a clip dragged sideways and a little up or down can stay lying over another one: both play
- Steps: "Overlapping Clips Play Together" off. Drag a clip of the first audio track a beat to the right and up onto the folder row above it. Let go. Delete the moved clip.
- What happens: the clip under it is still whole. The same move straight to the right cuts it, as it should (/tmp/c3/ka.png straight, kc.png with the row).
- Why: a row change asked for goes to moveClipsByTracks only; when that finds no track to go to (delta 0 after groupDelta, an empty plan, a frozen track) it returns before cutUnder, although the move in time was made.
- Fix: give `keep` (worked out in mouseUpStd for both ways) to onMoveByTracks too, and call `cutUnder (clips, keep);` before both early returns.

### c3-6 [MEDIUM] [CONFIRMED, app] Arrange.h:5129-5143, 5326-5335 - with "Clicking in the arrange moves the playhead" on, a double-click does not open a clip and a right-click on the same place gives no menu
- Steps: switch the setting on (it is off as standard). Double-click the middle of an audio clip; right-click there.
- What happens: neither the editor nor a menu (/tmp/c3/f1.png, f2.png); a right-click 80 px beside it works. With the setting off the double-click opens the editor (e1.png).
- Why: the first click puts the line exactly under the mouse, and the line's overlay takes the next press within 4 px. `yields` gives way only within 9 px of a clip's edges. By reading, a right-click on the line gives nothing with the setting off too.
- Fix: in playhead.yields, for a ClipView: `if (Prefs::flag ("edit.clickLocates")) return true;` (the line is then moved from the ruler or an empty lane). In PlayheadOverlay::mouseDown: a popup press goes to the component under the line
  (laneArea.getComponentAt, mouseDown with e.getEventRelativeTo), and mouseDrag / mouseUp ignore it.

### c3-7 [MEDIUM] [CONFIRMED, app] AudioEditor.h:383-399 - a double-click in the audio editor's ruler switches Warp on and stretches the audio
- Steps: open a clip that is not warped, double-click a place in the ruler between two beats.
- What happens: Warp is on, a marker is there, and the sound is pulled to the nearest line: the second tone moved (/tmp/c3/e3.png).
- Why: control-19 made the ruler the place for the playhead (mouseDownStd :335), but mouseDoubleClick still takes the whole viewArea(), ruler included.
- Fix: at the start of mouseDoubleClick: `if (e.y <= viewArea().getY() + rulerH || e.mods.isPopupMenu()) return;`

### c3-8 [LOW] [CONFIRMED, program] Arrange.h:3885-3891, 4019-4043 - a crossfade over a small pause makes a hole
- Two clips up to 6 px apart count as touching (150 ms at 40 px/s). crossfade() takes the right clip's start as the cut and forgets the pause: with a pause of 100 ms a 100 ms crossfade has no overlap at all and both sides fade to silence; 150 ms has 50 ms of overlap under 150 ms fades.
- Fix: `gap = jmax (0.0, rp.start - lp.end)`; the left side runs on by gap + a (limited by leftRoom, taken off the overlap when it lacks), and the fades are as long as the real overlap.

### c3-9 [LOW] [CONFIRMED, by reading] Arrange.h:2866-2878 - clips on a frozen track are still moved, trimmed and slipped when they are in the selection of a clip that is not frozen (arrange-43 stops only the pressed one)
- Fix: in the loop that fills `group`: skip clips whose track isFrozen (te::Track::anyFreeze).

### c3-10 [LOW] [CONFIRMED, by reading] Arrange.h:4636 - with layers a crossfaded pair under a longer clip is drawn over it
- A 0-10 s, B 2-5, C 4.9-8, B and C crossfaded: the group ends at B, so C gets the full height and covers A. Fix: end the group at a crossfade only when nothing else reaches past it: `&& ! (crossfaded (*v[j - 1], *v[j]) && groupEnd <= v[j - 1] end + eps)`.

### c3-11 [LOW] [CONFIRMED, app] AudioEditor.h:243, 557 - "547.647 ms selected": String (x, 0) does not round (design-9). Fix: UI::whole (...).

### c3-12 [LOW] [CONFIRMED, app] AudioEditor.h:249-260 - in a 1600 px window with the inspector and the master open the "Ext. editor" button is not there and "Melodyne" is squeezed (/tmp/c3/e1.png). Fix: the name's 200 px give way first, then the two step pairs.

### c3-13 [LOW] [CONFIRMED, by reading] Arrange.h:3946 - fade lengths "1 bar" / "2 bars" are always 4 and 8 beats, also in 3/4 and 6/8. Fix: ArrangeView::barOf at the clip's start.

Counts: HIGH 2, MEDIUM 5, LOW 6, GAP 0.

## Looked at and found right
- Missing beginNewTransaction in many menu items (polarity, track colour, Channels, Clear Warp Markers) is no undo hole: the engine closes a step by itself 350 ms after the last change with no mouse button down.
- Esc in a drag (HeldDrag): all modes of a clip, the ruler, header, lanes and the audio editor give back what they changed; no step is undone when nothing was changed.
- The time range left in a saved project is taken out on loading (Project.h:1508).

## Seams looked at
Handling.h (whole), ClipRate.h, QuantizeGrid.h, WarpTimeManager insertMarker / moveMarker, TransportControl performRecord and timer, Edit's undo timer; in Main.cpp the callers of Grid to Audio, Strip Silence, transients, Groove::fitToSignature.

## Files read (every line)
| file | lines | what it is for |
|---|---|---|
| Arrange.h | 6906 | view, selection, ruler, headers, clips, lanes, playhead, drops, global lanes |
| Comping.h | 277 | takes into one comp |
| Warp.h | 771 | tempo / key analysis, follow, warp to grid, stretch markers, 6/8 feel |
| Groove.h | 333 | swing and grooves |
| AudioQuantize.h | 440 | the Audio Quantize window |
| AudioEditor.h | 724 | the audio editor |
| BatchFades.h | 274 | fades for the selection |
| GridToAudio.h | 830 | the project's grid onto a recording |
| Tools.h | 688 | chains, snapshots, bars, transients, strip silence, quantize, merge |
| Common.h | 2033 | palette, look and feel, pulse, settings, split hold, solo / record safe |
| TopBar.h | 1595 | transport, display, play-from rules, record and pre-roll |

## Known before? (searched by subject in the reports of 24 and 26 December, round 2 and the done files; not read in full)
None of the thirteen was found there as such. Related: c3-1 to jobs-5 (tempo, not markers), c3-3 to code-4 and main-13, c3-4 to midi-6 / 7 and arrange-11, c3-5 to arrange-19, c3-6 to control-2, c3-7 to control-19, c3-9 to arrange-43 and main-19, c3-11 to design-9.
Not reached in the app: recording (no input device), Mac-only parts (glass, trackpad pinch, ARA).
