# app-3 - beat making: MIDI, piano roll, samplers, drum kit, Step Rack, quantize, swing, chords, 3/4 and 6/8 (0.1.181)
2 HIGH, 13 MEDIUM, 10 LOW, 2 GAP. All CONFIRMED by running unless a line says otherwise.
How it was proved: /tmp/app3/a.cpp, a program linked with the build's own objects (the real PianoRoll, ChannelRack, PatternModel, Players, Groove, MidiImport, DrumKit, Max Sampler; sound through the engine's renderer,
levels and places read from the 32-bit files), and the app itself (Linux, 1600 x 1000, mouse and keys): Beat starter -> edit -> render, and an empty 3/4 project -> Step Rack -> Send to Arrange. Pictures: /tmp/app3/proof_*.png.
Each finding names its test: `a <name>`. No fix below was built, except where "tried" stands. Looked up afterwards: none of these is in the earlier reports.

## What holds
- Notes play where they stand: 4/4, 3/4, 6/8, 7/8 with four tempos (steps and a ramp), at 44.1 / 48 / 96 kHz, 80 notes per rate and sampler, none missing. Max Sampler within 1.5 samples, the engine's sampler within 3.5 samples (`tim`).
- A looped MIDI clip x 8 in 4/4, 3/4, 6/8: every pass there, within 2.5 samples; split in the middle of a pass: no difference in the sound (`loop`).
- Piano roll: 22 of 22 edits (quantize, swing, transpose, nudge, delete, cut, paste, duplicate, legato, lengths, humanize, four arpeggios, scale, draw, drag, resize, chord stamp) come back exactly with one Undo and one Redo (`undo`).
- Step Rack: steps and "Send to Arrange" through undo x3 / redo x2; the pattern's Swing (50 % = 31.25 ms late at 120 BPM) stays the same after 4/4 -> 6/8 (`place`, `rackswing`).
- MPC swing 62 % at 120 BPM: every second 16th 30 ms late, as it should; kept after 4/4 -> 7/8 and after opening the project on the same computer (`groovesave`, `grooveload`, `glueswing`).
- Drum Kit window: next / previous, gain, three undos: sound, name, place and slider agree (`kit`).

## Findings
### app3-1 [HIGH] Project.h:2265 (setRackSample) - the Step Rack cuts every sample off after 90 % of a 16th
- Steps: Beat starter (140 BPM), or any sample in the Step Rack; one step; listen or render.
- What happens: the sound ends 98.4 ms after the step, whatever its length: Kick 450 ms -> 98 ms, Open hat 500 -> 98, Clap 350 -> 98, Snare 300 -> 98. Difference to the whole sample: Kick -4.3 dB, Open hat -6.0, Clap -10.7, Snare -15.9 (0 dB = nothing is left). `a cut`
  A loop chopped into the Step Rack ("Chop Sample to Step Rack") has the same sampler and the same step notes, so its slices are cut too (by reading).
- What should happen: a drum hit plays to its end. The Drum Kit and the Browser's kit already do (DrumKit.h put(), BrowserIndex.h:361: setSoundOpenEnded (i, true)); the rack does not.
- Why: step notes are 0.9 of a step long (Session.h, fillClip) and the sampler stops a sound at the note's end when it is not "open ended".
- Fix: after line 2265 `sampler->setSoundOpenEnded (0, true);`. Tried: the whole sample sounds. Old projects keep the short sound; so that he can change them: a "Whole sample / Only the step" item in the channel's menu (channelMenu), written in the undo step.

### app3-2 [HIGH] Session.h:1060 (fillClip), Main.cpp:7896 (openPianoRoll) - notes edited by hand in a pattern's clip are wiped by the next step clicked, and Undo does not bring them back
- Steps (in the app): Beat starter, select the Kick's clip, F7, draw three notes, F6, click any step.
- What happens: the three notes are gone (proof_linked_before.png / proof_linked_after.png); Cmd+Z twice takes the step back, not the notes. Until then the rack does not show them, and the second clip of the same pattern does not have them. No word is said. `a linked`
  Every edit there is at risk (velocities, lengths, Quantize), and an Undo of any pattern writes ALL patterns again (Follow::handleAsyncUpdate).
