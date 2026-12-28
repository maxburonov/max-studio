# ideas-A: the vocal producer's day (0.1.184, 2026-12-26)

Only proposals. Nothing in the source was changed. The user chooses; then a picture where something is visible, then code.

Method: the way through each job was read from the code, and its actions counted by hand (1 = one click, key, drag or menu pick; typing a name = 1). The app itself was started on Linux for the Startup, Comp Takes
and Render windows only. There is no audio device or Melodyne here: nothing was recorded, no wait was timed, nothing ran on a Mac. Where a line says "waits" it is a count of waits, not seconds.
What he said earlier and what counts here: he comps by laying 3-4 clips on one track and muting with W (TODO 303, 2026-11-12), he fixes notes by hand in Melodyne, little time, few new things.

## The day, step by step

| Step | Shortest way today | Actions | What is in the way |
|---|---|---|---|
| New project with tempo, key, template | Startup window: all on one page | 1 + the fields | good. No name is asked: the song stays "Untitled" until Cmd+S (idea 10) |
| Lead track, armed | Cmd+Option+A, R button (takes the first audio input by itself) | 2 | R key without an armed track only says "Nothing is armed" (idea 6) |
| Next take of the same place | R, sing, R; then click the old take, W | 4 | without the last two both takes sound, while singing and after (idea 1) |
| One phrase from another take (3 rows) | click at its start, A, click at its end, A, click the piece, Option+W | 6 per phrase | idea 2 |
| The same from cycle takes | Comp Takes window: one drag | 1 per phrase | the window blocks the rest of the app and has no playhead: he cannot hear while he chooses (remove list 1) |
| A double with the lead's sound | Cmd+Shift+D, track's lane menu > Select All Clips (2), Delete, rename (2), pan, R off the lead, R on the double | 9 | idea 3 |
| Breaths | Max Breath in the chain; Strip Silence for gaps | 1 pick each | good, nothing proposed |
| Tune a comped lead to a reference | Glue, Match to Reference (clip menu), Render as a new take | 1 + 2 + 1, 1 wait | without Glue only the FIRST selected clip is taken and nothing is said (idea 4) |
| By hand in Melodyne | button in the Match window, or Cmd+M on all pieces at once | 1 | good. Up to 150 "Check:" markers stay behind (idea 9) |
| Doubles onto the lead's timing | Match window per clip with Timing = Tight | 4+ per clip, 1 wait each | idea 8 |
| Backs into a bus with reverb | Copy / Paste Plug-ins goes onto all selected tracks; a send is per strip: + , bus | 2 per track | idea 7 |
| Mix | faders, M, S, R act on all selected; snapshots; reference with level match | - | good, nothing proposed |
| Mix + instrumental + a cappella | 3 renders one after another, see idea 5 | 13, 3 waits | idea 5 |

## The 10 ideas, ranked

### 1. A new take mutes the part of the old one it covers - SMALL
- Saves: 2 actions per take, and the mistake of hearing two takes at once (or printing both).
- How: (1) when a recording stops, what lies under the new clip on that track is split at the new clip's edges and that part is MUTED, not deleted. (2) While recording, the track's old clips are silent where the new take runs.
  (3) A switch in Settings > Recording, "A new take mutes the old one"; one undo step with the take.
- Harm: someone who records a second voice onto the same track on purpose wants both: W brings it back, and the switch. Only recorded clips, never moved ones. MIDI is not touched (it has its own setting).
- There already: `cutUnder` (Arrange.h:6630) does the splitting for "layers off", but then deletes; the rows; W. The engine has a hook `muteTrackContentsWhilstRecording` (off, not used by us); it silences the whole track
  for the time of the recording. To be checked by a recording test: punch, pre-roll, cycle.

