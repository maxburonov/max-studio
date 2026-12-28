# render-settings - render, queue, bounce / glue / freeze, stem splitter window, settings, audio device, import, unused audio, stream
Method: every line of the files in the area was read, each control followed into the engine code. Nothing was built or run. "Confirmed" = the way is proved by the lines quoted.
Engine paths are under tracktion_engine/modules/tracktion_engine/.

# Part 1 - findings

### render-settings-1 [HIGH] [CONFIRMED] RenderDialog.h:1263, Main.cpp:6161, tracktion_AudioTrack.cpp:1114 - a side-chained effect gets no key signal in stems, "Selected tracks as one mix", Bounce in Place and Freeze: the ducking is gone from the file
- Steps: a bass (or an FX bus) with a compressor keyed by the kick. Render "Stems: every track", or bounce / freeze the bass. The file has no ducking; the mix has.
- Why: the key travels through a SendNode that is made only while the SOURCE track's node is built (tracktion_EditNodeBuilder.cpp:1696) and is read by a ReturnNode (:1304). `createNodeForEdit` skips every track that is not in `allowedTracks` (:2217). The render asks for the one track (plus folders); `BusFeed` adds only tracks with aux sends. So the return has no sender = silence.
- Fix: in BusFeed collect the key tracks too. Before `if (buses.empty()) return;`: for each track in `in`, for each enabled plug-in, `if (auto id = pl->getSidechainSourceID(); id.isValid()) keys.insert (id)`; leave early only when `buses` AND `keys` are empty. In the loop: `if (keys.count (all[i]->itemID)) feeds = true;`, and collect the keys of every track added. A key track that is not in `tracks` gets its output silenced like any feeder ("(none)" becomes a SinkNode, so it still runs). `isBus` must be set only when a return was found, or the error text at :1316 is wrong. Bounce in Place: use the same BusFeed (`p.tracksToDo = only | feed.extra`) and add the key track's clips to `p.allowedClips` when clips were chosen. Freeze: `trackNum` needs the same in `freezeTrack()`.

### render-settings-2 [HIGH] [CONFIRMED] ImportProject.h:348 / Clipboard.h:230 - imported tracks connect to the wrong buses and the wrong tracks of the open project
- Steps: project A: vocal, send to its reverb (bus 1). Project B: bus 1 = delay. Import the vocal (and the reverb) from A. The vocal goes into B's delay; with the reverb bus imported too, both returns play both projects' sends. A track routed into a group by its output lands in whatever track has that NUMBER in B, even when its own group was imported.
- Why: `doImport` and `pasteTracks` change only item ids (`remapIDs`). `busNum` of sends / returns stays; every project numbers buses from 0 (ChannelStrip.h newBus). Output routing is the text "track N" and is resolved by track number (tracktion_TrackOutput.cpp:56-66). `sidechainSourceID` of a track that was not imported stays and can match another track here (the fault fixed for chains on 24 Dec, plugins-13). Bus names are not brought either, so newBus sees the number as free and uses it again.
- Fix: in pasteTracks, when the source is another project (always for import): (1) collect the bus numbers used in the root; map each to the first number with an empty `getAuxBusName` and no return in the open project; write it into every AUXSEND / AUXRETURN `busNum`, and set the bus name from the return's track name. A send whose return is not imported: keep it only if B has a bus of the same name, else remove it. (2) before remapIDs, translate "track N" in OUTPUTDEVICES/DEVICE to the source track's id; after inserting, set it to the new track, or to the default output if that track was not imported. (3) remove `sidechainSourceID` values that are not in `ids`.

### render-settings-3 [HIGH] [CONFIRMED] UnusedAudio.h:75 / Main.cpp:5941 - "Clean Unused Audio" offers the finished renders of the project for the Trash
- Steps: Render with "Project folder" chosen (it writes into <project>/Renders). Two days later: File > Clean Unused Audio. All masters and stems are listed as "used by no project file"; Move to Trash takes them.
- Why: `scan` walks the whole project folder recursively and skips only "/_to_delete" and dot files. A render is never referred to by a project. The list shows 40 names at most, so they are easy to miss.
- Fix: in `scan`, line 77: also skip files inside `folder.getChildFile ("Renders")` (`f.isAChildOf (renders)`); better, clean only "Audio", "Audio Files", "Recorded", "Bounced" and other folders the app writes takes into. Say in the text: "Renders are never touched".