- Why: the clip still has its patternId; fillClip does seq.clear (nullptr), past the undo history.
- Fix: as for chord players (midi-25): in PianoRoll::touched() (line 765) also `if (clip->state.hasProperty (IDs::patternId)) { clip->state.removeProperty (IDs::patternId, um); onStatus (name + ": edited by hand, it does not follow the Step Rack any more"); }`; the same line in quantizeSelection (Main.cpp:8360).
  Then "Make Unique" (Arrange.h:4402) should also go through the undo manager (it passes nullptr).

### app3-3 [MEDIUM] Groove.h:41, 53 - the swing of a song lives in the settings of one computer: on another Mac (or after a settings reset) it plays straight
- Steps: MPC swing 62 %, save, open with another settings folder.
- What happens: here 0, 155, 250, 405 ms ...; there 0, 125, 250, 375 ms ... The project still says "MPC 16 Swing 62%" and nothing is said. Grooves read from a file or a clip are lost in the same way, for good. A render there is straight too. `a groovesave`, `a grooveload`
- Fix: in fitToSignature (it runs when a project is opened), first: when current (edit) is not in the manager: parseMpc -> makeMpc; "6/8" -> ensureBuiltIns; else take it from the project. For the last one Groove::set writes the template (notes per beat and latenesses) into the project beside maxGroove, and that copy wins over one of the same name in the settings. Nothing found: say it in the status line.

### app3-4 [MEDIUM] Project.h:2269 (setRackSample) - a new sample on a chopped channel is silent
- Steps: Chop Sample to Step Rack; on one of the new channels: Replace sample, or the arrows.
- What happens: the slice's place in the old file (start 1.5 s, length 0.5 s) stays: a 0.3 s one-shot plays 32 samples of its end, peak 0.0025 instead of 0.40 (-44 dB). `a chop`
- Fix: in the else branch, when the file is another one: `sampler->setSoundExcerpt (0, 0.0, 0.0);`. Tried: full level.

### app3-5 [MEDIUM] Groove.h:115 (applyToClips) - swing is added twice to clips that have it written in their notes
- Steps: a song with swing and a time signature change inside a MIDI clip (the swing is written into the notes there), or clips with different grooves glued; then choose the same swing again or move the Strength slider.
- What happens: the off-beat 16th goes from 155.0 ms to 177.8 ms (straight = 125). `a bake`
- Why: the Watcher leaves clips with maxOwnGroove alone, applyToClips does not look at it.
- Fix: in the loop `if (mc->state.hasProperty ("maxOwnGroove")) continue;`.

### app3-6 [MEDIUM] ChannelRack.h:231 (paint), 66 - in an empty project the Step Rack stays blank after "+ Sample"
- Steps (in the app): New Project (Empty), F6, + Sample, choose a file.
- What happens: the panel grows by one row, but no row, no steps, no sample name (proof_rack_empty.png); the track is there. Choosing it again adds a second one. Only "+ New pattern" shows it; "Send to Arrange" does nothing, without a word.
- Fix: addSamples: when `pm().numPatterns() == 0`, add "Pattern 1" in the same undo step. The same in refresh() is not needed.

### app3-7 [MEDIUM] ChannelRack.h:39 - in 3/4 (and 5/4) no pattern length is a whole bar
- Steps (in the app): 3/4 project, new pattern, Send to Arrange (proof_34.png).
- What happens: lengths are 16 / 32 / 64 steps = 1.33 / 2.67 / 5.33 bars of 3/4. The clip ends in the middle of a bar, so a beat cannot be repeated on the bars. `a rack`
- Fix: offer 1, 2, 4 bars of the signature (steps in a bar = 4 x quarters in a bar: 3/4 = 12 / 24 / 48) beside the present numbers, keep any length a pattern already has in the list, and make a new pattern two bars long (line for newPattern: 32 is fixed).

