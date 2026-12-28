# code10-1 - Main.cpp, first half, and the action / shortcut / mouse files (snapshot /home/claude/wt/read, 0.1.178)

Method: every line of the ranges below was read. Test program: /tmp/c10_1/t.cpp. The code under test was cut out of the snapshot's
Main.cpp with sed and linked with the engine objects of /home/claude/msbuild. The app itself was not run.
Counts: HIGH 0, MEDIUM 4 (3 CONFIRMED, 1 PLAUSIBLE), LOW 4.

## Findings

### c1-1 [MEDIUM] [CONFIRMED, program] Main.cpp:8407-8449 (fixMonoGlue, called from renderGlue 8510) - Glue throws away the right side of a mono clip's stereo effect
- Steps: a mono vocal with a stereo effect as Clip FX (Max Voice, or any external plug-in with a stereo output), cut in two, select both, Glue.
- Why: `isMono` looks only at the clip's file. The render has the clip's effects in it (`useClipPlugins = true`), and such an effect puts out two
  channels for a mono file (MaxVoicePlugin.h:94 returns 2; ExternalPlugin returns its output bus). `allMono` then writes the left channel alone.
  With mono and stereo clips mixed, line 8436 copies left over right in the same way. The original clips are replaced, so the loss stays unless undone.
- Measured: an effect that writes 0.5 into the right channel, two mono clips. Rendered: 2 channels, peaks 0.4 / 1.0. After fixMonoGlue: 1 channel, peak 0.4.
- Fix: a clip counts as mono only when its effects leave it mono:
  `auto isMono = [] (te::WaveAudioClip* c) { if (c->getAudioFile().getNumChannels() != 1) return false; int ch = 1; if (auto* l = c->getPluginList()) for (auto* p : *l) if (p->isEnabled()) ch = p->getNumOutputChannelsGivenInputs (ch); return ch == 1; };`