### 2. "Use this take here": one drag over a row - MEDIUM
- Saves: 6 actions become 1 for each phrase picked; the cuts are made for him, with short crossfades.
- How: (1) with takes in rows, a drag with a modifier across one row marks a stretch. (2) On release every row is cut there; this row sounds, the others are muted. (3) Joins get the 5 ms crossfade the Comp window makes;
  neighbouring pieces of the same take are joined again; one undo step.
- Harm: one more mouse gesture to learn; it must not take a gesture in use (Option-drag is slip, Option+Cmd the stretch marker). It belongs in Mouse Actions as an entry of "Clip". Picture first.
- There already: "Hear Only This Clip" (Option+W) does it for a whole clip; `CompEditor::apply` has cutting, joining and crossfades, but for the takes inside one clip, not for separate clips.

### 3. "Next Double": a new track like this one, ready to sing - SMALL
- Saves: 9 actions become 1, for every double and harmony; no forgotten armed lead.
- How: (1) on the lead: a new track below with the same plug-ins, sends, output, input and colour, no clips. (2) Name "Lead Dbl 1", "Lead Dbl 2"; pan alternating left / right. (3) It is armed, the lead is disarmed, one undo step.
- Harm: plug-in chains multiply and cost CPU (say the number of plug-ins in the status line). The pan amount is taste: one setting, or centre.
- There already: Duplicate Tracks (with all clips), Copy Plug-ins and Routing, track templates (also of a whole folder: Lead + doubles + harmonies). Nothing makes the track without clips and moves the arm.

### 4. Match to Reference takes a comped vocal - SMALL
- Saves: with N pieces selected, N rounds through the window (or knowing that Glue must come first), and a silent mistake: the first piece is tuned, the rest is not (`matchToReference`, Main.cpp:12420, takes the first and stops).
- How: (1) several clips of one track selected: the window says "7 clips: joined into one take first". (2) The joined take is made as Glue makes it. (3) The pieces stay under it, muted, so the comp can still be changed.
- Harm: Glue refuses clips with a Take Volume / Pan / Pitch line; that must be said here too. Today it also removes the pieces it joined (muted clips stay): for step 3 they must be kept. Clips already in Melodyne must be left out and named.
- There already: Glue; Match's own takes. The smallest first step is one line: "only the first of 7 clips is tuned: glue them first".

### 5. Render window: "Also the instrumental and the a cappella" - MEDIUM
- Saves: 13 actions and three attended waits become 2 actions (the ticks are remembered) and one wait. Today: open, Render; mute the vocal folder, open, name, Render; unmute, solo, open, name, Render; unsolo, put the name back.
  Mistake avoided: the name field is remembered, so the next mix is called "... instrumental" when it is not put back; and a folder left muted.
- How: (1) two more ticks beside "Also an MP3". (2) Which tracks are the vocal: a folder or tracks chosen once per project (suggested by track name / icon, shown by name in the window). (3) The files get the same length, range and
  settings, names "... instrumental" and "... a cappella"; mutes and solos in the project are not touched.
- Harm: with master effects on, the two files do not add up to the mix (a compressor reacts to what is there): say so in the window. If the loudness target is on, each file gets its own gain: use the mix's gain for all three.
- There already: "Selected tracks as one mix", but without the master effects; stems; the queue; "Also an MP3".

### 6. R records onto the selected track when nothing is armed - SMALL
- Saves: 1 click per track, and the take that did not start (the singer is ready, the line says "Nothing is armed").
- How: (1) nothing armed + an audio track selected: it is armed and the recording starts. (2) The status line says "Recording onto Lead (Input 1)". (3) Something armed: exactly as now.
- Harm: a mistaken R on a finished track starts a recording. Record Safe (Cmd-click on R) blocks it, and with idea 1 nothing is lost. The message was added on purpose today (app-1-17): it stays for folders, buses and safe tracks.
- There already: `giveInputForArm` chooses the input.