### render-settings-4 [HIGH] [CONFIRMED] Main.cpp:11831 - the Stem Splitter separates the raw file, not the clip as it plays: wrong pitch, wrong timing, wrong level
- Steps: drop a loop that follows the tempo, or stretch a clip, or use Word Stretch, or set the clip gain / transpose; then Stem Splitter. The stems do not match the original.
- Why: `readStereo (c->getOriginalFile(), offset, length, speedRatio)` reads the file faster or slower by plain resampling (`step = sr * speed / rate`, NeuralModels.h:489), so a stretched clip changes pitch. Stretch markers, transpose, clip gain, reverse and loops are not looked at (a looped clip stops at the end of the file).
- Fix: render the clip first the way Glue does (Renderer::Parameters with `allowedClips = { c }`, `usePlugins = false`, `useClipPlugins = true`, HeardAlone, 32-bit) to a temporary file and separate that from offset 0 at speed 1. At least when `speedRatio != 1`, autoTempo / autoPitch, looping, reversed, warped, transposed or gain != 0.

### render-settings-5 [HIGH] [CONFIRMED] RenderQueue.h:208 - "Render all" renders the last SAVED file: changes made since are missing, and nothing says so
- Steps: add a piece to the queue (this saves). Turn the vocal up 1 dB, do not save. Render all: the file has the old level, status "Done".
- Why: `te::loadEditFromFile (project.engine, j.project)` reads the disk; runJobs never looks whether `j.project == project.getFile()` has unsaved changes. The window's own hint ("mark the next place, add again") invites exactly this way of working.
- Fix: at the start of runJobs: if any chosen job is of the open project and `project.hasChanged()` (Project.h:830), save first: `if (! project.save()) { status "Could not save"; return; } project.waitForWrites();`.

### render-settings-6 [MEDIUM] [CONFIRMED] SettingsCatalogue.h:455 / SettingsCore.h:193 - "Use this project's settings for new projects" does nothing for new projects and changes the sound of old ones
- Why: the only project setting is `mix.panLaw`. saveProjectAsDefaults writes the global `mix.panLaw`; a new project takes `new.panLaw` (Project.h:289). The global `mix.panLaw` is what projects WITHOUT a value of their own (older ones) play with, so their mix changes.
- Fix: in saveProjectAsDefaults: `set (d.key == "mix.panLaw" ? "new.panLaw" : d.key, value)`.

### render-settings-7 [MEDIUM] [CONFIRMED] SettingsCore.h:177-187 - resetting Pan law in one project removes the app-wide law too, so older projects open with 0 dB
- Steps: global Pan law = -3 dB; open a project that has its own value; press the reset arrow. `Settings::get().removeValue (key)` runs before the project branch: the global value is gone. Every project without a value now plays with the default 0 dB.
- Also: `isDefault` returns false whenever the project has a value, and reset gives it a value again: the blue dot can never go out, in any new project.
- Fix: `if (hasProjectValue (key)) { ...as now...; changed (key); return; }` first, then the global part. In isDefault: for "mix.panLaw" with a project value return `get (key) == get ("new.panLaw")`.

### render-settings-8 [MEDIUM] [CONFIRMED] RenderQueue.h:224 - Cancel stops only the running piece; the queue goes on with the next
- Why: "Render cancelled" is stored as "Failed: Render cancelled" and the loop continues. Ten pieces = ten cancels.
- Fix: after the status line: `if (err == "Render cancelled") { jobs.getReference (idx).status = {}; break; }`.

### render-settings-9 [MEDIUM] [CONFIRMED] RenderQueue.h:224 + 74 - a queued piece overwrites a file that was rendered after it was queued
- Steps: Add to queue ("Song cycle.wav" does not exist yet). Press Render in the same window: "Song cycle.wav" is written. Later Render all: the queue replaces that file without a word.
- Why: the name is checked against the disk only in addPiece; `RenderView::render` deletes an existing target (RenderDialog.h:519).
- Fix: in runJobs, when the job was not "Done" before and `j.output.existsAsFile()`: `j.output = dir.getNonexistentChildFile (stem, ext, false)`.

### render-settings-10 [MEDIUM] [CONFIRMED] RenderQueue.h:222 - a project without its own pan law is rendered with the law of the project that is open
- Why: `if (ps.hasProperty (...)) setDefaultPanLaw (...)`, no else: the law of the open project stays. Opened normally such a project uses the global value.
- Fix: `else te::setDefaultPanLaw (Prefs::panLawFor ((int) Prefs::S().getGlobal ("mix.panLaw")));`

