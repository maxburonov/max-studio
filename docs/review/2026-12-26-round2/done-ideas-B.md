# Six small features (ideas-B 1, 6, 2, 8, 5 and ideas-C 39), branch idB, from 0.1.184
One commit each, in this order; every one of the six passes the syntax check by itself, on top of those before it. No new window or colour, so no mockup: menu entries, status lines and the existing kinds of question.
**How it was tested:** the whole app compiled with these sources (Linux, -O0, no sound device, 44.1 kHz) and driven by a test inside it: the real commands, the real question boxes "pressed", renders by the app's own stem render, the project compared before and after Undo (all six: one undo step, the same state after it).

| # | What | Where | Try it in one line |
|---|---|---|---|
| 1 | Song folder | src/SongFolder.h, dropSongFolder in Arrange.h | Drop the song's folder on the arrange |
| 2 | Duck Under the Kick | src/KickDuck.h | Select bass and pad, right-click a header > Plug-ins and routing > Duck Under the Kick (also Track menu, Action List) |
| 3 | Repeat to Fill | src/RepeatFill.h | Select a loop inside a section, right-click > Repeat to Fill (also Edit > Clip, Action List) |
| 4 | Progression in one line | src/ChordTrack.h | Double-click the chord lane, type G#m E B F#, press Repeat to Fill |
| 5 | Layered kick | src/ChannelRack.h, MaxAISong.h, maxdsp SongRead | Step Rack, right-click the kick > Make a Layered Kick |
| 6 | Bounce a folder | bounceInPlace in Main.cpp | Right-click a folder's header > Bounce in place |

## 1. A song folder
- Every audio file and every MIDI part on its own new track at the end, named after its file, all from 0. Files of the folder itself and of its "Stems" (also "Stem", "Audio") and "MIDI" folders. An unpacked archive (a folder in a folder) is opened. Mac "._" files are passed over, an mp3 beside the same wav too. More than 64 files: refused, use the Browser.
- Tempo: the MIDI files' first one; a name that says "127 BPM" goes before a MIDI file's 120 (the value many programs write when they know none). A bare "127" does not count.
- An empty project: no question, the tempo is set. With a song in it: one question, "Mute the old tracks?" (Mute Them / Leave Them / Cancel). **When the tempos differ the answer decides that too, and the question says so:** muted = the project goes to the folder's tempo, left = it stays. Several tempos in the project: never changed.
- A file beside a "Stems" folder (the whole mix) comes along muted, or everything would play twice.
- MIDI tracks: the status line says "no instrument". Copying the audio follows the existing setting: 5 files outside before the save, 0 after, 5 in Audio.
- The Startup window takes a folder the same way (its MIDI files were left out before).

## 2. Duck Under the Kick
- Max Compressor after the track's effects, key = the kick. FET, 4:1, Amount 50 %, no make-up, no high-pass on the key. The kick is found by its name, else by its icon; none or several: a menu. A track that ducks under it already is left alone; one that ducks under another kick is turned to this one. Left out and named: a folder or track the kick plays into, a frozen track.
- Measured, 124 BPM, a mono kick file with a peak of -6 dBFS: deepest -5.7 dB, -0.5 dB left when the next kick comes; Amount 40 % = -3.1 dB, 60 % = -8.3 dB. Colour on a 1 kHz tone: 2nd harmonic -52 dB. A louder kick ducks deeper: Amount is the one knob.
- The release (about 180 ms) belongs to the compressor's character and does not follow the tempo.

## 3. Repeat to Fill
- The selection counts as one block, as long as Cmd+D takes it (whole bars). Up to the end of the section, without one to the end of the cycle. The last copies are cut there; a track stops before a clip that is there already and is named. Pattern clips stay with their pattern.
- 26 clips over 96 bars: 598 copies, 0 overlaps, 28 ms. A tempo change on the way: no overlap (an audio clip that does not follow the tempo is cut to its new room).

## 4. A progression in one line
- "G#m E B F#" one a bar; "G#m / E" (with spaces) or "Am F | C G" share a bar; C/E is still a chord over a bass note; "C maj7" is still one name. From the bar that was clicked; what stood there is replaced, the players follow in the same undo step.
- A wrong name, or more chords in a bar than beats: nothing is written, the box comes back with the line and says which.
- Changed on the way: a typed G#m stays G#m (it was rewritten to Abm), also for one chord.

## 5. A layered kick
- Sub + punch + click from three of the library's kicks, in the song's key (asked when there is none; the sub on the key's root or its fifth). Made in the background; again on the same channel = other three files. Cmd+Z = the old sample. The channel is called "Kick" unless he gave it a name himself.
- **Found and fixed in the DSP that Max AI uses too:** a sub that slides came out up to 67 cents off its note. tunedKick (maxdsp) measures what comes out and corrects it.

Measured with his 137 kicks on the server, 12 keys x 6 choices = 72 kicks (124 BPM, peak 0 dBFS):

| | median | worst |
|---|---|---|
| Off the note, before / now | 5 / 1 cent | 67 / 3 cents |
| Sub 28-95 Hz, first 250 ms | -6.0 dB | -8.9 dB (his library's median: -9.5) |
| Punch 95-260 Hz, first 60 ms | -9.4 dB | -12.8 dB (library: -10.8) |
| Click 2-9 kHz, first 20 ms | -22.1 dB | -25.9 dB (library: -28.5) |
| Phase of sub against punch (60-170 Hz, 1 = in step), before / after aligning | 0.02 / 0.16 | -0.27 / 0.01 |

So the layers never work against each other, and none came out thinner in the sub than the library's median. In the app: file peak -0.9 dBFS, 0.62 s, 1 to 3 cents off. maxdsp: all 162 tests pass, one of them new.

## 6. Bounce in Place for a folder
- The sum of its tracks (muted ones stay out) with the folder's effects, fader and pan by the existing settings, on one track right after it. The folder is muted, kept or deleted as "The original" says. Its own sends go to the new track; a send in front of the fader as in app5-6.
- Sends of the tracks INSIDE to buses outside cannot go along: the status line names them ("silent now: ...").
- "Is deleted", but something outside listens to a track in it (the bass that ducks under the kick): it is muted instead, and that is said.

The whole mix before against after (residual; what is left is the usual 5 ms fade at the new clip's end, checked on a plain track's bounce, which gives -68.0 dB):

| Case | dB |
|---|---|
| Compressor, fader -3 dB, pan: all in the file | -72.9 |
| The same, effects and fader on the new track | -72.9 |
| Starts at 2 s, keyed by a vocal outside, a bass outside keyed by the kick inside | -66.7 |
| Send before / after the folder's fader (-10 dB) | -72.3 / -75.3 |
| In another bus with a compressor / in a plain folder at -6 dB | -74.0 / -67.1 |
| A plain folder at -5 dB | -74.0 |
| Deleted / not deleted because of a listener | -68.0 / -66.3 |

Not the same by its nature (-24 dB): fader in the file, effects on the new track - they then come after the fader. Bouncing a track does the same.

## Not tested
- The Mac: the drop out of the Finder, the look of the question boxes, a build with Apple's compiler.
- By ear: the depth and the feel of the ducking, the kicks.
- Playing live (no sound device here): the numbers are from renders.
- Third-party plug-ins and Melodyne clips in Repeat to Fill and in a folder's bounce; instruments, frozen tracks and automation of the folder in a bounce.
- A folder in a plain folder whose level is not 0 dB while the faders inside are not at 0 dB either: the level can differ a little (the app adds up fader positions, not dB).
- MIDI files in another time signature than the project: the notes land on their beats, the signature is not taken over and not mentioned.
