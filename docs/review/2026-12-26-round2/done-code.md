# Round 2, code: what was done (branch fix-code)

Checked: syntax check only (syn_wt.sh, clean). The app was not built or run; nothing was heard. "Try" = the test by hand.

1 | fixed | the copies of Step Rack tracks get their steps in every pattern, in the same undo step (PatternModel::copyChannels); a pasted track's steps go into a pattern that is still there; fillClip leaves a clip alone when the pattern has no channel for its track; a new empty channel is made past Undo, so Undo of the first step still empties the clip | duplicate a rack track, click a step: the copy still plays; Undo the duplicate; delete the Drums folder, paste it back, click a step
2 | fixed | Glue keeps notes held over the clip's start (from there on); pedal, bend and controllers start with the value they have there (an aftertouch per key) | split a clip inside a long note, glue the right part with the next clip
3 | not mine | the MIDI fixer
4 | fixed | the clip goes to its own speed first (same part of the file, hits moved with it); tempo = file tempo x clip speed; bars and beats by the signature (tracked in 1/8 in 7/8); a tempo over 300 is halved | a dropped loop that follows the tempo in a project at another tempo > Tempo Detect; the same in 6/8
5 | fixed | Project::loadForRender (stored ID, live readers, wakePlugins, master 0 dB, sinc resampling, return order), used by the queue. Another file with the open song's ID gets a new one, so its opening does not clear the open song's frozen files | a song with a stretched clip and a frozen track: queue against the Render window, null test (NOT done here)
6 | fixed | a template carries its project, bus names and track IDs (MAXSOURCE in the .maxtrack); on load: sends to the bus of the same name, a return takes a free bus, keys and outputs only when they are in this project; what is left out is said. Older templates keep their send numbers and a note says to check them. Loading onto a bus keeps the bus's return. Paste Routing: buses by name. The menu asks for the track again by ID | template with a send to "Reverb" into a song where bus A is "Drums"
7 | not mine | the plug-in fixer
8 | fixed | no undo step from closing a plug-in window, Cmd+C on tracks, a plug-in dragged as a copy | move a third-party window, Undo something, close the window: Redo is still there
9 | fixed | Max Sampler counts in quarters (Motion in 6/8 and 12/8 sounds different now: right; x/4 as before) | 6/8, Motion on pitch
10 | fixed | openWhenReady stops when the project was closed | -
11 | fixed | the bar of the signature, a named undo step | 3/4, playhead in bar 3, Send to Arrange
12 | fixed | 20 - 300 from the engine in TempoEdit, used by the lane, the dialogs, Tempo Detect and Max AI | type 350: 300
13 | fixed | several solos come back with Exclusive solo on | snapshot with two solos
14 | fixed | gain and fades are in the merged file (32-bit float when it goes over 0 dB); reversed, warped or transposed clips are refused and it says so | merge two clips, one at -6 dB with a fade
15 | fixed | outside the edited range only the comp's own crossfades are made again | a hand fade between two pieces, then comp elsewhere
16 | fixed | no switching of idle tracks under a render | -
17 | fixed | Project::previousOf, used by Save, Save As over a file and the save when quitting (kept beside the file that is replaced) | Save As over an old song: Backups/<name>_previous.maxs
18 | fixed | quitting tells the jobs to stop and waits up to 8 s; if one goes on, the engine is not taken down under it (files and locks are left clean, the process ends) | quit while "AI: listening" runs
19 | fixed | Reset all keeps the AI key | -
20 | left | plausible only, "measure before changing": needs the Mac with a real buffer. The place: Job::take() waits for a filling that is under way and makes the stretcher when it had not started, on the audio thread. The other way (silence until it is filled) is worse to hear, so not without numbers
21 | fixed | a MIDI clip moves as one, as far as its highest / lowest note can; the status line says so | a chord near C8, up 5 times, Reset
22 | fixed | Cancel keeps the editor; an item "Editor 1: none" | -
23 | left to the MIDI branch | midi-33 has the same fix there (it would only make a merge conflict)
24 | fixed | None / the hardware output's name instead of "Master", in Routing, the strip, Track Manager and the inspector; the output menus of Routing and the strip are named undo steps; Routing's menu finds its window, project and track again | -
25 | fixed | "Save the project first ..." | the action on an unsaved song
26 | left to the MIDI branch | midi-8 (Project::eachSamplerFile). See "for the reviewer"
27 | left to the MIDI branch | midi-24
28 | part | removed: the old region inspector in the main window (the class stays: it is the Smart Inspector's model), the render window's unused "finished" page and RMS columns, setStep's copy of setStepNoRegen. Left: the readers of a clip as mono (the MIDI branch rewrites them around Tools::ClipPart; one reader after that merge); the three transient finders have different thresholds: one for all would move the hits of quantize, Flex and grooves in his songs
listen | fixed | MaxAI::Listen::render: side-chain keys, bus feeds (BusFeed) and tracks that play into another track (DirectOut), for listen, compare and learning sounds; the project is put back as soon as the render's graph is built | Max AI "listen" to a pad ducked by the kick

## For the reviewer
- Merge with fix-midi: two conflicts from here. glueMidi: keep the MIDI branch's `playedAt` lines and this branch's condition (`b1 <= from + 1e-6 || b0 >= to`, then `b0 = jmax (b0, from)`). The chord job: keep both (`running.reset()` before Jobs::finish, their captures in callAsync).
- After that merge: Step Rack sounds (the track's `maxSample` property) should be checked in Collect Media; MissingAudio::collect lists every place that names a sound.
- The MIDI branch's relinkSamplerMedia (sampler sounds found again in Audio) belongs into Project::loadForRender too: the queue opens a file without it.
- Tools::ClipPart has `reversed`, AudioToMidi::readUsed (also in fix-midi) does not use it: a reversed clip becomes MIDI read forwards.
- Seen beside it, not changed (it changes what plays): tracktion_MidiList.cpp 1911-1928 takes the FIRST controller value before a clip's start, not the last (a pedal pressed and let go before the cut stays down).