### render-settings-11 [MEDIUM] [CONFIRMED] RenderDialog.h:1266 - "Master effects" off also removes the master fader; for stems the switch does nothing
- Why: `useMasterPlugins = false` skips the master plug-ins, the master VOLUME (and its automation) and the master fades (tracktion_EditNodeBuilder.cpp:1956-1979, 1988). A master fader at -4 dB: the file is 4 dB hotter than expected and may clip. For source 1-3 the value is ignored (`j.master && o.masterFx`) but the switch looks active.
- Fix: keep `useMasterPlugins = j.master` and, when off, disable the plug-ins of the master list for the render as bounceInPlace does with `off`. `masterFxT.setEnabled (sourceBox.getSelectedItemIndex() == 0)` in updateSummary.

### render-settings-12 [MEDIUM] [CONFIRMED] RenderDialog.h:1255 / 1273 - normalise and trim work on each stem by itself: the balance and the common start of the stems are lost
- Steps: Stems + "-14 LUFS": the hi-hat and the vocal both come out at -14. Stems + Trim: each file starts at its own first sound, so they do not line up in another session. No warning.
- Fix: for source 1 and 2: `opts.level = 0; opts.trim = false;` in run(), add a note ("Stems keep their level and start"), and show the two controls disabled.

### render-settings-13 [MEDIUM] [CONFIRMED] Main.cpp:6158 - the bounce's "tail in the file" stops at the first quiet block: later delay echoes are cut
- Why: `endAllowance` ends the render at the first block under -70 dB after the range (tracktion_NodeRenderContext.cpp:371, block = the device buffer, about 10 ms at 512). A 1/4 delay on a short word has such gaps. RenderDialog.h:1251 describes the same fault and works round it; the bounce does not. "Wrap the tail" (RenderDialog.h:1254) still has it too.
- Fix: bounce: `p.time = range.withEnd (range.getEnd() + 10 s)`, no allowance, then cut the silence at the end of the file. Wrap: render the longer range and fold in finishFile.

### render-settings-14 [MEDIUM] [CONFIRMED] tracktion_AudioTrack.cpp:1093-1136 - freezing a track in a muted folder makes a silent freeze and leaves the track itself muted
- Why: `shouldBeMuted = isMuted (true)` includes the folder; `setMute (false)` clears only the track, so the render is silent; after it `setMute (shouldBeMuted)` writes the FOLDER's mute into the track. Unmute the folder: the track stays mute.
- Fix: `const bool shouldBeMuted = isMuted (false);` and hold the parents in a ScopedTrackSoloIsolator, as HeardAlone does.

### render-settings-15 [MEDIUM] [CONFIRMED] Main.cpp:11920 - Undo of the Stem Splitter leaves the original track muted
- Why: `src->setMute (true)`: the mute has no undo manager (`muted.referTo (state, IDs::mute, nullptr)`, tracktion_AudioTrack.cpp:111). Cmd+Z removes the stems; the song is silent there. It also mutes every other clip on the track.
- Fix: mute only the clip: `wc->state.setProperty (te::IDs::mute, true, &edit.getUndoManager());` and say "the original clip is muted".

### render-settings-16 [MEDIUM] [CONFIRMED] AudioDevicePanel.h:165, 180 - buffer sizes that do not fit are left out without a sign: 1024 and 2048 are missing at the window's normal size
- Why: `if (ch.r.getRight() <= a.getRight()) chips.push_back (ch)`. At the default width 880 the chips have 219 px (880 - 36 - 4 - 8 - 44 = 788; less 331, 28 and 210). 32 / 64 / 128 / 256 / 512 fill about that much, so 512 is at the very edge (it depends on the font), and 1024 / 2048 never fit. The user cannot raise the buffer for a heavy mix, and may see no size lit.
- Fix: put the latency text under the helps line and drop `ba.removeFromRight (210)`; let addRow shrink the gaps, or use a ComboBox when they do not fit. Never drop the one that is on.

### render-settings-17 [MEDIUM] [CONFIRMED] SettingsCore.h:230-243 - "Import settings" says "N settings imported", but many do not act until a restart
- Why: importFrom calls applyAll (only Def.apply) and sendChangeMessage (only the Settings window hears it); the `listen (key, ...)` functions are not called. Affected: view.follow, track.height, edit.snap, edit.grid, tooltips.*, masterVisible, tempoAtBottom, clips.layer, rec.bits, kk.on, fp.on, view.scrollInPlay, plugins.prefer.
- Fix: after applyAll: `auto copy = listeners; for (auto& l : copy) l.fn();`.

### render-settings-18 [MEDIUM] [CONFIRMED] SettingsCatalogue.h:295 / RenderDialog.h:956 - Settings > Render folder has no effect while "Project folder" is chosen, and its help is false
- Why: `target()` takes the project folder when `render.intoProject` is on; that switch is not in Settings. "empty: next to the project" is wrong: empty = Music/Max Studio/Renders (RenderDialog.h:739).
- Fix: `d.apply` cannot be used (it runs at every start); add a toggle "Render into the project's Renders folder" (`render.intoProject`) above it, make the folder row `unavailable` while it is on, and correct the help.