- Seam: Main.cpp:12435 (Stem Splitter's "as it sounds" render) uses renderGlue too, so it is given the left side only.

### c1-2 [MEDIUM] [CONFIRMED, program] Main.cpp:8748-8751 (cycleRangeFromSelection) - after a change of time signature, P and Cycle make a range that is not on the bars
- Steps: 5 bars of 4/4, then 3/4. Playhead in bar 6, nothing selected; P, or the Cycle button when there is no cycle yet.
- Why: `floor (beats / bpb) * bpb` counts bars of the present signature from the start of the song. Tools::barAt was made for this and is used elsewhere
  (showPianoForSelection 7767, Arrange.h:4926); this place was left.
- Measured, playhead at bar 6 beat 1.5: P gives bar 5 beat 3 to bar 6 beat 2; Cycle gives bar 5 beat 3 to bar 9 beat 2.
- Fix: `auto bar = Tools::barAt (ts, tr.getPosition()); double a = bar.start, z = bar.end; if (allowCurrentLoop) for (int i = 0; i < 3; ++i) z = Tools::barAtBeat (ts, z).end;`
  `return { ts.toTime (te::BeatPosition::fromBeats (a)), ts.toTime (te::BeatPosition::fromBeats (z)) };`

### c1-3 [MEDIUM] [CONFIRMED, program] Main.cpp:5908-5917 (templateStateOf) - a folder saved as a track template takes the clips of its tracks with it
- Steps: select a folder with tracks in it, Save Track as Template, Insert as a New Track (also in another project).
- Expected: "plug-ins, sends and settings are kept, clips are not" (the dialog's own words). Happens: the inserted folder brings the old clips, pointing at the old project's audio.
- Why: only the track's direct children are looked at; a folder's tracks are children with clips of their own.
- Measured: a folder with one track and one clip: clip nodes are still in the template state; a plain track with two clips: 0. (The insertion itself was not run.)
- Fix: go down into child tracks: before the type test, `if (te::TrackList::isTrack (v.getChild (i))) { strip (v.getChild (i)); continue; }` with the loop as a recursive `strip (ValueTree)`.

### c1-4 [MEDIUM] [PLAUSIBLE, read in both places, not run] Main.cpp:5822 (writeMidiFile) - Export MIDI loses the pedal, bend and controllers that stand at a trimmed clip's start
- Steps: a MIDI clip with the pedal pressed (or pitch bend / CC set) in bar 1, split at bar 2 with the pedal still down, export the right part.
- Why: an event before the clip's start is skipped (`b < clipStart - 1.0e-6`; the `jmax (clipStart, b)` after it has no effect). The engine sends the
  values in force at the start (tracktion_LoopingMidiNode.cpp:155-208, 535; tracktion_MidiList.cpp puts earlier events at 0), and glueMidi does so since code-2.
  The same rule is kept in Glue and not in Export (main-8 / midi-12 half done).
- Fix: as in glueMidi: keep the last event before clipStart per (type, note for aftertouch), write each at `ticks (clipStart)` before the clip's own events.

### c1-5 [LOW] [CONFIRMED, program] Main.cpp:209 (FreezeTrail::Watch::run) - a freeze that was sampled is not written to freezes.log, or with the wrong length
- Why: the thread waits in `waitForProcessToFinish` while macOS's sampler runs (2 s and more). At the next look `now - lastTick > 1500` takes that for "the Mac slept",
  sets `beat = now` and ends the stall.
- Measured with a stand-in sampler of 2.3 s: window held 3 s: a report file, no line in the log; held 6 s: the line says "froze 2.0 s".
  When a second stall is seen within 20 s, the line names a report file that was not made.
- Matters because freezes.log is what freezes are judged by: the sampled ones are missing or look short.
- Fix: after the `if (p.start (...)) { ... }` block, `lastTick = Time::getMillisecondCounter();`.

### c1-6 [LOW] [PLAUSIBLE] Main.cpp:6316 (collectThen) - a collect asked for while another is copying is dropped without a word
- Steps: save a project with much outside audio; while it is being copied, Save As into another folder, or File > Collect Media.
- Why: with no `then`, `if (collectRunning) { ...; return; }` remembers nothing. After Save As the running job finds `project.getFile() != pf` and does nothing, so
  the new folder gets its audio only at the next save. Collect Media never gives its answer.
- Fix: a member `bool collectAgain = false, collectAgainAsked = false;` set there; in `always`, after `collectRunning = false`, start `collectThen ({}, asked)` once on the message queue (callAsync, so `done` runs first).

### c1-7 [LOW] [PLAUSIBLE] Main.cpp:7474 and SettingsCore.h:224 - Import settings takes the shortcuts over by a shorter way than the program's start and Import key map
- Why: both others call `ActionIds::ownKeysFirst` after `restoreFromXml`; the listener does not, so a file from an older version can leave one key on two commands and the
  standard one may run. Also `besides()` carries the key map but not "quickMacros": on another Mac a macro's shortcut arrives without its macro and does nothing.
- Fix: in the listener, `ActionIds::ownKeysFirst (*commands.getKeyMappings(), commands, *xml);` after restoreFromXml; add "quickMacros" to `besides()` and call
  `commands.registerAllCommandsForTarget (this)` in the listener before restoreFromXml.

### c1-8 [LOW] [PLAUSIBLE] Main.cpp:8120-8139 (playTestTone) - Test tone pressed again within 1.3 s is cut off
- Why: the first press's timer takes the callback away in the middle of the second tone.
- Fix: in the timer, `if (sp->testTone.left.load() > 0) return;` before removing; the second press's own timer then removes it.

## Checked and found right
- ActionIds: the table has 122 names; the 4 actions outside it that are written out in buildExtras get different numbers (hash computed), so no collision among those. Index 38 is Auto FX, as line 581 expects.
- No fault found by reading: migrating the old numbers, the order of the start-up calls, macro numbers after deleting; bounceInPlace's switched-off plug-ins are put back; mouse table resolve / TableSlider.

## Read
| file | lines | what it is |
|---|---|---|
| Main.cpp | 1-841 | includes, commands, crash and freeze reports, the main window's constructor and its links |
| Main.cpp | 5744-7777 | MIDI export, Space, templates, missing / unused audio, collect, bounce, Auto FX, settings links, paint, layout, panels |
| Main.cpp | 7969-8796 | rack, Quick FX / Actions, test tone, start from files, quantize, glue, background jobs, AI commands, cycle |
| ActionIds.h | 1-135 | lasting numbers of the actions, migration |
| ActionList.h | 1-634 | KeyImport, ContextKeys, the Action List (there is no KeyImport.h: it is in here) |
| QuickActions.h | 1-407 | macros, macro editor, palette |
| ShortcutSheet.h | 1-172 | the shortcut sheet |
| Handling.h | 1-158 | wheel, fine drag, Esc in a drag, controller undo steps, keyboard focus |
| MouseActions.h | 1-438 | mouse action table, its window, the table slider |

Skipped as told: Main.cpp 842-5743 (screenshot / test hooks; only its first 20 and last 45 lines seen) and 7778-7967 (monkey test).
Compared with the earlier reports by searching them for each subject: none of the eight was found there; c1-4 is what main-8 / midi-12 and code-2 left over.
