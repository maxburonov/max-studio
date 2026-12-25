# Done: midi (branch fix-midi)
Checked: syntax check of Main.cpp and of the engine units; tests/chordplay_test.cpp (all pass); a small program for the new chord names. Nothing was run in the app.

number | state | what was changed | by hand
--- | --- | --- | ---
1 | other fixer (arrange) | - | -
2 | fixed | TUNE / FINE are rounded when the knob is moved; a sound tuned before keeps its value | drag TUNE to +5: exactly five semitones
3 | fixed | Piano roll counts from the loop's start; notes outside the loop are outlines | trim a MIDI clip on the left, Loop on, open it: notes under the arrange's notes
4 | fixed | Later passes drawn at 35 %, a click edits the source note; ghost notes repeat too | 1-bar loop over 8 bars, open at bar 5
5 | fixed | Cmd+C / X / V work on the notes; playhead outside the clip: pasted at the clip's start | select four notes, Cmd+X: the clip stays
6 | fixed | Bars of the time signature in piano roll, audio editor, audio quantize preview, chord lane | 6/8 song: bar 9 is bar 9 everywhere
7 | fixed | 1/8 is an eighth note in 6/8: piano roll, audio quantize, Inspector Quantize, warp / quantize to grid, arpeggiator; four values added to the engine's quantise list. TopBar's setGrid / gridName are left: the arrange fixer keeps the grid as a note value and converts where it snaps (arrange-11) | 6/8, grid 1/8: one line per beat
8 | fixed | Collect Media copies the samplers' files; missing ones are reported and named in the window; a moved project finds them in its Audio folder | sample from the T9 drive, Collect Media, open without the drive
9 | fixed | 4 px before a drag starts; the distance is snapped, not the place; an end goes to the nearest line | click a played note with a shaky hand
10 | done in fix-session (session-21) | read there: armed tracks are remembered. Not written twice | arm A, click B, back to A
11 | done in fix-session (session-21) | read there: the keyboard follows after the recording | select another instrument while recording
12 | fixed | Export and Glue count Quantize and swing; controllers are exported; muted notes are not | Quantize 1/16 + swing + pedal, export, import again
13 | fixed | Side panel: "Clip quantize 1/16 is on" with "Make it real" | Inspector Quantize on, open the piano roll
14 | fixed | Follows only with Follow on, inside the clip, not in a drag, not after a scroll until the next start | play bar 5, open a clip in bar 40
15 | fixed | A deleted clip leaves the piano roll; the title follows a rename | delete the clip while it is open
16 | fixed | Shift+Cmd lasso adds | two lassos
17 | fixed | Warped, stretched clips are drawn under their markers | 100 BPM loop in a 120 BPM song, Warp on
18 | fixed | Looped audio clip drawn round by round; markers only in the first round | loop an audio clip, open it
19 | fixed | The audio editor redraws after Undo or a change elsewhere | move a marker, Cmd+Z
20 | fixed | Detect chords replaces only the clips' range, does nothing when nothing is found, keeps a key that is set and says what it heard | type verse chords, detect the chorus
21 | fixed | aug, dim7, m7b5, 6, m6, add9, 9, m9, 7sus4, 5 can be typed and are played; an unknown ending is refused. The detector keeps its eight | type Cdim7, then C13
22 | fixed, needs the Mac | The Chord Pads window has a MIDI input of its own ("Max Chord Pads", on while the window is open), so it is recorded like a keyboard; without it the notes go straight to the track as before | open Chord Pads, R on an instrument, record, play pads
23 | fixed | New MIDI clips get the chosen swing, in the same undo step. A song where some clips are straight already is left as it sounds until the swing is chosen again | choose MPC 58 %, draw a clip
24 | fixed | Controllers are imported (not program / bank: they would switch his instrument); several parts: "One track per part" / "All on one track" (then without controllers) | drop a multi-track MIDI file
25 | fixed | A split, trimmed or copied player clip is written only inside itself; notes changed by hand end the following, said in the status line | split a Bass player, delete the verse part, change a chord
26 | fixed | One-shot ignores Loop, the chip is dimmed | One-shot + Loop, one key
27 | fixed | Sync finds the tempo in the audio (background), shows it, stays dark when there is none | load Loop_120_Am.wav, Sync
28 | fixed | Sustain pedal and pitch wheel (+-2 st) in samplers made from now on; older ones as they were | new Max Sampler, pedal
29 | fixed | Hits searched on a thread, Apply waits for them and does not read the files again; drums to MIDI in the background. Max AI's own drums step still waits for the answer | Audio Quantize with 20 vocals, move "Hits found"
30 | fixed | The picks are in the undo step, the window follows Undo | next sound, Cmd+Z
31 | fixed | The lists do not take the keyboard | choose 1/8, press Up
32 | fixed | The sampler window follows every change of its state | turn a knob, Cmd+Z
33 | fixed | Only a right-click switches a layer off; "(from name)" only when it is; octaves by the middle C setting; flats in names; what could not be loaded, is left out or is cut is said | drop a PDF, then six sounds
34 | fixed | Chords cannot overlap | double-click before a chord in the same bar
35 | fixed | Slash bass is played; both items only on an instrument track | C/E, Bass line to MIDI
36 | fixed | Up / Down go to the next scale note with Snap to scale on | lock on, press Up
37 | fixed | Real match of an own sound (or none shown); Pick all again is one undo step and silent; closing stops the worker | drop a sound on a row
38 | fixed | The range wish is kept | tick it, Apply without a range, open again with one
39 | fixed | Octave name follows the middle C setting; Sustain holds keys | Sustain on, click a key
40 | fixed | Groove is read from the clip as it plays, by the tempo map | trim a drum clip, read its groove
41 | fixed | Repaints when the picture is loaded | open a long file
42 | fixed | Dragged notes are looked up once per move (not measured in the app) | move 2000 notes
43 | fixed | The lane under the notes shows and edits pedal, mod wheel, pitch bend, pressure and other CCs (click its name) | record a pedal, choose Sustain, right-drag over it
44 | fixed, needs a keyboard | Settings > Recording > MIDI: Merge / New take / Replace; takes in Piano Roll > Notes > Takes | New take, cycle, record three passes
45 | fixed | Mute, numbers (double-click a note), legato, length = grid, lengths to grid, humanize, one pitch (Cmd / Shift + click on a key), pinch, ruler drag, right-click menu (right-drag and Ctrl+click still delete); grid, snap, strength, swing are kept | right-click a note
46 | fixed | Audio editor: drag a part, cut it out, gain, fades, zoom, neighbours of the track shown, follows the playhead. Sampler: Play button, slices at the hits, typed values (double-click the number or right-click) | drag over a click in a word, Delete

## For the merge
- arrange-11: `ArrangeView::gridBeats` stays a note value (4 = a bar). `Tools::quantizeAudio (c, double, ...)` and `Warp::warpToGrid (c, double, ...)` now take that note value and convert it; do not hand them converted beats.
- Project.h `missingMedia()`: take the session branch's line (it looks at the samplers too). `eachSamplerFile` and `relinkSamplerMedia` are still needed.
- PianoRoll.h `keyPressed`: keep the cut / copy / paste block and the commands branch's `Q` line.
- MaxSampler.h: the new code calls `beginNewTransaction` itself; with the plugins branch it should be `MaxUndo::begin`.