### render-settings-19 [MEDIUM] [CONFIRMED] Main.cpp:15385 - "Save the project before rendering" saves when the window OPENS, not when Render is pressed
- Why: the window is not modal and stays open while the song is edited; run() does not save. "So the render always matches a saved version" is not true. "Render selected clips..." (Main.cpp:279) skips it completely.
- Fix: move the line into `RenderDialog::run()`: `if (Prefs::flag ("render.saveFirst") && project.hasFile()) { project.save(); project.waitForWrites(); }`.

### render-settings-20 [MEDIUM] [CONFIRMED] Main.cpp:14580 / Dialogs.h:30 - "Render selected clips..." does nothing new when the Render window is already open
- Why: showToolWindow deletes the new content (where showEachSelectedClip was called) and brings the old window forward, still on "Song". Pressing Render then renders the whole song. The same with "Track header buttons..." when Settings is open.
- Fix: before creating: find the tool window "Render", take its RenderDialog by dynamic_cast on `getContentComponent()`, call showEachSelectedClip(), toFront. The same for SettingsWindow::showGroup.

### render-settings-21 [MEDIUM] [CONFIRMED] Main.cpp:6197 / Project.h:1278 - a bounce or a glued clip gets a 5 ms fade in: the first kick of a bounced loop is softened
- Why: AutoFades gives a fade in to every new audio clip of 1.5 s or more. A MIDI drum loop starts exactly on its first hit. The user objected to this softened kick on 2026-12-14; only short one-shots were exempted.
- Fix: after insertWaveClip in bounceInPlace and placeGlue set `state.setProperty ("maxNoAutoFade", true, nullptr)`; in the async part of AutoFades return when it is set (it runs a message later, so the mark is there).

### render-settings-22 [MEDIUM] [CONFIRMED] Clipboard.h:201 - tracks imported at another tempo: MIDI clips are cut or have gaps
- Why: clips keep start and length in seconds; the notes are in beats. From 140 to 120 BPM a 10 s clip holds 23.3 beats and shows 20: the last notes are gone. pasteClips has the cure (keepBeats, 24 Dec), pasteTracks and Import do not. With "Import project settings" only the FIRST tempo and signature come: a tempo change later in the song is lost, although the label says "tempo".
- Fix: in pasteTracks, when no settings are taken, for each musical clip: `start, length, offset *= sourceBpm / targetBpm` (constant tempo) or through beats. Label: "(first tempo, signature, key)" or copy the whole TEMPOSEQUENCE into an empty project.

### render-settings-23 [MEDIUM] [CONFIRMED] JobProgress.h:211 - while any job runs, the whole main window is drawn again 30 times a second
- Why: the overlay covers the window (Main.cpp:7131) and its timer calls `repaint()` for all of it whenever a job has progress or a stripe. Being see-through, everything below is drawn too - during a five-minute stem split, while playing.
- Fix: repaint only the boxes: `for (auto& b : oldBoxes) repaint (b.area.expanded (8)); for (auto& b : boxes) repaint (b.area.expanded (8));` (also in mouseMove / mouseExit).

### render-settings-24 [MEDIUM] [PLAUSIBLE] RenderQueue.h:208 - the queue does not notice plug-ins or audio files that did not load
- Why: a normal open retries failed plug-ins and warns about missing audio (retryUnloadedPlugins, warnMissingMedia). The queue loads the file itself and renders at once; a plug-in with `isMissing()` or `isInitialisingAsync()` is simply not in the sound, status "Done". Not proved on a real plug-in.
- Fix: after the load, wait (dispatch loop, up to 20 s) while any ExternalPlugin isInitialisingAsync; if one isMissing or a clip's file does not exist: status "Failed: <name> not loaded".

### render-settings-25 [MEDIUM] [CONFIRMED] RenderDialog.h:996 - a muted track in "Stems: selected tracks" gives a silent file and no word
- Why: only mode 1 leaves muted tracks out and names them; modes 2 and 3 take the selection as it is.
- Fix: in run(), for every source: put the muted names into notes, and skip them in mode 2.

### render-settings-26 [LOW] [CONFIRMED] RenderDialog.h:1243 - "32 float" with AIFF or FLAC writes 24-bit
- The segment stays lit and the size estimate counts 32 bit for AIFF. Fix: disable that cell for these formats, or a note in the summary: "AIFF / FLAC: 24-bit".