### app3-8 [MEDIUM] Project.h:2287 (addRackChannel) - a channel added after the pattern is in the arrangement stays silent
- Steps: a pattern sent to the arrangement; + Sample; click steps in the new row; play.
- What happens: the new track has no clip (0, the other channel 1), peak 0: the steps are lit and not heard. Sending the pattern again puts second clips on the old channels (app3-16). `a rack`
- Fix: at the end of addSamples, in the same undo step: for each place where the other channels have a clip of a pattern (start, end, offset, loop, patternId), the same clip on the new track (fillClip). fillClip leaves a clip alone while the pattern knows no CHANNEL for its track, so it stays empty until the first step.

### app3-9 [MEDIUM] ChannelRack.h:40 (stepsBox.onChange) - a longer pattern is not heard past its old length
- Steps: a 16-step pattern in the arrangement, choose 32 steps, set steps 21 and 29.
- What happens: the notes are in the clip (beats 5 and 7), the clip still ends at beat 4: heard 0, 0.5, 1.0, 1.5 s only. Made shorter, the clip has an empty second half (by reading). `a rack`
- Fix: with the length also the clips of this pattern that had exactly the old length and are not looped get the new end, as far as the next clip on their track; if one cannot grow, say it in the status line.

### app3-10 [MEDIUM] ChordPlay.h:242 - chord players run across the bars in 3/4 and 5/4
- Steps: 3/4, one chord a bar, Add a Player.
- What happens: "Whole notes" strikes in bar 2 on beats 1 and 2, in bar 3 on 1 and 3; "Pop 8th stabs" misses the first beat of bars 3 and 4. In 4/4 every bar is the same. The arpeggios and Root 8ths are right. `a players`. (Not the known 6/8 one: here the beat is right, the bar is not.)
- Why: every pattern is 4 beats long and is laid end to end from the first chord.
- Fix: lay a pattern bar by bar: Players::write gives the bar lines (Tools::barsBetween, divided by scale) to ChordPlay::play; the pattern starts at each bar (at every second one for two-bar styles), is cut at its end and goes on from its start in a longer bar. In 4/4 nothing changes.

### app3-11 [MEDIUM] PianoRoll.h:1307 (quantize with swing) - in odd bars notes are moved away from the next bar's first beat
- Steps: 7/8, grid 1/8, Swing 66 %, a note played before bar 2 (beat 6.6 of 7), Q.
- What happens: it goes back to beat 6.0 although bar 2 (7.0) is nearer; in other cases it goes behind the bar line (3/4, 1/8 T: 2.90 -> 3.107). Tried every 0.05 beat over two bars: a nearer bar line was passed over at 18 of 280 places in 7/8 with 1/8, 18 of 120 in 3/4 and 18 of 200 in 5/4 with 1/4, 38 of 240 in 6/8 with 1/4; each of 3/4, 5/4, 6/8, 7/8 has some with 1/8 T. In 4/4 none. `a roll`
- Why: pairs of steps are counted inside the bar; the last pair does not fit, and its places lie past the bar line, which itself is not among the places.
- Fix: take the bar (Tools::barAtBeat) and use only candidates before its end, plus the end itself: `for (double c : { base + pair * swing / 100, base + pair }) { c = jmin (c, bar.end); ... }`, and leave the swung place out when it is past the end.

### app3-12 [MEDIUM] MaxSampler.h:306 (freeVoice) - a loud click when a note takes over the voice of the one before (Voices 1: 808 lines)
- Steps: a 55 Hz sine in Max Sampler, Voices 1, Glide 0, two notes in a row.
- What happens: the old note stops in one sample: a jump of 0.47 of full scale, 41 dB more than the largest step inside the note; with 8 voices and the same notes 0.006. The same line is used when the 9th note comes at Voices 8 (by reading). `a steal`
- Fix: do not drop the voice: give it a 3 ms fade (a second small list of fading voices, or two more voices kept free for it; `released = true` with its own short relStep) and start the new one in another place.

### app3-13 [MEDIUM] MidiImport.h:61 - a MIDI file dropped into a part with another signature plays at the wrong speed
- Steps: 4/4, from bar 2 on 6/8, 120 BPM; a MIDI file of six quarter notes dropped at beat 10.
- What happens: a note every 0.25 s instead of 0.5 s: twice as fast. Dropped at beat 0 so that it runs into the 6/8 part: 0.5 s steps up to the change, then 0.25 s. `a midsig`
- Why: beats per quarter and beats per bar are taken from the first signature of the song.
- Fix: place every note by quarter notes from startBeat (TempoEdit::BeatMap::quarterAt has the sum; the inverse is needed), and take the last bar's end from Tools::barAtBeat for the clip's length.

