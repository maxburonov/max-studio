# Fixed: code10-5.md (fixer c5, branch fix-c5, 2026-12-26)
Method: read and changed in the code, syntax check of Main.cpp (syn_wt.sh). The engine file changed was compiled and run in the tester's program (1: real code; 2 and 3: the new lines copied into it). The app was not built or run.
number | state | what was changed | by hand

- c5-1 | fixed, shown by the program (temp_Take_1 / preview_Take_1: deleted before, there after) | the clean-up at quit leaves every file with "_Take_" in its name alone, whatever its age. No folder of its own for unsaved songs: the finding is closed without it, and it would move where recordings are looked for after a crash | new song, track "temp", record, quit without saving, start: the wav is still in the Temporary folder
- c5-2 | fixed, shown by the program | RenderDialog::PluginsOff takes the Low Latency mark away for the render and puts it back; Bounce in Place uses it too | Low Latency on, limiter on the master, render without master effects: no limiting in the file, and the limiter returns when Low Latency goes off
- c5-3 | fixed, the check shown by the program | the track's copy of the path follows when a sound is collected or found; older projects are put right when opened; Find Missing Audio asks the sampler only | Step Rack sample from another drive, save, unplug, open: no message
- c5-4 | fixed (the address was the same 3 of 3 again, so it is not used any more) | a serial that goes up with every project | Copy routing in A, open B, paste: sends as from another project
- c5-5 | fixed | the write is checked, a cut-off copy is removed, the clip is not touched, every failure is said. The same fault mended in Glue (mono pass), Merge to Stereo, Stem Splitter and Auto FX files | nearly full drive, long clip, Open in external editor: a message, the clip plays on
- c5-6 | fixed | before "Save changes?" the write that runs is waited for (at most 20 s); failed or not done = not saved | Cmd+S on a full drive, at once Cmd+Q: the question comes
- c5-7 | fixed | a take that runs when the copying ends is stopped into a clip and saved; what was changed meanwhile is saved without any clip re-pointed; during a render it waits for its end | Save on quitting with much audio elsewhere, record meanwhile: the take is in the project
- c5-8 | fixed, one part only said | files the song used when opened or at any save of this session stay while there is something to undo or redo; the project is looked at again before the move; the dialog says that Undo brings a clip back without its sound. Not seen: an old file imported and deleted again between two saves (it goes to the Trash, not away) | delete a clip with an old file, Clean Unused Audio: it is not in the list
- c5-9 | fixed | names kept in the settings ("midi.off") | switch an input off, change the buffer, restart: still off
- c5-10 | fixed in five of six places | Project::saveAndWait(). RenderDialog run() left as it is: it renders the open song, not the file, and the failed save is said by itself | full drive, Add to Queue: "Not added"
- c5-11 | fixed | "Failed: not encoded, kept as ..." | -
- c5-12 | fixed | the template gets picture and facts of the song as it is now | save a template from a new song: its card has a picture
- c5-13 | fixed | "This project is not there (is its drive plugged in?)" | -
- c5-14 | fixed | the list and "Add" are refreshed | -
- c5-15 | fixed | sampler, Max Sampler and Step Rack sounds that are gone are taken from that project's Audio folder | move a project's folder, import a sampler track from it: it sounds
- c5-16 | fixed | says that the save failed | -