### render-settings-27 [LOW] [CONFIRMED] RenderDialog.h:1100 - in the stems modes, selecting other tracks does not refresh the file count and names
- currentRangeKey has the clips and ranges, not the tracks. The render itself is right. Fix: append the ids of `sourceTracks (mode)` to the key.

### render-settings-28 [LOW] [CONFIRMED] RenderDialog.h:1053 - "Clips" with no clip selected renders the whole song
- "Selection" without a selection takes the cycle in the same silent way (:1034). Fix: return no range ("Nothing to render in this range" exists already), or say it in rangeText.

### render-settings-29 [LOW] [CONFIRMED] RenderDialog.h:403 - Esc and the red button do nothing while a render runs
- closeButtonPressed resets `kept()`, which is empty until the end. Fix: call `view->onCancel` there while rendering, and handle Escape.

### render-settings-30 [LOW] [CONFIRMED] RenderQueue.h:223, 236 - the queue drops the notes about clipping and loudness, and always opens Finder
- `notes` is a local that nobody reads; `render.reveal` is not asked. "Render selected" with nothing selected and "Render all" with all done do nothing without a word. Fix: status "Done - clipped" from notes; `if (Settings::get().getBoolValue ("render.reveal", true))`; disable the buttons.

### render-settings-31 [LOW] [CONFIRMED] SettingsCatalogue.h:431 - "Export settings: every setting ... to move to another Mac" leaves out keyboard shortcuts and own track colours
- They are in "keyMappings" and "palette.custom", which are not Defs. Fix: add these two keys to exportTo / importFrom (and restoreFromXml after the import), or say what is not in the file.

### render-settings-32 [LOW] [CONFIRMED] SettingsWindow.h:656 - "Reset this page" on Shortcuts promises "every setting goes back to its default" and changes nothing
- The page is one embedded panel; resetSection only touches Defs. On Max AI the same button erases the API key without a backup. Fix: hide the button on pages with embeds only; leave out ai.apiKey.

### render-settings-33 [LOW] [CONFIRMED] SettingsCatalogue.h - descriptions that do not tell the truth
- edit.snap / edit.grid: "new projects start with": in fact they change the current view at once and are read at the start of the app; a new project does not reset them. render.pattern: $bpm and $key work too but are not listed. ui.textSize, perf.neuralEngine, ui.fastDraw need a restart but have no "after a restart" tag (restart = false), while the footer says "Changes apply at once". recent.count: the menu shortens only when the next project is opened.
- Fix: the texts; `d.restart = true` on the three; cut the list in getRecent().

### render-settings-34 [LOW] [CONFIRMED] ChannelStrip.h:2339, Main.cpp:386 - "DIM lowers by" and "Low Latency bypasses more than" do not act while DIM / Low Latency is on
- Both are read only when the button is pressed; the DIM tooltip always says 20 dB. Fix: listen to the two keys and set again when on; build the tooltip from the setting.

### render-settings-35 [LOW] [CONFIRMED] Main.cpp:7643 - the recording bit depth is not given to an interface that is connected later
- applyRecordingBits runs at the start and when the setting changes; a new input starts at 24 (tracktion_WaveInputDevice.cpp:1484). With "32-bit float" chosen, the new interface records 24-bit. Fix: call it from the device manager's change message.

### render-settings-36 [LOW] [CONFIRMED] SettingsCatalogue.h:539 - the Claude API key stands in plain letters on the page
- A plain TextEditor. On a shared screen it can be read. Fix: a `secret` flag in Def; in Row: `t->setPasswordCharacter (0x2022)`.

### render-settings-37 [LOW] [CONFIRMED] Stream.h:444 - after a change of the device's sample rate, phones that listen play at the wrong pitch until they reconnect
- The rate is sent once, at the handshake. Fix: keep the last rate in Pump::run and send the info frame again when `AudioTap::sampleRate` changes (the page takes `info` at any time; its ring must be made anew).

### render-settings-38 [LOW] [PLAUSIBLE] RenderDialog.h:1616 - "Add the result to the project" with several files may need several Undos
- No beginNewTransaction; each file is added after its own render, seconds apart. Fix: collect the files, add them after the loop in one named transaction.

### render-settings-39 [GAP] JobProgress.h:200 - the progress panel stands in the middle of the arrange for the whole job and cannot be moved or made small
- 460 x 78 px that take the mouse, while the splitter says "You can keep working" (it has its own window as well, so the job is shown twice). Expected: a corner or the status bar. Fix: bottom right for jobs that do not hold the screen; no panel for a job with its own window.

