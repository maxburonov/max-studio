# Test of 2026-12-26 - theme "midi" (0.1.177)
Read line by line: PianoRoll, ChordTrack, ChordPad, ChordPlay, ChordAI, MaxSampler, DrumKit, Groove, GridToAudio, MidiImport, AudioToMidi, AudioEditor, AudioQuantize; in Main.cpp / Project.h / Arrange.h / TopBar.h only the MIDI parts
(recording and arming, quantize, export, import, track creation, groove menu). Method: code reading, nothing was run in the app. Two small programs in /tmp/midi: `chord.cpp` (the real ChordAI::parseChord) and `sort.cpp` (a MODEL of the note search, not the app).

# Part 1 - findings

### midi-1 [HIGH] [CONFIRMED] Arrange.h:1856-1876 (same code: ChannelStrip.h:2344-2375, ControlSurface.h:305-320, TrackManager.h:254-266) - R on an instrument track that is not selected takes the audio input away from the vocal track
- Steps: a vocal track has the microphone input; instrument track A is selected; press R in the header of instrument track B.
- Why: the MIDI inputs target only the selected instrument (Project::routeMidiTo), so B has no input: `hasInput == false`. Then the first wave device gets `in->setTarget (at->itemID, true, ...)`; `true` = move, and InputDeviceInstance::setTarget removes
  every other target first. `recB.onClick` does not select the track. Result: B is armed for AUDIO, the keys do not record on it, and the vocal track has lost its input.
- Fix: in all four places, before the wave search: `if (! hasInput && TrackHelpers::isInstrumentTrack (*at)) { project.routeMidiTo (at); }` and look at hasInput again; the wave branch only for `! isInstrumentTrack`.
  (ControlSurface / TrackManager have no Project: give them a static hook for routeMidiTo.) For audio tracks do not move an input that already has a target (`in->getTargets().isEmpty()` first).

### midi-2 [HIGH] [CONFIRMED] MaxSampler.h:495-496, 526-532, 741 - the sampler's TUNE knob shows whole semitones but plays fractions: the sound is up to 50 cents out of tune
- Steps: drag TUNE until it says "+5 st"; play against the song.
- Why: the drag gives `dragStart - dy / 200 * 48` = 0.24 st per pixel, setKnob rounds only `motionRate`, the text is `roundToInt (v) + " st"`, the engine uses `semis = L.tune + ...` as it is. "+5 st" can be 4.5 to 5.5. FINE has the same (0.5 ct at most, not heard).
- Fix: in setKnob: `if (k.prop == "motionRate" || k.prop == "tune" || k.prop == "fine") v = (float) roundToInt (v);`. For old projects also round in settings(): `L.tune = std::round (...)` - only if he agrees, it changes how they sound.

### midi-3 [HIGH] [CONFIRMED] PianoRoll.h:574-582, 613-619 - a looped MIDI clip whose loop does not start at beat 0 of its content is drawn and edited in the wrong place
- Steps: trim one bar off the left of a MIDI clip, switch Loop on in the Inspector, open the piano roll.
- Why: Inspector.h:325-338 sets the loop range from the old offset (loop start = 4 beats) and the offset to 0. The engine plays a note at `start - loopStart` (createLoopRangeDefinesAllRepetitionsSequence), the arrange draws `b - ls`. The piano roll uses only getTimeOfContentBeat (0),
  without the loop start: every note stands one bar too late, and a drawn note is stored one bar before the place where it was clicked, outside the loop: silent.
- Fix: `contentToEditOffset()`: subtract `clip->isLooping() ? clip->getLoopStartBeats().inBeats() : 0.0`. toContent must then clamp to the loop start. Also draw the later passes greyed (see midi-4) and shade the notes outside the loop.

### midi-4 [MEDIUM] [CONFIRMED] PianoRoll.h:1044-1083, 1012-1042 - of a looped clip only the first pass is shown, the rest of the clip looks empty
- Steps: a 1-bar clip looped over 8 bars; open it at bar 5: no notes, although they play. The ghost notes of looped clips have the same (and ignore the loop start).
- Fix: in paintNotes / paintGhosts repeat as Arrange.h:2380-2400 (`eachNote`) does, the repeats at 35 % and not editable. A click on a repeat: edit the source note.