### 7. A send added to all selected tracks - SMALL
- Saves: 2 actions per track: six backs to one reverb = 12, then 2 after they are selected.
- How: (1) several strips selected: "+" in Sends adds the send to each that does not have it. (2) The menu says "Send to bus (6 tracks)". (3) One undo step.
- Harm: a send put on more tracks than meant: the number in the menu's title, one undo.
- There already: faders, M, S and R act on the selection (`clickedWith`); Quick FX with Option adds a plug-in to all selected tracks; Paste Routing does it too, but replaces the outputs and all sends.

### 8. "Tighten to the Lead" for doubles - MEDIUM, ask him first
- Saves: for each double clip one round through the Match window (4+ actions, 1 wait); all doubles in one go, in the background.
- How: (1) select the doubles, choose the lead. (2) Only the timing part of Match to Reference is used (Gentle / Tight); the notes, the vibrato and the voice stay. (3) The result is a new take of each clip, the original one key away.
- Harm: an aligner for doubles existed and was taken out with the whole Vocal menu (WORKLOG 51); the reason is not written down. Quality: Match rebuilds the voice, so "timing only" must be measured against the dry double before it is offered.
  If he uses another tool for this and is content: do not build it.
- There already: Timing Off / Gentle / Tight in Match to Reference, one clip at a time.

### 9. "Check:" markers cleaned up in one go - SMALL
- Saves: 2 actions per marker (right-click, Delete); Match can leave up to 150.
- How: (1) the marker lane's menu gets "Delete the Check Markers (37)". (2) Matching the same clip again replaces its old ones instead of adding to them. (3) One undo step.
- Harm: a marker of his own whose name begins with "Check:" would go too: mark ours by a property, not by the name.
- There already: Option+. and Option+, step from marker to marker; Undo right after Match.

### 10. A name in the Startup window - SMALL
- Saves: no clicks (Cmd+S asks for the name later), but mistakes: until the first save the song is "Untitled", its place is a file in the temporary folder (`newProject`, Project.h:513), and File > Versions,
  the render queue and "Render into the project folder" do not work.
- How: (1) a "Name" field above Tempo in the New project card. (2) Filled in: the project is saved at once in the Projects folder and recordings go beside it. (3) Empty: exactly as now.
- Harm: empty project folders of songs that never came to be; a name in use must be asked about, never replaced.
- There already: the crash copy, "Recordings found", copying audio into the project at the first save. How an unsaved project comes back after a crash was not tried here.

First three if he wants only three: 1, 4, 6. They are small and stand in the middle of what he does daily.

## Remove or simplify

1. Comp Takes window: it is modal (`showInWindow`), so Space, zoom and the arrange are shut off while it is open; no playhead, no way to hear. Either a tool window with the transport and a playhead (small), or, better, once idea 2 is there,
   cycle takes laid out as rows on the track and this window gone: one way of comping, his own.
2. File menu: "Add to Render Queue (whole song)" and "(cycle range)" - the Render window's Queue button does both. "Open in Safe Mode" and "Plug-in Diagnostics" into Help. 23 entries become 19.
3. Quick Quantize to the Grid (5 entries) - the Audio Quantize window has strength and more. One entry with the last settings is enough.
4. Rebuild Song and Learn My Sounds: this work is on hold (user 2026-12-25 07:59). Out of the Action List until it goes on, the code stays.
5. Stem Splitter: he does not use it (user 2026-12-02). Out of the clip menu, kept in the Action List.
6. Action List: one line per drum style, 8 lines for four mix snapshots, 10 for five layouts. One line each with a small menu; old shortcuts must keep their numbers (ActionIds.h).
7. Render window: "Online render" is for one kind of faulty plug-in and "Wrap the tail" is for loops. Both under a small "More", so WHAT and WHERE are shorter and there is room for idea 5.

Looked at and not proposed: a retake key (with idea 1, R and R again is enough and loses nothing); render with Low Latency on (already handled, RenderDialog.h:1625); take ratings (he said not needed); breath tools or a Strip Silence window (Max Breath and the edge fades do it); anything for a pitch editor.