### render-settings-40 [GAP] Main.cpp:6197 - a bounced track loses its sends
- With "With the track's effects" the new track has no aux sends and the original is muted: a vocal with reverb and delay on buses becomes dry in the mix. (With effects OFF the sends ARE copied.) Fix: always copy the AuxSend plug-ins; best a choice "Keep the sends" in the bounce window, on by default.

### render-settings-41 [GAP] RenderDialog.h:1420 - no choice when the file exists, and the real name is not shown
- An existing name always gives "Song2.wav"; the summary shows "Song.wav". For a revised mix, "Replace / Keep both" is expected. Fix: show the final name in the summary; a choice "Replace the file of the same name".

### render-settings-42 [GAP] RenderDialog.h:735 - Return does not start the render, and two formats at once (WAV + MP3 for the client) need two renders
- Fix: `nameEd.onReturnKey` and `keyPressed (returnKey)` call run(); a tick "Also an MP3" that calls encodeMp3 on the finished file.

### render-settings-43 [GAP] RenderQueue / RenderDialog.h:1128 - stems cannot be queued
- They are skipped (it says so). An evening's work of several songs with stems must be watched. Fix: keep the ids of the tracks in the job and build `piece.tracks` from them, `master = false`.

### render-settings-44 [GAP] AudioDevicePanel.h:238 - choosing channels is slow: the menu closes and the device restarts after every tick
- With a 32-channel interface that is 32 rounds. Choosing another OUTPUT also resets the chosen INPUT channels (:218 sets both to default). Fix: custom items that keep the menu open, apply on close, plus "All / None"; set only the side that was changed to default.

# Part 2 - inventory
RS-n = render-settings-n.

## Render window (RenderDialog.h)
| element | what it does | verdict |
|---|---|---|
| Source: Master mix | all tracks + master | ok |
| Source: Stems every track | one file per track with clips, and buses | RS-1, RS-12 |
| Source: Stems selected | selected tracks, folders with content | RS-1, RS-12, RS-25, RS-27 |
| Source: Selected as one mix | one file, no master | RS-1, RS-11 |
| Range: Song / Cycle | 0..end / loop range, empty cycle is said | ok |
| Range: Selection | marquee, else cycle | RS-28 |
| Range: Markers | marker to marker; the part before the first is not rendered | ok |
| Range: Clips | each clip's time, from the chosen source | RS-28, RS-20 |
| Range strip, time text | shows the parts | ok |
| Trim silence | -70 dB at both ends; not with "add" or "wrap" | RS-12 |
| Tail none / 1 / 2 / 4 / 8 s | makes the range longer | ok |
| Wrap the tail | folds the tail to the start | RS-13 |
| Format WAV, OGG | | ok |
| Format AIFF, FLAC | | RS-26 |
| Format MP3 | built-in LAME, held to 48 kHz | ok |
| Format M4A | afconvert; keeps a WAV when it fails | ok (macOS part not proved) |
| Bit depth 16 / 24 / 32 float | | RS-26 |
| Quality 320 / 256 / 192 / 128 | MP3, M4A (mono M4A at most 256) | ok |
| Sample rate (5) | renders at the project rate, then converts | ok |
| Channels | mono = (L + R) / 2 after the render | ok |
| Master effects | | RS-11 |
| Dither (16-bit) | once, at the last step | ok |
| Loudness, 7 chips | peak / LUFS, gain only, true peak -1 | ok for a mix, RS-12 for stems |
| Name pattern $project $track $region $bpm $key $date | illegal letters removed, empty = "Render" | ok, RS-41 |
| Folder button, 3 items | project folder / last / another | ok, RS-18 |
| Show in Finder | | ok |
| Add to the project | new track at the end, not for MP3 / M4A (said) | ok, RS-38 |
| Online render | real time | ok |
| Render / Cancel / Esc | | ok, RS-19, RS-42 |
| Queue: add / add and close / open | | ok, RS-43 |
| Summary, size, file count | | RS-26, RS-27, RS-41 |
| Remembered settings | every control | ok |

## Render progress window
| element | what it does | verdict |
|---|---|---|
| Waveform, ruler, meters, 6 tiles, bar | follow the written blocks | ok |
| Clip marks and warning | over 0 dBFS | ok |
| Cancel | stops, the old file stays | ok, RS-8 in the queue |
| Close button, Esc | | RS-29 |
| Other windows disabled, transport stopped | | ok |
| Finishing step after the render | on a thread, cannot be cancelled, status line only | ok |