### midi-5 [HIGH] [CONFIRMED] PianoRoll.h:460-535 - Cmd+X / Cmd+C / Cmd+V in the piano roll work on the CLIP, not on the notes: Cmd+X removes the whole clip
- Steps: double-click a MIDI clip, select four notes, Cmd+X (or Cmd+C, move the playhead, Cmd+V).
- Why: keyPressed has no 'X', 'C', 'V' and returns false; the key goes on to the main window's key mappings: cutSelection() cuts the selected clip (Main.cpp:12298), copy / paste put a second clip at the playhead. The status line is the only hint.
- Fix: in keyPressed, before `return false`: Cmd+C / X: keep {pitch, start - earliest start, length, velocity} of `selected` in a static vector (X: also delete, transaction "Cut notes"); Cmd+V: transaction "Paste notes", add at `toContent (playhead beat)`, select them.
  Always `return true` for the three, also with nothing selected.

### midi-6 [HIGH] [CONFIRMED] PianoRoll.h:589-597, 902-903, 957-965; AudioEditor.h:99-110; ChordTrack.h:586; AudioQuantize.h:24, 317 - every editor counts a bar as 4 beats: wrong bar numbers, bar lines and "Bar" grid in 3/4, 6/8, 12/8
- Steps: time signature 6/8 or 3/4, open a MIDI clip in bar 9.
- Why: `b % 4 == 0`, `b / 4 + 1`, `fmod (b, 4.0)`, "Bar" = 4.0. The engine's beat is the signature's note (an eighth in 6/8), so a 6/8 bar is 6 beats: the piano roll's bar 9 is not the arrange's bar 9, quantize to "Bar" pulls notes to every 4th eighth.
  ChordLane gives a new chord `4 - fmod (beat, 4)`. The arrange itself is right (paintArrangeGrid, Tools::barAt).
- Fix: one helper: for the lines and numbers `ts.toBarsAndBeats (ts.toTime (beat))` (bar when the whole beat is 0), in snap / quantize for "Bar" `Tools::barAt (ts, time)` (start or end, the nearer), in ChordLane `Tools::barAt (...).end - beat`.

