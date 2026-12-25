# done - session (project life, saving, recording, undo)
Checked with the syntax check only (app and engine: SYN_END). Nothing was built or run: every "by hand" below is still to be done on the Mac.

number | verdict | what was changed | by hand
---|---|---|---
session-1 | fixed | A song from a template, Save As and Save New Version get a project ID of their own; the frozen files are copied along; if they cannot be copied, or the save fails, the old ID stays. Not healed: files that share an ID already, until saved under another name (which song a frozen file belongs to is not recorded) | freeze a track in v01, Save New Version, change + freeze again, open v01: its own sound
session-2 | fixed | The reason why nothing can be recorded is shown and REC does not start; also when the pre-roll had moved the playhead, and when Punch is on and the song is already past the range (ended as a silent clip) | arm a track in a project on a read-only disk image, press R
session-3 | fixed | Audio and MIDI recordings keep the cycle / punch they began with and are cut by it; the playhead keeps that cycle until the stop; cycle button, P, marquee to cycle and the ruler say "Stop the recording first". Other ways to switch the cycle (LCD field, controllers, Max AI) stop the take and keep it whole | record with the cycle off, press L: the take goes on
session-4 | fixed | The crash bar goes after any choice, and once this run has written its own recovery copy; its buttons ask about unsaved work | after a crash choose New Project, work, File > Startup Window: no bar
session-5 | fixed | Restore, Safe mode and backups look for the audio at the song's own place also when it is not there; the song keeps its name; "The project's drive is not there" [Try again] [Open without audio] [Cancel]; missing files are said | kill the app with a song on T9, unplug, start, Restore
session-6 | fixed, more than asked | Undo / Redo / history / Delete Track are refused during a recording (Edit::undo would have undone the take just made). A take whose track is gone keeps its file and says where. Also found: plugging in a MIDI keyboard, or losing the audio device, during a take discarded it and DELETED its file: MIDI changes now wait for the stop, a device change makes the clip first, teardown never deletes a file with sound | plug in a USB keyboard while recording; pull the interface while recording
session-7 | fixed | A failed write and a file that is gone are both said | record to a USB stick, pull it
session-8 | fixed | "Save failed" for Save As | Save As into a read-only folder
session-9 | fixed | No double first take, one pass = no takes, the last full pass plays; pieces are checked on the disk before the original is cut; when they cannot be written the whole recording stays in one clip | cycle, 3 passes: "take 3/3"
session-10 | fixed (cause was another one) | The recording did begin at the cycle's start, but with silence for all passes played before, as empty takes; now it begins with the present pass. A second track armed during a cycle recording did have the described fault: fixed | play the cycle twice round, press R in the middle, 3 rounds
session-11 | fixed | No pre-roll with the cycle on | pre-roll 1 bar, cycle on, record
session-12 | fixed | Files are also looked for at the places the song had before Save As; such paths are written whole into the next save | the steps of the finding, then save and reopen
session-13 | fixed | Low Latency writes past Undo | Low Latency on, off, Cmd+Z
session-14 | fixed | A / B is no Undo step | the steps of the finding
session-15 | fixed | Save in "Save changes?" collects too, and waits for it | drop a file from Downloads, Cmd+Q, Save
session-16 | fixed; samplers: midi-8 | The project is saved first, files are copied in the background, then the clips point to them and it is saved again; no Undo step, Redo stays; no half copies; failures are listed. Sampler sounds are the other fixer's: collectMedia() still walks everything at once, so his lines work there as they are | drop 40 stems, Cmd+S, keep working; the same onto a nearly full drive
session-17 | fixed | Back Up Now says what happened; a failed automatic backup is said once per outage and made again | unplug the drive, Back Up Now
session-18 | fixed | Only this song's backups are listed; a failure is said | Song and Song-v02 in one folder
session-19 | fixed | Templates and track templates ask before replacing; an empty project template name is asked again; failure is said | save a template twice under one name
session-20 | fixed | Only the inserted names are cleaned, not the whole path | record in ".../Song #2/"
session-21 | fixed | The keyboard follows after the recording; an armed instrument is armed again when it is selected again | the steps of the finding
session-22 | fixed | Quit closes dialogs and boxes, then asks; the save question comes to the front | Undo History open, Cmd+Q
session-23 | fixed | While an Intel plug-in's window is open the window reads all knob moves, so begin and end are not lost | play, turn a knob, Cmd+Z
session-24 | fixed | Unsaved Backups are in the Backups tab | -
session-25 | fixed | Hint text, Return and Esc in the search, .maxs drop, true sample rate, projects on a drive that is away shown grey, Esc closes | -
session-26 | fixed | Track template, plug-in copy, routing copy; also saving an FX chain and a preset | undo something, copy plug-ins, Redo is still there
session-27 | fixed | Safe Mode on a copy saves over its project, or is untitled; not during a render | -
session-28 | fixed | A file of 0 bytes is refused, with where the backups are | -
session-29 | fixed | A failed save of a song that was given up does not mark the next quit | -
session-30 | fixed | The file's date is looked at once a second | change a clip's file in the external editor
session-31 | fixed | Finder open closes the boxes first; the track template box holds an ID, not the track | -
session-32 | fixed | New: File > Find Missing Audio (and from the message at opening): find in a folder in the background, or locate one file (also renamed; its neighbours are found beside it); clips, takes, Max Sampler, sampler and Step Rack sounds; one Undo step. New file src/MissingAudio.h | rename a sample folder, open the song, Find them
session-33 | fixed | Undo History is a tool window (the arrange works beside it); names for all steps listed, also for a recording, plug-in remove / move, FaderPort mute / solo, rack | -
session-34 | fixed | Save As opens in the song's folder | -