## Render Queue
| element | what it does | verdict |
|---|---|---|
| Six columns, multi-selection | | ok |
| Render all | all that are not Done | RS-5, 8, 9, 10, 24, 30 |
| Render selected | renders again, also Done | same |
| Remove selected, Close | | ok |
| Saved list | survives a restart; failures show as "queued" again | ok |
| File menu: add whole song / cycle | always Music/Max Studio/Renders, WAV 24 | ok, the Render folder is not used |

## Resample.h
| element | what it does | verdict |
|---|---|---|
| convert, Kernel | Kaiser sinc, 64 zero crossings, length = round (n x ratio) | ok by reading, not measured |

## Bounce in Place
| element | what it does | verdict |
|---|---|---|
| Name (Return = Bounce; several tracks: own names) | | ok |
| The original: stays / muted / deleted | clips chosen: only those | ok |
| Tail (3) | | RS-13 |
| Level (3) | | ok |
| With effects | | RS-1, RS-40 |
| With volume and pan | fader, pan and their rides go along | ok |
| New track: place, colour, output | | ok, RS-21 |
| One Undo, several tracks | | ok |

## Glue, Freeze
| element | what it does | verdict |
|---|---|---|
| Glue audio | rendered first, silent result refused, one Undo | ok, RS-21 |
| Glue MIDI | notes, controllers, sysex, gain, loops | ok |
| Glue on several tracks | all glued, only the last stays selected | ok |
| Freeze / Unfreeze | | RS-1, RS-14 |
| Freeze refused (routed to a track, sends before the point) | said in the status line | ok |

## Stem Splitter
| element | what it does | verdict |
|---|---|---|
| Vocals, Drums, Bass, Other, Instrumental | remembered; none = Split off | ok |
| Quality (3), download size text | | ok |
| Split / Cancel | takes the first selected clip only | RS-4 |
| Download, with Cancel | a cancel is reported as "check the internet connection" | ok, wrong words |
| Progress: wave, bar, ticks, time left, Cancel | | ok |
| Result: tracks under the clip | | RS-15 |

## Settings window
| element | what it does | verdict |
|---|---|---|
| 13 page icons, red mark | | ok (the mark exists for Plugins only) |
| Tabs, arrow keys, Cmd+F, search | | ok |
| Tick boxes, lists, number fields (typed, arrows, drag) | clamped and stepped; letters are refused | ok |
| Text fields | taken on Return or when the focus leaves | ok (closing with Esc while typing: not proved) |
| Folder buttons | | ok |
| Reset dot | | RS-7 |
| Global / Project button (Pan law) | | ok |
| Reset this page | | RS-32 |
| Track header preview and grid | | ok |
| Palette, colour picker, Reset colours | | ok |
| Theme preview, latency, MIDI inputs | live | ok |