### midi-7 [MEDIUM] [CONFIRMED] PianoRoll.h:589-597; AudioQuantize.h:24, 48; Inspector.h:303-305; TopBar.h:601-605 - in 6/8 the grid "1/8" is a sixteenth
- Steps: 6/8 song, piano roll grid "1/8" (or Audio Quantize 1/8, or the Inspector's Quantize 1/8).
- Why: "1/8" = 0.5 ENGINE beats, and the engine beat is an eighth there (lengthOfOneBeatDependsOnTimeSignature is true, not overridden). Everything is one step finer than its name; "1/8T" too. The groove was corrected for this on 24 December (Groove::notesPerBeat), the quantize not.
- Fix: gridBeats() * den / 4 with the signature at the clip, in the three gridBeats functions and in setGrid / gridName; the Inspector's engine names chosen by the same factor. Do it in one build, the names and values must change together.

### midi-8 [HIGH] [CONFIRMED] Main.cpp:6020-6066, Project.h:425-437 - "Collect Media" leaves the samples of Max Sampler and the Drum Kit outside the project, and a missing sample is never reported
- Steps: load a sound from the T9 drive into Max Sampler, Collect Media, open the project without the drive (or on another Mac).
- Why: both walk only WaveAudioClips. Max Sampler keeps absolute paths in `l0_file` ... `l3_file`, the engine's sampler in SOUND/source. loadLayer sets an empty sound when the file is gone; the window then says "Drop a sound here", as if nothing had been loaded. The track is silent without a word.
- Fix: in collectMedia after the clips: for every plug-in of te::getAllPlugins: MaxSamplerPlugin - copyIn (File (file)) and state.setProperty (key (i, "file"), dest) (keep root / trim: not through setSoundFile); SamplerPlugin - setSoundMedia (i, dest). In missingMedia() the same files.
  In MaxSamplerEditor::paint: path not empty and sound null -> "Missing: <file name>".

### midi-9 [MEDIUM] [CONFIRMED] PianoRoll.h:347-389 - a click on a played (off-grid) note moves it onto the grid when the mouse trembles by one pixel
- Steps: a recorded part, Snap on; click a note to select it, the hand moves 1 px.
- Why: mouseDrag has no threshold: `snap (fromContent (anchorOrig) + rawDelta, false)` snaps the POSITION, not the distance: up to half a grid step. On the right edge it is worse: `snap (end + dx, true)` floors, so 1 px to the left shortens a note that ends on the grid by a whole step.
- Fix: first line of the move / resize cases: `if (! drag.started && e.getDistanceFromDragStart() < 4) return; drag.started = true;`. Move by a snapped distance: `delta = snapOn ? std::round (rawDelta / gb) * gb : rawDelta` (relative, the feel stays; Cmd-less absolute snap can be a choice later).
  Resize: round instead of floor.

### midi-10 [MEDIUM] [CONFIRMED] Project.h:1007-1041, Arrange.h:1264, 4607 - selecting another instrument track silently disarms the armed one
- Steps: arm instrument track A (R lit), click instrument track B to look at it, click back on A, press Record.
- Why: routeMidiTo -> setTarget (move = true) removes A's INPUTDEVICEDESTINATION, the `armed` flag lives in it (recordEnabled default false). Back on A a new destination, not armed. Nothing is recorded; when nothing else is armed the engine says so, when a vocal is armed too, nobody does.
- Fix: in routeMidiTo keep the armed state per track: before setTarget remember the old targets with isRecordingEnabled in a std::set<EditItemID>, after it `if (armedMidi.count (t->itemID)) instance->setRecordingEnabled (t->itemID, true);`.
  Better: while an instrument is armed the keyboard stays on it (as a professional expects), and recording arms the selected instrument by itself.

### midi-11 [MEDIUM] [CONFIRMED] Project.h:1007-1041 - selecting another instrument while MIDI is being recorded leaves the keyboard on the wrong track afterwards
- Why: `midiTarget = t->itemID` is set first; setTarget then fails ("Can't change tracks whilst recording is active", the result is thrown away). After the stop selectTrack sees `midiTarget == at->itemID` and does nothing: B is selected, the keys play A, until a third track was selected. `changed = true` also asks for a graph rebuild while recording.
- Fix: `if (instance->isRecording()) return;` in a loop over the MIDI inputs before midiTarget is set, and call routeMidiTo (selectedAudioTrack()) when the recording has ended. `if (res) changed = true;`.

### midi-12 [MEDIUM] [CONFIRMED] Main.cpp:5673-5746 - Export MIDI writes the raw notes: the clip's Quantize and the swing are missing, and so are the pedal, mod wheel and pitch bend
- Steps: Inspector Quantize 1/16 on a played clip, MPC swing 58 %, sustain pedal; File > Export MIDI; open it elsewhere: unquantized, straight, no pedal.
- Why: `n->getStartBeat() + offset`. The engine plays getPlaybackBeats (Quantisation, groove) and the controller list; neither is read. glueMidi has the controllers, so the pattern is there (it drops Quantize and groove too: the glued clip has neither).
- Fix: for every note `mc->getQuantisation().roundBeatToNearest (start + content)`, then the groove template's beatsTimeToGroovyTime with the clip's strength; write getControllerEvents() of the same sequence as CC / pitch wheel / pressure, limited to the clip. In glueMidi: copy quantisation and groove when all clips agree, else write the played places.

### midi-13 [GAP] [CONFIRMED] PianoRoll.h:613, 1044 - the piano roll does not show what plays when Quantize or a groove is on
- Notes stand where they were played, they sound on the grid. He moves a note by ear and it does not move, because Quantize pulls it back.
- Fix: draw at the played place and the original as a thin outline, or a line in the side panel "Clip quantize 1/16 is on" with "Make it real" (writes the places into the notes and sets Quantize to off).

### midi-14 [MEDIUM] [CONFIRMED] PianoRoll.h:1139-1160 - while playing the piano roll always jumps to the playhead, "Follow the playhead" off does not help
- Steps: the song plays in bar 5, open a clip in bar 40 (or scroll ahead): the view goes to bar 5 within 33 ms. Also in the middle of a note drag.
- Why: timerCallback sets startBeat whenever the playhead is outside the view; no Prefs "view.follow", no check of the clip range or of a drag.
- Fix: `if (Prefs::flag ("view.follow") && drag.mode == DragMode::none && pb >= clipStartBeat() && pb < clipEndBeat() && ...)`; stop following after a wheel scroll until the next start.

### midi-15 [MEDIUM] [CONFIRMED] PianoRoll.h:99-121, 1139 - after the clip (or its track) is deleted the piano roll keeps editing it: the work is lost
- Why: `clip` is a reference-counted pointer; nothing calls setClip (nullptr) (only a project change and openPianoRoll do). getTrack() is null then, the notes are still drawn, new notes go into a clip that is in no track. The Audio Editor has the check in its timer, the piano roll not.
- Fix: start of timerCallback: `if (clip != nullptr && clip->getTrack() == nullptr) { setClip (nullptr); return; }`. In the same place refresh the title when the clip or track was renamed.

### midi-16 [MEDIUM] [CONFIRMED] PianoRoll.h:245-250, 337-345 - Shift+Cmd lasso ("Lasso, add to the selection") replaces the selection
- Why: mouseDown keeps `selected` with Shift, the first mouseDrag does `selected = sel`.
- Fix: keep `lassoBase = selected` at mouseDown (after the clear); in the drag `sel = lassoBase; ... sel.addIfNotAlreadyThere (n->state)`.

### midi-17 [MEDIUM] [CONFIRMED] AudioEditor.h:172-179 - warped clips that follow the tempo (or are stretched) are drawn in the wrong place under their markers
- Why: markerX divides by the rate: `warpTime / fileRate - offset` (corrected on 24 December); the waveform parts still use `cs + warpTime - off` without `/ speed`. With a 100 BPM loop in a 120 BPM song the wave is 20 % too long and the markers do not stand on their hits.
- Fix: `cs + ms[i]->warpTime.inSeconds() / speed - off` for both ends.

### midi-18 [MEDIUM] [CONFIRMED] AudioEditor.h:156-179, 359-373 - a looped audio clip shows one long stretch of the file instead of the loop
- Why: no isLooping() in the file: `drawPart (off * speed, (off + length) * speed)`. After the file's end the clip is empty, inside it the wrong audio is shown; the transients and the double-click markers follow the wrong picture.
- Fix: for a looped clip draw rounds as Chords::prepare does (loop start, loop length, `fmod (offset, ll)`), the transients likewise; no markers in the repeats.

### midi-19 [MEDIUM] [CONFIRMED] AudioEditor.h:440-460 - Undo, or a change made in the arrange, is not shown in the audio editor
- Why: no ValueTree listener; the timer repaints only while playing. After Cmd+Z of a marker move the marker stays drawn at the moved place until the mouse passes a marker. The playhead moved by a click in the arrange stays too.
- Fix: in the timer a key as ChordLane has: `UI::treeHash (clip->state) + gain / position + transport position`; repaint when it changed.

### midi-20 [MEDIUM] [CONFIRMED] ChordTrack.h:233-249, Main.cpp:12605-12645 - "Detect chords" on one clip deletes every chord of the song, and overwrites the project key
- Steps: type the verse chords by hand, select the 8 bars of the chorus, Detect chords: the verse chords are gone. With no result ("0 chords found") the track is emptied too.
- Why: apply() starts with clear (edit), whatever the clips cover, and sets `maxKey` whenever a key was found (it always is), also over a key chosen by hand.
- Fix: give apply the range [first clip start, last clip end] in beats and remove only the chords in it (as midiToChordTrack does); `if (a.chords.empty()) return 0;` before the clear; the key only when the edit has no "maxKey" - else say "the audio sounds like Am" in the status line.

### midi-21 [MEDIUM] [CONFIRMED] ChordAI.h:89-92, ChordTrack.h:577-585 - typed chords are changed into other chords without a word
- Measured with the real parseChord: Caug -> C, Cdim7 -> C, Cm7b5 -> Cm, C6 -> C, Cadd9 -> C, C9 -> C, C7sus4 -> C, Cm9 -> Cm, E5 -> E, "Bad" -> B. A diminished chord becomes MAJOR and the players play it. The Chord Pads do have dim7, m7b5, 6, add9, 9.
- Fix: add the qualities aug, dim7, m7b5, 6, m6, add9, 9, m9, 7sus4, 5 to a list for names and players; keep the eight for the detector (loop only over the first 8 there, so its results do not change). An unknown ending: return false from the lane, so the existing "is not a chord name" window comes.

### midi-22 [MEDIUM] [CONFIRMED] ChordPad.h:13, 85-94 - what is played on the Chord Pads window cannot be recorded
- Why: the header says "it records the same way", but send() uses AudioTrack::injectLiveMidiMessage, which only feeds the track's LiveMidiInjectingNode. Recording reads MidiInputDevice. With the track armed and recording, no clip appears.
- Fix: a virtual MIDI input "Max Chord Pads" (DeviceManager::createVirtualMidiDevice), routed by routeMidiTo as the physical ones (add the virtual type to the test there), and send() calls its handleIncomingMidiMessage.
  Small step until then: while recording collect the notes with their times and put them into a clip at the stop.

### midi-23 [MEDIUM] [CONFIRMED] Groove.h:114-133 - the chosen swing does not reach clips made afterwards
- Steps: MPC 16 Swing 58 %, then record or draw a new MIDI clip, or drop a MIDI file: it plays straight, the LCD still shows "16".
- Why: applyToClips runs only in Groove::set; nothing calls it for a new clip.
- Fix: call `if (Groove::current (e).isNotEmpty()) Groove::applyToClips (e)` where the arrange hears that clips were added (coalesced, with the undo manager's transaction left alone), at least after a recording, insertMIDIClip in the lane, dropMidi, paste.

### midi-24 [MEDIUM] [CONFIRMED] MidiImport.h:41-65, Arrange.h:5577-5602 - a MIDI file loses its pedal, mod wheel and pitch bend, and a multi-track file becomes one clip on one instrument
- Why: only note-ons are read; all tracks and channels go into one vector (channel 10 drums play the piano). The status line speaks of notes and bars only.
- Fix: controllers: `addControllerEvent` for CC, pitch wheel, channel pressure and program at the same beats. In dropMidi: more than one track with notes -> ask "One track per part / all on one", one part per new instrument track, named from the track name (meta 3).

### midi-25 [MEDIUM] [CONFIRMED] ChordTrack.h:333-359 - a chord player's clip that was split, copied or edited is rewritten over the whole song: doubled notes
- Steps: add a Bass player, split its clip and delete the verse part (or copy it), then change one chord.
- Why: the parts keep `maxChordPlayer`; refreshAll calls write() for each, and write sets the clip to `ch.front()..ch.back()`. Two parts = two full clips on top of each other, every note twice; the deleted verse plays again; notes changed by hand are gone.
- Fix: write only inside the clip's present range (`from / to` = the clip's own start / end, pattern phase from the first chord); extend it only when the clip covered the old chord range completely. An edit of the notes in the piano roll takes `maxChordPlayer` off (say so in the status line).

### midi-26 [MEDIUM] [CONFIRMED] MaxSampler.h:135-139, 199-200 - One-shot with Loop on never stops
- Why: noteOff is ignored in oneShot, the loop wraps for ever. Played from the keyboard with the transport stopped it sounds until play / stop or the power button; every key adds another one.
- Fix: in render: `L.loop && st.mode != slice && st.mode != oneShot` (both directions), and the Loop chip dimmed in One-shot.

### midi-27 [MEDIUM] [CONFIRMED] MaxSampler.h:79-89, 157, 708 - "Sync to tempo" lights up and does nothing when the file name has no "bpm"
- Why: fileBpm comes only from "120bpm" / "120 bpm" in the name. "Loop_120_Am.wav" gives 0, then `L.sync && L.fileBpm > 0` is false. The chip is lit all the same.
- Fix: fall back to Warp::analyse in the background and keep it as `l0_bpm`; without a tempo the chip says "Sync: no tempo" and does not light. Its text should show the tempo it found.

### midi-28 [GAP] [CONFIRMED] MaxSampler.h:347-353 - Max Sampler ignores the pitch wheel, the sustain pedal and the mod wheel
- Only note on / off are read. On a Komplete Kontrol the wheel and pedal do nothing.
- Fix: isSustainPedalOn / Off: hold the note-offs until the pedal is up; pitch wheel +-2 st added to `semis`.

### midi-29 [MEDIUM] [CONFIRMED] AudioQuantize.h:113, 152, 288-302; Main.cpp:11449-11459 - the hits are searched on the interface thread: the window stands still
- Why: the constructor and every pause of the "Hits found" slider call Tools::clipTransients for ALL selected clips, which reads each clip's whole audio. "Audio to MIDI: drums" reads and filters the clip there too (the melody mode is on a background thread). Not measured; with 20 vocals of 4 minutes it is 80 minutes of audio per slider pause.
- Fix: findHits through Tools::background() with a generation counter (as DrumKit), "listening..." in the header, Apply disabled until it is done; audioToMidi (1) through runInBackground.

### midi-30 [MEDIUM] [CONFIRMED] DrumKit.h:139-142, 366-375 - Undo in the Drum Kit gives the sound back but not the window
- Why: put() writes with the undo manager, save() writes "maxKit" with nullptr, and the window has no listener: after Cmd+Z the old sample plays, the row still shows the new file's name, "3 / 10" and its match; prev / next go on from the wrong place.
- Fix: save() with `s.getUndoManager()`, and a ValueTree listener in Editor that reloads `sounds = load (plugin)` and calls refreshRows() (async).

### midi-31 [MEDIUM] [CONFIRMED] PianoRoll.h:74-90 - after the grid or chord list was used, the arrow keys change the list instead of the notes
- Why: a ComboBox takes the keyboard focus on a click, and its keyPressed eats up / down / left / right. Select notes, choose 1/8, press Up: the grid becomes 1/4, the notes stay.
- Fix: `gridBox.setWantsKeyboardFocus (false); chordBox.setWantsKeyboardFocus (false);` in the constructor (JUCE sets it again only when the editable state changes).

### midi-32 [LOW] [CONFIRMED] MaxSampler.h:803 - the sampler window does not follow Undo (Cmd+Z), automation or a change made elsewhere
- The timer repaints the waveform only, and only while a voice sounds. Fix: remember UI::treeHash (plugin.state) in the timer, repaint all when it changed.

### midi-33 [LOW] [CONFIRMED] MaxSampler.h:697, 672, 793, 759 - small untruths of the sampler window
- A click on the layer that is already selected switches it OFF (silence, no tooltip): only right-click should. "(from name)" stands behind "Root C3" for "Kick 01.wav" (it asks only for any digit in the name). The root menu names octaves with middle C = C3, the chip with the setting "middle C".
  A file that cannot be read (or a PDF) is accepted by the drop and nothing is said; more sounds than free layers are dropped silently; files over 2 minutes are cut silently. "Bb2" / "Eb3" in a name are not read as a root.

### midi-34 [LOW] [CONFIRMED] ChordTrack.h:513-532, 586 - chords can overlap
- Double-click before a chord in the same bar adds one up to the bar's end, over the next; dragging a chord's end quickly over a gap runs over the next one (its start follows only when the two touched). Both chords then sound in the players.
- Fix: new chord: end = jmin (bar end, start of nextOf). Drag: when the edge passes the next chord's start, move that start too, not only on equality.

### midi-35 [LOW] [CONFIRMED] ChordTrack.h:76 - "Bass line to MIDI clip" plays the root of a slash chord, not the bass note
- `36 + notes[0]`; Chords::bassOf exists. C/E gives C. Fix: `36 + bassOf (name)`. Both "to MIDI clip" items also run on an audio track without a word (silent clip): enable them only for TrackHelpers::isInstrumentTrack.

### midi-36 [LOW] [CONFIRMED] PianoRoll.h:486-498 - "Snap to scale" is ignored by the Up / Down keys
- The tooltip says "new and moved notes always land on the project key's scale". Fix: with the lock on step to the next scale note in that direction (Shift: an octave as now).

### midi-37 [LOW] [CONFIRMED] DrumKit.h:343-344, 400, 390, 424 - a sound he dropped himself says "match 100 %"
- The dropped / browsed candidate gets dist 0. Fix: dist = distance (portrait, featuresOf (f)) or no text (dist < 0). Also: "Pick all again" makes one undo step per sound and plays each; closing the window does not stop the worker (`++*generation` is missing in ~Editor).

### midi-38 [LOW] [CONFIRMED] AudioQuantize.h:166, 270 - "Only inside the selected time range" is forgotten
- Without a time range the tick is shown off and Apply stores it as off, so it is off the next time a range IS selected: the fills are quantized too. Fix: keep the wish in a member, store that; show (tick && range).

### midi-39 [LOW] [CONFIRMED] ChordPad.h:194, 275 - "C4" beside Octave and the key below it can name the same key differently; Sustain holds only the pads, not the keys
- Fix: `"C" + String (octave - 4 + Prefs::middleC())`; in mouseUp keep keyNote sounding while sustain is on.

### midi-40 [LOW] [CONFIRMED] Groove.h:252-271 - "Read groove from selected clip" reads the whole audio file, not the clip
- extractFromFile (getOriginalFile()): trims, stretch and the clip's place are ignored; the tempo is a number in the file name (60 - 200, "Take 120" too) or the project's first. Fix: Tools::clipTransients (clip), to beats with the tempo map.

### midi-41 [LOW] [PLAUSIBLE] AudioEditor.h:125-185 - "Reading the audio..." can stay in the window
- The editor does not listen to its AudioThumbnail; while stopped only the "hits" job repaints it once. When the thumbnail is ready later than that, or the hits were known already, nothing repaints. Fix: `thumb->addChangeListener (this)` and repaint, or ask isFullyLoaded() in the timer.

### midi-42 [LOW] [PLAUSIBLE] PianoRoll.h:366-371, 606-611 - moving thousands of notes is slow
- noteFor() walks the whole list for every selected note, and every setStart makes the engine sort the list again. In a model of these two loops (sort.cpp, -O2, this server): 500 notes 1 ms, 2000 notes 20 ms, 5000 notes 167 ms per mouse move. The app was not measured. Fix: resolve the MidiNote* once per call into an unordered_map from one getNotes().

### midi-43 [GAP] [CONFIRMED] PianoRoll.h - no lane for pedal, mod wheel, pitch bend or aftertouch
- They are recorded and played, but cannot be seen, drawn or deleted anywhere in the app. Fix: a menu on the velocity lane (Velocity / Sustain / Mod / Pitch bend / other CC in the clip), first show and delete, then draw.

### midi-44 [GAP] [CONFIRMED] tracktion_MidiInputDevice.cpp:365, 1144 - loop recording of MIDI has no takes
- mergeRecordings is true and no setting changes it: every pass is mixed into the same clip; a good and a bad pass cannot be separated. Recording over a clip always merges too. Fix: a setting "MIDI recording over a clip / in a loop: Merge / New take / Replace" that sets the two flags on every MIDI input.

### midi-45 [GAP] [CONFIRMED] PianoRoll.h - missing daily tools
- Note mute, a note's exact start / length / velocity as numbers, length quantize, legato, humanize, select all notes of a pitch (click on a key with a modifier), pinch zoom, drag in the ruler, a menu on right-click (it deletes at once). The grid, swing, strength and Snap are back to their defaults at every start.
  First step: keep grid / snap / strength / swing in Settings; "Legato", "Length = grid", "Humanize" beside Q.

### midi-46 [GAP] [CONFIRMED] AudioEditor.h - no range selection, cut, fade or gain on a part, and the view does not follow the playhead
- The window is a warp and clip-gain view. For a click in the middle of a word he must leave it. MaxSampler: no "play" button in the window, slices are 16 equal parts, not the hits, and knobs take no typed value.

# Part 2 - inventory

## Piano roll
| element | what it does | verdict |
|---|---|---|
| open: double-click, F7, Smart Inspector | setClip, slides in; F7 on an empty instrument track makes 1 bar | ok |
| close x / F7 | hides it | ok |
| title | clip and track name | stale after rename, midi-15 |
| Grid list | 1/4 .. 1/16T, Bar | midi-6, 7, 31, 45 |
| Snap | grid on / off | ok (not kept, midi-45) |
| Quantize / Q button, Q key | selection or all, strength, swing | ok; "Bar" midi-6 |
| Strength, Swing sliders | 0-100, 50-75, double-click = default | ok |
| Chord stamp list | adds the chord | midi-31; with the lock the notes are pulled one by one |
| Scale | shades notes outside the key | ok |
| Snap to scale / Lock | new and moved notes | midi-36 |
| Scale Q | nearest scale note | ok |
| Ghost | other clips' notes | midi-4 |
| Arp menu (4 patterns x 4 rates x 2 octaves) | chords into runs, one undo step | ok |
| Velocity on / off | shows the lane | ok |
| Velocity slider | keeps the differences, clamps | ok |
| Ruler click | playhead, on the grid | ok; numbers midi-6 |
| Keys: click, slide | plays the note, off on release | ok |
| Grid click | adds note(s), plays the root | ok; looped clip midi-3 |
| Note click, Cmd, Shift | selection as in the Finder | ok; midi-9 |
| Note drag | time and pitch as a group, stays in range | midi-9 |
| Option-drag | copy and move | ok (fix of 24 Dec holds) |
| Right edge drag | length of the group | midi-9 |
| Right-click / drag | deletes | ok; no menu midi-45 |
| Cmd-drag | lasso | ok |
| Shift+Cmd-drag | lasso, add | midi-16 |
| "time only", "pitch only", "nothing" actions | from Mouse Actions | ok |
| Velocity lane click / drag | sets the value; selection only when there is one | ok (a fast drag skips notes) |
| Wheel, Shift, Option, Cmd + wheel | scroll, zoom | ok |
| Delete, Cmd+A, Escape | notes | ok |
| Cmd+C / X / V | the clip | midi-5 |
| Cmd+D | duplicates after the selection | ok |
| Up / Down, Shift | transpose by one amount | midi-36 |
| Left / Right | nudge by the grid | ok |
| Shift + Left / Right | grows the selection | ok |
| Cmd + arrows, G / H | zoom | ok |
| Playhead, follow | | midi-14 |
| Chord guide | chord tones tinted | ok |
| Undo / Redo | repaints, selection stays valid | ok |
| Clip deleted while open | | midi-15 |
| Looped / quantized / groove clip | | midi-3, 4, 13 |

## Chord lane and players
| element | what it does | verdict |
|---|---|---|
| Click | playhead there, selects | ok |
| Edge drag, Shift | moves the change, players rewritten | midi-34 |
| Option-click | deletes | ok |
| Double-click, name window, OK / Cancel / Return / Escape | types a chord | midi-6, 21, 34 |
| Menu: Detect chords | | midi-20 |
| Menu: Add a player (4 roles, 20 styles) | new track, follows | midi-25 |
| Menu: Selected clip as a pattern | | ok |
| Menu: Update players | rewrites | midi-25 |
| Menu: Chords / Bass to MIDI | | midi-35 |
| Menu: Delete this chord | | ok |
| Menu: Transpose all (-2 .. +2) | players follow, key stays | ok (only offered on a chord) |
| Menu: Clear chord track | | ok |
| To chord track (from MIDI) | replaces only its range | ok |

## Chord Pads
| element | what it does | verdict |
|---|---|---|
| Sets 5 / 7 / Sus / Dim / Alt | rows of pads, kept | ok |
| Pads (12 x 2-3) | chord while held | midi-22 |
| Sustain | until the next pad | midi-39 |
| Octave - / + | 1 .. 6, kept | midi-39 |
| Velocity | next notes | ok |
| Mod, Pitch strips | CC 1 stays, bend springs back | ok; Max Sampler ignores them midi-28 |
| Keys: click, slide | plays | midi-22 |
| Escape, track change, window closed, project change | all notes off | ok |

## Max Sampler
| element | what it does | verdict |
|---|---|---|
| Load sound, drops | fills the layer | midi-33 |
| Undo / Redo / Power | project undo, bypass | ok |
| Tabs Play / Motion / Trim | | ok |
| Layers A - D: click, right-click | select, on / off | midi-33 |
| Modes: Classic, One-shot, Slice, Chromatic | | midi-26; Slice midi-46 |
| SPEED, FINE, PAN, ATTACK, DECAY, SUSTAIN, RELEASE, FILTER, GAIN | drag, Shift = fine, double-click = default | ok |
| TUNE | | midi-2 |
| Motion RATE, PITCH, FILTER, PAN | | ok |
| START, END, FADE IN, FADE OUT; handles on the wave | | ok (any click on the wave moves the nearer handle) |
| Root menu, "last key played" | | midi-33 |
| Loop, Reverse | | midi-26 |
| Sync to tempo | | midi-27 |
| Glide, Voices | steps; Glide sets 1 voice | ok |
| Volume (automation only) | not in the window | ok, hidden |
| Save / load, missing file | | midi-8 |

## Drum Kit
| element | what it does | verdict |
|---|---|---|
| Play | the key, 0.9 s | ok |
| < / > | next candidate, its level set, plays | midi-30 (a gain set by hand is replaced) |
| Gain | -24 .. +12 dB | ok |
| Browse, drop on a row, drop beside | | midi-37 |
| Pick all again | background | midi-37 |
| Undo | | midi-30 |

## Swing / groove (LCD menu)
| element | what it does | verdict |
|---|---|---|
| None, list, 6/8 | all MIDI clips | midi-23 |
| MPC 16 / 8 presets, Swing panel (4 controls) | | midi-23 |
| Strength 25 - 125 %, any | | ok |
| Read from file | | ok |
| Read from clip | | midi-40 (MIDI clip: ok) |

## Audio editor
| element | what it does | verdict |
|---|---|---|
| Warp | on / off | ok |
| Warp to grid, Quantize | arrange grid, 100 % | ok; 6/8 midi-7; after the cut only the first slice is shown |
| Follow tempo | | midi-17 |
| Reverse, Normalize, -1 / +1 dB | | ok |
| -1 / +1 st | | ok (the engine picks a stretch mode when none is set) |
| Stretch mode list | | ok |
| Melodyne, External editor, x, Escape | | ok |
| Marker: drag, Shift, Option-click, right-click, double-click | | ok; picture midi-17, 19 |
| Click | playhead | ok |
| Wheel, Cmd + wheel | | ok |
| Waveform, ruler, playhead | | midi-6, 17, 18, 19, 41 |

## Audio Quantize
| element | what it does | verdict |
|---|---|---|
| Stretch / Cut | | ok |
| 1/4 .. 1/32, Triplet | | midi-7 |
| 6/8 feel | switches the others off | ok |
| Strength, Swing, Range | | ok (no typed values, no double-click default) |
| Hits found | | midi-29 |
| Only inside the time range | | midi-38 |
| Presets 1 - 3, Option-click | | ok |
| Preview | | ok in 4/4; midi-6 |
| Cancel, Apply | one undo step | ok |

## Grid to Audio
| element | what it does | verdict |
|---|---|---|
| Play, Space, ruler click | the project's transport | ok |
| - / + / Fit, Cmd + wheel, pinch, scroll bar | | ok |
| Lines on (4), First downbeat (3), Follow | | ok |
| Line drag, Option-click, double-click, right-click (2 items), "put back all" | | ok |
| Apply, Cancel, Return, Escape | one undo step; tempo points after the clip are removed | ok |
| Grid Line to Playhead | | ok |

## MIDI recording, import, export, tracks
| element | what it does | verdict |
|---|---|---|
| New track window: instrument | track, colour, EQ, instrument search | ok |
| MIDI follows the selected instrument | | midi-10, 11 |
| R on an instrument (header, strip, FaderPort, Track Manager) | | midi-1 |
| Record, pre-roll | | ok by reading, not proved with a keyboard |
| Loop / over a clip | merges | midi-44 |
| Quantize key (Komplete Kontrol) | selected clips | ok |
| Inspector Quantize, Q-Strength, Transpose | live, not in the notes | midi-7, 13 |
| Export MIDI | selection or all, tempo and signatures | midi-12 |
| MIDI file drop | | midi-24 |
| Audio to MIDI: melody, chords, drums | new track below | ok; drums midi-29 |
| Glue MIDI | notes, CC, gain | midi-12 |