### app3-14 [MEDIUM] PianoRoll.h:691 (Cmd+D), 325 (draw), pasteNotes - notes put after the clip's end are silent, and nothing is said
- Steps: F7 on an instrument track makes a one-bar clip; draw a bar, Cmd+A, Cmd+D.
- What happens: 8 notes in the clip, 4 heard; the clip still ends after bar 1. A click in the shaded part does the same. `a outside`
- What should happen: the clip grows, as he goes on writing.
- Fix: after draw / duplicate / paste / move: when the clip is not looped and a note ends after it, set the end to that note's bar end (Tools::barAtBeat), inside the same undo step, at most to the next clip on the track; if it cannot, a line in the status bar.

### app3-15 [MEDIUM] Project.h:2271, 2275; ChannelRack.h:81 - Undo after the sample arrows: the rack shows another sample than the one that plays
- Steps: Kick channel, the right arrow (now Rim), Cmd+Z.
- What happens: it plays Kick.wav, the rack says Rim.wav, and the next arrow counts from Rim. The undo step has no name. After the arrow the channel is still called Kick although it plays Rim (Replace sample does rename it). `a undosample`
- Fix: setRackSample writes IDs::sample with the undo manager; prev / next / Replace begin a transaction ("Next sample" ...).

### app3-16 [LOW] ChannelRack.h:63 - "Send to Arrange" twice at the same bar puts a second clip on top of the first
- Two more presses: 1 -> 3 clips, peak 0.496 -> 1.488 (+9.5 dB). `a rack`. Fix: a clip of the same pattern that starts there is left as it is ("already there"); another clip in the way: say it.

### app3-17 [LOW] ChannelRack.h:522 (preview) - a step or a name clicked while the song plays cuts that channel's sound
- 0.3 s after the click every sound of that sampler stops, the song's too: -13.7 dB -> silence. `a previewcut`. Matters more once app3-1 is fixed. Fix: no preview while playing, or `playNotes ({})` in place of allNotesOff.

### app3-18 [LOW] ChannelRack.h:481 (currentStep) - in a looped pattern clip the light stays on the last step
- 16 steps looped over 16 beats: from beat 4 on it says 16. `a place`. Fix: add the clip's offset, then `fmod` by the pattern's length. Only the first channel's clips are looked at: use the first channel that has one there.

### app3-19 [LOW] ChordTrack.h:470 (createFromClip) - "Selected MIDI Clip as a Pattern": a looped clip gives one pass, a muted note sounds
- A 1-beat loop over 4 beats (8 notes heard with the muted ones): the player has 2 notes in every 4 beats, one of them the muted note. `a pattern`. Fix: getSequenceLooped() for a looped clip, skip isMute().

### app3-20 [LOW] ChordTrack.h, Players::write - with the last chord deleted, or "Clear Chord Track", the players keep playing the old chords
- "1 player rewritten", its notes unchanged. `a pattern`. Fix: say it ("no chords: the players keep what they have"), or empty them in that undo step.

### app3-21 [LOW] PianoRoll.h:726, 1175 - note length and grid in x/8
- In 6/8 and 7/8 the first drawn note is 1/32 long with the grid on 1/16 (0.25 of an eighth beat; in 3/4 and 4/4 1/16). `a roll`. Fix: lastLength = 0.25 x beatsPerQuarter at setClip while he has not chosen one.
- A clip that goes from 4/4 into 6/8 keeps the first part's grid: 1/8 there offers sixteenths (5, 5.5). `a midsig`. Fix: gridStep at the bar in question, as Tools::inBar does for audio.

### app3-22 [LOW] ChannelRack.h:419 - steps painted with a quick drag have holes
- From step 2 to 10 in one move: only 2 and 10 are set. `a place`. Fix: every step between the last mouse place and this one.