## Every setting: where it is read, does it act at once
| settings | verdict |
|---|---|
| startup.mode, startup.splash | read at the start (Main 17132, Splash 22) - ok |
| recent.count | RS-33 |
| project.collect | at each save - ok |
| new.panLaw, new.tempo, new.timeSig, new.key, new.click, metronome.volume, metronome.accent, rec.preRoll | Project::newProject - ok |
| projects.folder | Common 1531 - ok |
| system.awake, jobs.call, audio.reconnect, rec.diskWarn | Everyday, polled - ok |
| backupMinutes, backups.keep, backups.open | Project 843, 868 - ok |
| lcdPosMode, tooltips.show, tooltips.delay | listeners - ok |
| mix.panLaw | RS-6, RS-7 |
| mix.sendTap, mix.sendLevel | ChannelStrip 2729 - ok |
| mix.newTrackDb, defaultEqOnNewTracks | Session 699 - ok |
| mix.soloExclusive | Project 1301 - ok |
| loud.target | listener - ok |
| meter.peakHold, meter.fallTracks, meter.fallMaster | apply - ok |
| meter.preFader, perf.sleepIdle | looked at once a second - ok |
| mix.dimDb, lowLatencyMs | RS-34 |
| auto.touchReturn, undo.steps, metronome.when | apply - ok |
| countIn.length | TopBar 917 - ok |
| a2m.clean, a2m.minLenMs, a2m.snapKey, a2m.quantize | AudioToMidi 246-251 - ok |
| edit.autoFades, edit.fadeMs | Project 1250, 1279 - ok, RS-21 |
| edit.dblClickAudio, edit.araLinkCopies, flex.anchors | read when used - ok |
| smartTool, flexView, rippleMode, clips.layer, dropMulti | read when used / listeners - ok |
| edit.snap, edit.grid | act at once, RS-33 |
| view.wheel, view.zoomSpeed | read at each turn of the wheel - ok |
| view.follow, view.scrollInPlay, edit.clickLocates, playback.scrub, playback.stopAtEnd, returnOnStop | ok |
| playFrom.marquee, .cycle, .region, .lastLocate | Common 1613 - ok |
| track.height | listener - ok |
| rec.bits | RS-35 |
| prGhost, prScaleLock | listeners - ok |
| prVelColours, midi.middleC | read when drawn; no listener, so an open piano roll changes at its next drawing (not proved) |
| pr.hear, pr.velocity | ok ("from the next piano roll on" is said) |
| autofx.oneTrack | ok |
| audio.device (panel), audio.testTone | RS-16, RS-44 / ok |
| perf.readAhead, perf.dropBypassed, perf.cpus | after a restart, tagged - ok |
| perf.stopRest, perf.stopRestAfter | apply - ok |
| perf.clipCache, perf.latency | ok |
| perf.neuralEngine, ui.fastDraw, ui.textSize | RS-33 |
| stems.quality, stems.instrumental | ok |
| controllers, kk.on, fp.on, midi.inputs | ok |
| shortcuts | ok, RS-31, RS-32 |
| bridge.enabled, bridge.unblock, plugins.onTop, plugins.openOnAdd, plugins.prefer, plugins.list, quickFxSort | ok |
| plugins.autoScan, plugins.forget, plugins.extraFolder, plugins.lookNow | Everyday 47-141 - ok |
| render.folder | RS-18 |
| render.pattern | RS-33 |
| render.bits, .rate, .dither, .level, .tail, .reveal | read when the Render window opens; an open one does not follow - ok |
| render.saveFirst | RS-19 |
| bounce.source, .tail, .norm, .fx, .vol | shared with the bounce window - ok (RS-13, RS-40) |
| stretch.default, stretch.voiceSoloist | Session 45-47 - ok |
| followOnDrop, followChordsOnDrop, ai.nameOnDrop | ok |
| browserAuto, browserLoop | listeners - ok |
| media.clearCache | ok |
| theme2, ui.scale, ui.glass, ui.preview | apply - ok |
| clips.waveStyle, grid.clips | apply, clips drawn again - ok |
| colour.newTrack, .single, .preset, .palette, .recolour | ok |
| th.* (14 settings) | the headers look every 100 ms - ok |
| animateWindows, ui.slidePanels, masterVisible, tempoAtBottom, ui.resetLayout | ok |
| maxcomp.classic | when the window opens - ok |
| ai.brain, ai.model, ai.claudePath, ai.presetFolders, ai.notes, ai.getclaude | ok |
| ai.signin, ai.signcheck, ai.signout, ai.keytest | ok, the calls themselves not proved |
| ai.apiKey | RS-36 |
| adv.log, adv.copyDiag, adv.resetAll | ok |
| adv.export, adv.import, adv.saveDefaults | RS-31, RS-17, RS-6 |
| prefs.showHidden | works, but no setting is marked hidden: it shows nothing more |
| A setting nobody reads | none found |

## Audio device panel
| element | what it does | verdict |
|---|---|---|
| Red banner without a device | | ok |
| Driver, Output, Input lists; errors shown | | ok, RS-44 |
| Running state, input meter | | ok |
| Sample rate chips | act at once, also while recording (no question; not proved what the take does) | not proved |
| Buffer chips, latency text | | RS-16 |
| Inputs / Outputs menus | | RS-44 |

## Import from Project
| element | what it does | verdict |
|---|---|---|
| Choose, Recent projects | | ok |
| Tabs, All, None | work on the shown rows | ok |
| Tick (a folder takes its tracks), Content, Plugins, Sends | | ok |
| Import project settings | | RS-22 |
| Add n tracks / Cancel / Esc | one Undo for the tracks | RS-2, RS-22 |

## Clean Unused Audio, progress panels, splash
| element | what it does | verdict |
|---|---|---|
| Scan, list, Move to Trash, Cancel, the written list | | RS-3 |
| Files of the last 24 hours kept, other versions and backups read | | ok |
| Progress panel: title, bar, time, Cancel | | ok, RS-23, RS-39 |
| Splash: stages, bar, fade | | ok |

## Stream and Master meters (Stream.h)
| element | what it does | verdict |
|---|---|---|
| Two QR codes, addresses, 2 copy buttons | | ok |
| Stop / Start sharing, counts | closing the window keeps sharing | ok |
| Phone page: Listen, volume, meter | | RS-37 |
| Phone page: views, preset, Pause, Reset, Follow, Hold, Smooth, Freeze, mode, full screen | | ok by reading, not tried on a phone |
| Master meters: 7 views (keys 1-7), preset, Pause, Reset, Follow, Hold, Smooth, Freeze, mode, full screen (F, double-click), Esc | | ok |
