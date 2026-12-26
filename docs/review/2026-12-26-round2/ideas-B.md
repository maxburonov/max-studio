# ideas-B: the beat maker and arranger (0.1.184, Linux, 2026-12-26)
Two jobs walked through: a song from nothing, a song from a reference / stems. Only proposals; nothing in the source was changed.
How it was counted: [run] = done in the running app (Xvfb, 1600 x 1000, no sound device, mouse and keys by xdotool); [code] = read from the code, not run.
One click, one double-click, one drag or one key = one action; typing a word = one action. Not tested: the Mac, his library, Nexus, anything by ear.
Stems used: 7 of RING MY BELLS (127 BPM), cut to 60.5 s, and a small MIDI file of mine with three parts.

What decided the ranking: since 25 December 07:59 songs are arranged in the chat and come back as stems + MIDI (TODO), so the way INTO the app counts more than Rebuild Song.
His own sessions repeat whole 4 / 8 / 16-bar items per part, with a fill, a hit and a crash at each part's edge (docs/maxai/arrangement_study.md).

## Job 1: a song from nothing (124 BPM, "EDM" form, 96 bars)
| Step | Actions | How |
|---|---|---|
| New project, 124 BPM, Beat Starter | 5 | tempo double-click + typing, Start with (2), New Project [run] |
| House beat in the Step Rack | F6 + 4 | Track > AI > Drum Beat into the Step Rack > House; the rack itself has no style menu [run] |
| Song form | 4 | Track > AI > Lay Out a Song Form > EDM; sections only, no music [run] |
| See the form | - | Zoom to Project showed 4 bars of 96: it goes by the clips only [run] |
| Four chords | 12 | double-click, type, Return - for each; one chord = one bar at most [code] |
| A bass that follows them | 4 | right-click the chord lane > Add a Player > Bass > style; always a new track with the built-in synth [code] |
| Fill 96 bars with the 4-bar beat | 24 | Cmd+A, then Cmd+D 23 times = 312 clips, 23 undo steps [run] |
| The same by Loop + pulling an edge | 3 | two clips in a row on a track: both grow and lie over each other, the drums play twice [run] |
| One part out of one section | 2 | drag a range + Delete; 7 sections x 8 parts = 56 places to think about [run] |
| A change in Drop 1 also in Drop 2 | 4 a place | select, copy, playhead, paste [code] |
| Kick ducks the bass / chords / pad | 6 a track | "+", type, Return, right-click, Side Chain, Kick - before the first knob [code] |
| A layered kick | - | only Max AI can make one (MaxAISong.h makeKick); by hand: more rack channels, no tuning, no phase [code] |

Seen on the way: in the whole-song view a 2-bar clip is 15 px wide. A range drag that began 2 px inside it trimmed the clip to 0.0 s instead (Undo brings it back) [run].