### app3-23 [LOW] PianoRoll.h:362 - Option + click on a note without dragging leaves a second note exactly on it
- Not seen, not said; the sound is the same (0.0 dB), but the note count, the velocity lane and a later move show it. `a alt`, `a alt2`. Fix: make the copies when the drag begins (dragBegins).

### app3-24 [LOW] PianoRoll.h:322 - a click before the clip's start puts the note somewhere else
- Clip from beat 4, click at beat 2: the note stands at beat 4. `a outside`. Fix: nothing there, with a line in the status bar.

### app3-25 [LOW] Project.h:2139 (buildDefaultProject) - the Beat starter is over full scale as delivered
- Peak +2.63 dBFS, 954 samples at or over full scale (`a demo`). Its first render in the app ends with "worth a listen ... 856 samples at full scale (clipped)" (that run had one more edit in it). Fix: Drums folder at -4 dB. With app3-1 the hits get longer: measure again then.

### app3-26 [GAP, LOW] DrumKit.h: the row's gain is lost at every < / > / Browse / drop (use() sets the usual level; -6.0 -> +6.6 dB), so he cannot compare candidates at his level (`a kit`). Fix: keep his difference to the usual level.
  A closed hat does not stop an open one (open hat -30.1 dB with and without it, `a kit`). Fix: a choke of key 46 by 42 in the sampler.
### app3-27 [GAP, LOW] ChannelRack: a pattern cannot be deleted (a right-click on it only renames; by reading: there is no such function).

## Inventory
| Element | Verdict |
|---|---|
| Rack: New pattern, Clone (by reading), pattern choice | ok |
| Rack: steps on / off, undo, redo | ok; quick drag app3-22 |
| Rack: lengths / Swing | app3-7, app3-9 / ok |
| Rack: + Sample, Replace, arrows | app3-1, 4, 6, 8, 15 |
| Rack: Send to Arrange | on the bar; app3-7, app3-16 |
| Rack: preview, light while playing | app3-17, app3-18 |
| Rack: channel menu (rename, clear, random, delete), transient knobs, drops from the Browser | read only |
| Pattern clip: F7, editing, Make Unique | app3-2 |
| Piano roll: draw, drag, resize, chord stamp, delete, cut / copy / paste, Cmd+D, arrows, legato, lengths, humanize, 4 arpeggios, scale | ok; app3-14, 21, 23, 24 |
| Piano roll: Q / with Swing | ok / app3-11 |
| Piano roll: ruler, wheel, zoom, lanes (pedal, bend), numbers window, takes | read only (c6 and control ran them) |
| Swing / Groove: MPC, None, strength | app3-3, app3-5 |
| Groove from a file / a clip | read only |
| Loops, split in a loop, tempo steps and ramp, 4 signatures, 3 rates | ok |
| Chord track: players in all four roles, own pattern, clear | app3-10, 19, 20; styles tried: 3 each of Bass, Piano, Arp |
| Chord track: typing, dragging, detecting, transpose, Pluck | read only |
| Chord Pads: opens, layout | ok (picture); playing not heard |
| Max Sampler: place of notes, one-shot, voices | ok; app3-12 |
| Max Sampler: slices, sync, motion, layers, trim, window | read only |
| Drum Kit window | ok; app3-26. "Pick all again" not run (no library here) |
| Chop to Step Rack | app3-1, app3-4; the cutting itself read only |
| MIDI import | ok in one signature; app3-13 |
| MIDI export | read only |
| Render of the Beat starter in the app (WAV) | right length (6.857 s); app3-25 |

## Not reached
Recording MIDI (played notes, takes, Chord Pads into a recording); Rebuild Song; Audio Quantize; external instruments; 100 channels; the Mac file window.

## By hand on the Mac (a few minutes)
1. A MIDI keyboard on a Step Rack channel: is the sound cut when the key is let go at once (app3-1)?
2. Chord Pads with an instrument track: play, record two bars, are chord, Mod and Pitch in the clip?
3. Drag three samples from the Finder at once onto the Step Rack: three rows?
4. Max Sampler with a real 808, Voices 1: is the click heard on the speakers (app3-12)?