## Job 2: from a reference or stems
| Step | Actions | How |
|---|---|---|
| 7 stems into an open project | drop + OK | right when the last answer was "separate tracks"; the dialog keeps ANY last answer, so after a drum kit it offers "Drum Kit" for stems [run] |
| Stems + one MIDI file together | drop + 2 questions | both questions stood on top of each other; my click on "One track per part" chose "Drum Kit" in the dialog behind it [run; Linux without a window manager, look at it on the Mac] |
| A folder | - | the start window takes a folder but leaves its MIDI files out; the arrange takes MIDI but says "1 file skipped" to a folder [code] |
| Tempo | by hand | only the start window reads it. In an open project the 127 BPM stems lay on a 140 BPM grid without a word [run] |
| Rebuild Song | 3 to open, 1 to start | Track > AI > Rebuild Song. It showed "140 BPM" for the 127 BPM stems, no warning; key heard "Eb" (his notes say G#m), and it would set it [run] |
| Parts of the reference | 3 + clean-up | Track > AI > Find the Parts listens to ALL tracks together; for the reference alone the rest has to be muted [code] |
| Grid to Audio | Ctrl+G, choices, Apply | short enough; nothing proposed [code] |
| A second version of the arrangement | all again | new tracks beside the old ones; faders and effects do not go over [code] |

## The ideas, ranked
### 1. Take in an arrangement folder - SMALL to MEDIUM
- Saves: two questions, the tempo by hand, and the worst mistake (stems at the wrong tempo, or turned into a drum kit). Used for every song from the chat.
- How: drop the folder (or its files) on the arrange or the start window. One small window: tempo and key heard, stems, MIDI parts, "Mute the old tracks".
  One OK: every file from the project start on its own track, MIDI parts on instrument tracks, all in one folder track named after the folder. One undo step.
  The tempo is changed only when he says so; it comes from the MIDI file first, then from the audio.
- Could harm: a changed tempo moves MIDI that is already there - so default "keep" when the song is not empty.
- There already: startFromFiles, placeFiles, dropMidiParts, Import from Project. Mostly joining them.

### 2. Repeat to Fill - SMALL
- Saves: 24 actions -> 2, and 23 undo steps -> 1, each time a loop becomes a part.
- How: select the clips, "Repeat to Fill" (clip menu + a key): copies up to the end of the section; without a section, of the cycle.
  The selection counts as one block (two clips in a row stay in a row). It stops before a clip that is there already and says so.
- Could harm: many small clips (312 here); a pattern clip should stay linked to its pattern, as with Duplicate.
- There already: Duplicate (Cmd+D), Loop, Fill Between Locators (stretches the clip's end, does not repeat a block).

### 3. The same in every Drop - SMALL to MEDIUM
- Saves: 4 actions per place; and the forgotten place (Chorus 3 without the new fill).
- How: select clips in a section > "Copy to Every 'Drop'". They go to the same bar of every section with that name.
  Fill, hit, crash and riser at the part edges are done the same way: place them once.
  What lies there on the same tracks is replaced only after one question; one undo step.
- Could harm: overwriting a part that is different on purpose. Sections of another length: only what fits, and say it.
- There already: the section names, Duplicate Section, copy / paste.

### 4. One part, one section - SMALL (a grid of all parts and sections later: MEDIUM, a picture first)
- Saves: exact dragging; the 0.0 s trim seen above cannot happen.
- How: right-click a clip > "In This Section" > Select / Mute / Remove - only this track, only this section, cut at its edges.
  With several tracks selected: all of them. Later perhaps a small table: sections across, parts down, a click = plays / is silent.
- Could harm: little; Mute is the safe default, Remove is one Undo.
- There already: Select Everything in It (all tracks), range + Delete, W.

### 5. Make a layered kick - SMALL
- Saves: the job he does by hand on every song ("no thin kicks").
- How: Step Rack, right-click the kick > "Make a Layered Kick": sub + punch + click from his library, in phase, tuned to the key.
  It replaces the sample of that channel; again = another choice; Undo = the old one. The three names stand in the status line.
- Could harm: tuned wrongly when the key is wrong (say the note; ask when no key is set). The choice needs his ear first.
- There already: makeKick / layerKick, used only by Max AI. Later: < > for each of the three layers.

### 6. Duck under the kick - SMALL
- Saves: 6 actions a track, 18 for bass + chords + pad, before any knob.
- How: select tracks > "Duck Under the Kick": Max Compressor on each, key = the Kick track, one start setting timed to the tempo.
  Then only one knob: how deep. Again on the same track opens it, no second one.
- Could harm: freeze with a side-chain key is still unchecked (TODO); a kick that is off in the break stops the pumping. No fitting preset exists yet: it must be made and heard.
- There already: Max Compressor, the Side Chain menu.

### 7. His own styles in the lists - SMALL (mostly data)
- Saves: rewriting a wrong pattern each time. There are 6 beats, 6 basses, 5 forms: none for slap house, no bass on the off-beat.
- How: add Slap House and Deep House to the beats, "Off-beat" and "Slap House" to the bass players, his usual form (from his finished songs) to the forms.
  A "Beat" button in the Step Rack with the same list: 4 clicks -> 2.
- Could harm: nothing technically; a pattern invented without his songs would be the "one per cent" again - take them from his own sessions.
- There already: AIGen.h styles / forms, ChordPlay.h styles.

### 8. The whole progression in one line - SMALL
- Saves: 4 chords 12 actions -> 3; the repeats too.
- How: the chord box takes several names: "G#m E B F#" = one a bar, "G#m / E" = half a bar each. "Repeat to the end of the section" in the same box.
  One name works as today. The players follow as they do now.
- Could harm: "/" already means a bass note (C/E): only " / " with spaces may divide a bar, or use "|".
- There already: the chord box, parseChord, players.

### 9. A new version onto the same tracks - MEDIUM
- Saves: setting faders, effects and sends again for "variant 2", 7 to 12 tracks each time.
- How: idea 1 finds tracks with the same names > "Use the tracks that are there". The new file takes the old one's place, the old one stays as a take.
  Shift+T goes back and forth = A/B per part. Names that do not match come as new tracks.
- Could harm: his cuts, fades and stretches in the old clip do not fit the new file: a track he has edited gets the new version beside it, muted.
- There already: takes, Clipboard / Import from Project.

### 10. The form of the reference - MEDIUM
- Saves: counting bars by ear, and muting everything else first.
- How: right-click the reference clip > "Use Its Form": only this clip is listened to, its parts go on the arranger track, the clip is muted and stays as a guide.
  Before: its tempo is compared with the project's; if they differ it offers to match the clip. He corrects names and edges by hand.
- Could harm: wrong parts look like facts. Tested so far on a made-up song only: try on 5 of his references first, and drop the idea if the edges are off.
- There already: Find the Parts (AI::Song::detect takes a list of tracks already), Master > Reference for listening.

## Remove or simplify
1. The two questions at once when audio and MIDI are dropped: one window (idea 1).
2. "Insert Multiple Media Items": do not keep "Drum Kit" / "Sampler" as the last answer; long files always start on "separate tracks".
3. Rebuild Song: compare the stems' tempo with the project before starting; do not set a key by itself, only offer it. Otherwise leave it as it is - no new work (his direction of 25 December). If he has not used it in a month: out of the menu.
4. The Track > AI menu: tracks, ideas, mix and structure in one list, three levels deep. Beats belong in the Step Rack, forms in the arranger lane's menu, chords / bass / melody in the chord lane's.
5. Two bass writers: "Bass Line on the Selected Track" (written once) and the Bass player (follows the chords). Keep the player, give it the selected instrument track as a target too, drop the other.
6. "Beat Starter" and "Beat starter": the same thing in two spellings, always 140 BPM trap. Replace it with a template of his own, or let him choose the beat.
7. The Step Rack covers the whole arrange, with about 300 px empty under six rows (1600 x 1000). Open it at the bottom, as the piano roll does (a picture first).
8. Zoom to Project: include the arranger sections, so that an empty form can be seen.
9. "Melody on the selected track": notes by rule and chance, not a tune. My opinion, not measured: out of the menu.
10. A clip must not be trimmed to 0.0 s: stop at one grid step.

Left out on purpose: new generators, a note-by-note reference reader, an own drum synth, a live link chat -> app (TODO 1337, his decision).
Clean-up: test files only in /tmp/ideaB.
