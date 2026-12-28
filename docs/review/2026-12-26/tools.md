# tools - browser, Quick FX, Auto FX, Match, Max AI and the other tools (0.1.177)

Read in full: MediaBrowser.h, BrowserIndex.h, SoundCatalogue.h, QuickFX.h, AutoFxDialog.h, MatchReference.h, AI.h, AIGen.h, AiLook.h, MaxRemix.h, RebuildSong.h, MaxGuide.h, PluginLab.h, Dialogs.h, Neural.h,
NeuralModels.h, MaxAI.h, MaxAIBridge.h, MaxAIListen.h, MaxAIRebuild.h, MaxAISong.h, MaxAIKnowledge.h, maxdsp/src/SongRead.cpp; in Main.cpp the Max AI steps (12690-14363), Auto FX (6240-6905), Match (11551-11758), the Stem
Splitter run and the AI menu commands. Everything is from the code. Nothing was run in the app; two faults (tools-1, tools-5) were measured with a small program that repeats the lines (not kept).

# Part 1 - findings

### tools-1 [HIGH] [CONFIRMED] Main.cpp:13215 - Max AI sets a plug-in value with the wrong sign or ten times too small
- Steps: ask Max AI for "+6 dB" on a band or "release 100 ms"; the brain writes the value as inspect showed it ("6.0 dB", "100 ms").
- Why: `norm()` (13202) keeps only letters and digits, so "-6.0 dB" and "6.0 dB" are both "60db", "10.0 ms" and "100 ms" are both "100ms". Line 13215 takes the first such position as exact (`err = -1`, `break`), and the range is walked upwards.
  Measured with the same loop, range -12..+12 dB: asked 6.0 dB -> set -6.0 dB; asked 3.0 dB -> -3.0 dB; range 0..300 ms: asked 100 ms -> 10.0 ms, 200 ms -> 20.0 ms, 50 ms -> 5.0 ms. "automate" uses the same function (14233).
- Fix: the word test only for values without digits: `if (! isNum && norm (txt) == norm (want)) err = -1.0;` For numbers keep the nearest number, and bring k / kHz and s / ms to one unit on both sides before comparing.

### tools-2 [HIGH] [CONFIRMED] Main.cpp:12731 - "Undo all" in Max AI also undoes the user's own later edits, after the panel was closed and opened once
- Steps: a Max AI plan runs; close the panel (Esc); move some clips; open the panel; "Undo all".
- Why: `visibilityChanged` (MaxAI.h:429) calls `host().state (isVisible(), busy)`, and `h.state` stores the undo list whenever `! working`. So the list with the user's edits becomes "what the plan left". `h.undo` finds it equal, and undoes down to
  the plan's own step. The panel then says "the project is as it was". (The fix of 24 December, jobs-3, is half done.)
- Fix: store it only when work ends: a member `bool aiWasWorking`; in `h.state`: `if (aiWasWorking && ! working) aiUndoAfter = ...; aiWasWorking = working;`

### tools-3 [HIGH] [CONFIRMED] Main.cpp:12789 - a Max AI plan that names tracks by number hits the wrong track after the first delete or insert
- Steps: "delete tracks 3 and 4": steps deleteTrack 3, deleteTrack 4. The second one deletes what was track 5. The same after addTrack / placeSample / stems (the numbers below move).
- Why: the prompt allows "a track's number n"; `aiTrack` looks the number up in the list as it is now, not in the one the brain was sent.
- Fix: `aiProject()` keeps `aiNumbered` (the item IDs in the order sent); in `aiTrack` a number is `te::findTrackForID (edit, aiNumbered[n - 1])`, nullptr when it is gone. For deleteTrack accept only an exact name (line 12795 takes any name that contains it).

### tools-4 [HIGH] [CONFIRMED] Main.cpp:13295 - Max AI "writePart" for some bars deletes the rest of the part
- Steps: a bass is written for the whole song; the brain corrects bars 9-12 (`writePart` with fromBar 9, toBar 12) - MaxAIKnowledge.h:233 tells it to "write those bars again".
- Why: "replace" is true by default here, and `writeNotes` (MaxAIRebuild.h:156-160) removes every MIDI clip of the track. Only bars 9-12 stay; the result says "N notes" and nothing of the loss. With replace false the new notes lie on top of the old ones.
- Fix: `writeNotes` gets the bar range: with a range, take out only the notes that start inside it (split or trim the clips at the range), then add the new clip. Without a range as now. Say in the result what was removed.

### tools-5 [HIGH] [CONFIRMED] NeuralModels.h:511 - the Stem Splitter's stems are duller than the source and carry added tones, in every 48 kHz project
- Steps: split a 48 kHz clip.
- Why: `readStereo` brings the audio to 44.1 kHz with straight-line interpolation; the stems are written at 44.1 kHz and the "Instrumental" is made from the same signal. Measured with these lines on sines, 48 -> 44.1 kHz: 8 kHz -0.8 dB, 10 kHz -1.3 dB,
  12 kHz -1.8 dB, 15 kHz -2.9 dB, 18 kHz -4.4 dB; the false tones are 22 dB under a 10 kHz tone and only 13 dB under a 15 kHz one.
- Fix: read at the file's rate and use `maxresample::convert` (already used in Auto FX) to 44.1 kHz for the model, and back to the file's rate before writing; Instrumental = the untouched source minus the vocals at the file's rate.

### tools-6 [HIGH] [CONFIRMED] AutoFxDialog.h:427 - Auto FX made by hand marks: opening it again and changing anything removes all of them
- Steps: Auto FX, By hand, put 10 marks, Create. Open Auto FX again on the vocal (it shows the FX), add an 11th mark: the other ten are gone from the window; Create replaces the folder with the one FX.
- Why: the folder keeps settings and seed (Main.cpp:6765), not the marks and the mode. `restore` sets `events` only; the next `regenerate` works from the empty `marks` (`computeFx`, 212-218). Locking one FX with a click does the same.
- Fix: save the marks (phrase, atEnd, recipe) and the mode in `maxAfxSettings`, and read them in `restore`. Until then: in `restore` put all events into `locked`, so nothing is lost.

### tools-7 [MEDIUM] [CONFIRMED] MaxAI.h:873 - while Max AI works, the Send arrow is a hidden Stop
- Steps: brain "Claude - signed in". Ask something; type the next sentence while it works and press the arrow.
- Why: line 652 draws Stop only when `waiting` (an async step). The click tests `session != nullptr` first and calls `stopLive()`: the work is cut, the typed text is not sent. And who wants to stop while Claude thinks sees no Stop.
  With the API key there is no way at all to stop the thinking or the up to 12 rounds.
- Fix: draw Stop whenever `busy`; on click: `if (session != nullptr) stopLive(); else if (waiting) cancel(); else if (busy) { ++askSerial; pending.clear(); busy = false; ... "Stopped." }`.

### tools-8 [MEDIUM] [CONFIRMED] MaxAI.h:793 - with the API key, a new request still carries the last request's results
- Why: the fix of jobs-14 is not there: `ask()` clears `looked` but not `outcomes`. After a finished plan `outcomes` is full, so `send()` (827) tells Claude "YOUR EARLIER PLAN FOR THIS REQUEST HAS RUN ... WHAT HAPPENED: ..." about the old request.
- Fix: in `ask()`: `looked.clear(); outcomes.clear(); wantMore = false;`

### tools-9 [MEDIUM] [CONFIRMED] MaxAI.h:1296 - in Offline mode the suggestions the panel offers do the wrong thing
- Steps: brain Offline, select Vocal, click the chips.
- Why (`simplePlan`): "Vocal 2 dB louder" -> no "by" / "ga " -> `volume` 2: the fader jumps to +2.0 dB; "Mute everything but Vocal" -> mutes Vocal (340); "Pan Vocal 20 left" -> +20, right (342: "left" is not read). "Add Max Voice to Vocal" is not understood.
  In Uzbek "ga" means "to": "vokal -6 db ga" moves the fader by -6 dB (347).
- Fix: louder / up / baland = by +n; quieter / down / past = by -n; "ga" = to; left / chap = minus; refuse "everything but". Offline: show only chips it understands.

### tools-10 [MEDIUM] [CONFIRMED] MaxAI.h:1051 - after a plan without a track name there is no "Undo all"
- Steps: "make a first balance" (all faders move), tempo, key, song form, master, alignStems.
- Why: `buildSide` skips steps with an empty `d.track`; `balance`, `tempo`, `key`, `songForm`, `beat`, `master`, `alignStems` leave it empty, and the bar with Keep / Undo all / Details is drawn only when `sideTracks` is not empty (605, 733).
- Fix: count those steps in one row "Project" (name = "Project"), or show the bar whenever a step with state 1 and kind other than "look" ran.

### tools-11 [MEDIUM] [CONFIRMED] AIGen.h:220 - "one Undo" does not take back an AI drum beat
- Why: `drumBeat` writes the pattern's length, swing, steps and the copy with a null undo manager (220-253, Session.h:845-852); app settings changed by the "setting" step are not undone either. "Undo all" still says "the project is as it was".
  With no Kick / Snare / Hat channel (257) it has already made a "(before AI)" copy and changed the length and the swing.
- Fix: pass `&edit.getUndoManager()` through `clonePattern`, the properties and `setStepNoRegen` (it has the argument); find the channels before anything is changed.

### tools-12 [MEDIUM] [CONFIRMED] Main.cpp:12735 - Stop in Max AI does not stop "Learn my sounds" and Audio to MIDI
- Steps: "learn the sounds of Nexus" (about 1 s a preset, by its own text), then Stop.
- Why: `h.cancel` stops `aiListen` and the song tools only. `learn->cancel` is not set; the Audio to MIDI job is not cancellable (11500 returns true always). The panel stays "working" until the end.
- Fix: in `h.cancel` also `if (learn != nullptr) learn->cancel = true;`; start the conversion with `cancellable = true` and return `! Jobs::currentCancelled()` in its progress.

### tools-13 [MEDIUM] [CONFIRMED] Main.cpp:14041 - Max AI ticks a command that did not run
- Why: `commands.invokeDirectly (id, false)` returns false when the command is not active now (nothing selected, wrong window); the result is thrown away and the step is "done".
- Fix: `if (! commands.invokeDirectly (id, false)) return "that command is not available now (nothing fitting is selected)";` the same for Quick Actions (14049).

### tools-14 [MEDIUM] [CONFIRMED] Main.cpp:13816 - Max AI goes on before the stems are there
- Steps: "split this song and make a new drum part".
- Why: the "stems" step returns done at once ("started"), without `done.async`. The next steps look for tracks that come minutes later and fail.
- Fix: `done.async = true` and call `aiStepEnd` where the stems are placed (with the new track names) and in every failure path, also after a model download.

### tools-15 [MEDIUM] [CONFIRMED] Main.cpp:13257 - "readSong" refuses a 2/4 project - the metre the user works in
- Why: `if (T::beatsPerBar (e) != 4) return "the reading knows 4/4 only"`, while MaxAIKnowledge.h:189 says "he counts in 2/4 (his bar = half a 4/4 bar)". The whole careful rebuild is closed to him.
- Fix: allow 2/4: the song's bar is two of the project's. `barOf` and `notesIn` already count in the project's beats; `gridErrorMs` may round to 2 beats.

### tools-16 [MEDIUM] [CONFIRMED] MaxAISong.h:27 - tracks named Kick, Snare, Hat are read as harmony
- Steps: a session with split drums (Kick, Snare, Hats, Bass, Keys), "rebuild".
- Why: `kindOf` knows only "drum", "beat", "baraban", "perc"; everything else falls to `Kind::harmony`: without a "Drums" track readSong refuses, with one the kick and snare go into the chord reading. Muted clips are read as sounding (48-55).
- Fix: "kick", "snare", "clap", "hat", "tom", "cymbal", "snap", "shaker" -> `Kind::drums`, and `read()` adds all drum stems into `w.drum` (SongRead.cpp:592 takes only the first). Skip `w->isMuted()` clips.

### tools-17 [MEDIUM] [CONFIRMED] Main.cpp:13280 - "alignStems" may move all the audio one bar later and leaves MIDI, automation and song parts where they were
- Why: when there is no room in front `by += bar`; only `WaveAudioClip`s are moved (13281). The text to the brain names markers, not MIDI clips and automation, so a part written before and every fader ride are one bar early.
- Fix: in the "later" case insert one bar at the start for the whole project (the app has Insert Silence), or refuse and say "move the song one bar to the right first".

### tools-18 [MEDIUM] [CONFIRMED] MaxAISong.h:230 - "pickSound" on a track with an instrument makes two instruments play
- Why: `putSound` removes only samplers it put there itself (`maxPicked`), then inserts a new one at place 0; a Nexus or a Drum Kit on the track stays and plays too.
- Fix: insert through `TrackHelpers::insertAtSlot` (it replaces the instrument), or bypass the old instrument and say so.

### tools-19 [MEDIUM] [CONFIRMED] MaxAIRebuild.h:31 - "groove" gives wrong times for a stretched drum stem
- Why: `drumsByBands` gives times in the file; the menu's Audio to MIDI divides them by `Tools::fileRate (*c)`, `groove` adds them to the clip start as they are.
- Fix: `const double sp = Tools::fileRate (c);` and `n.start / sp`.

### tools-20 [MEDIUM] [CONFIRMED] MediaBrowser.h:1203 - Return on a folder puts the last heard sound into the project
- Steps: Locations: click a sound (it plays), arrow to a folder, Return.
- Why: `returnKeyPressed` -> `insertSelected`: a folder is no file item, so `files` is empty and `current` (the sound heard before) is inserted at the playhead. Expected: the folder opens.
- Fix: in `returnKeyPressed`: `if (items[row].isDir) { open (items[row].file); return; }`; drop the `current` fallback when rows are selected.

### tools-21 [MEDIUM] [CONFIRMED] MediaBrowser.h:1214 - double-click or Return on a MIDI file does nothing
- Why: `insertFiles` skips everything that is not audio, without a word. The file's own header (line 17) promises double-click for every file; only dragging works.
- Fix: MIDI files go to the same way as a drop: the selected instrument track, else `makeInstrumentTrack (name)`, then `MidiImport::intoTrack (track, file, playhead beat)`.

### tools-22 [MEDIUM] [CONFIRMED] BrowserIndex.h:97 - new sounds are not in the Library until a restart
- Steps: bounce or render something, or copy a pack into a sample folder, then search for it in All / Loops / One-shots.
- Why: `setRoots` returns when the folders are the same; `rebuild()` is called only after Rename / Move to Trash and when the AU / VST3 choice changes (Main.cpp:7045). A drive plugged in later is not seen either (`buildPlaces` runs at the start and on a project change).
- Fix: `rebuild()` when the browser is shown and the index is older than 2 minutes, after a render / bounce, and a look at /Volumes every 5 s off the window's thread (`buildPlaces` when the list differs). A "Refresh" entry in the place menu.

### tools-23 [MEDIUM] [CONFIRMED] MediaBrowser.h:582 - typing in the search does nothing in "Recent" and in "Find similar"
- Why: `refresh()` answers `similarTo` and `showingRecent` first and never looks at the text.
- Fix: filter `similarItems` / the recent files by the words of the search in those two branches.

### tools-24 [MEDIUM] [CONFIRMED] MediaBrowser.h:561 - the Loops and One-shots filters in a folder show wrong lists
- Steps: a folder of loops without "loop" / "bpm" in their names, press Loops: empty or half empty; press again: they appear. One-shots shows the long files the first time.
- Why: the length is read later (`infoFor` returns not done), and `handleAsyncUpdate` only repaints.
- Fix: in `handleAsyncUpdate`: when `category.isEmpty()` and `filterMode` is Loops or One-shots, start a 300 ms timer to `refresh()` once the queue is empty, keeping the selected row.

### tools-25 [MEDIUM] [CONFIRMED] MediaBrowser.h:719 - the Library shows 800 items and calls that the number there are
- Steps: a library of thousands, category Loops: "Loops · 800", ending somewhere in the letter B. In All, the plug-ins and presets come first and can push out every sound.
- Fix: keep the full count; "800 of 12 431 - type to narrow". The list draws only visible rows: the limit can be 20 000. In All without words: sounds first, or a share for each kind.

### tools-26 [MEDIUM] [CONFIRMED] MediaBrowser.h:950 - an effect double-clicked while a folder (bus) is selected goes on the Master
- Why: `selectedAudioTrack()` is null for a folder track, and a null track means the master in `addPluginToTrack`. The line in the preview says "double-click: on the selected track".
- Fix: `t = project.masterSelected ? nullptr : project.selectedTrack.get();` with nothing selected: a status line, no insert. The same in `showItemMenu` (1048).

### tools-27 [MEDIUM] [CONFIRMED] QuickFX.h:120 - a newly scanned plug-in is not found in the Quick FX window until a restart
- Why: `all` is filled in the constructor; the floating window is made once (Main.cpp:7552) and only hidden. The Browser's `pluginCache` (MediaBrowser.h:675) has the same fault, also after the AU / VST3 choice changes.
- Fix: in `QuickFxWindow::showAndFocus` call `palette->reload()` = `all = PluginChoice::all (project.engine, true); filter();` (the list is cached, it costs nothing); clear `pluginCache` when `PluginChoice::generation` or the number of types changes.

### tools-28 [MEDIUM] [CONFIRMED] QuickFX.h:843 - on the Quick Instrument tab the right-click menu does something else than it says
- Why: "Insert on selected track" calls `insertChoice (ch, {})`, which on this tab makes a new track; "Insert on all selected tracks" passes Alt, which puts it on the one selected track - and replaces the instrument that is there.
- Fix: on this tab: "New track with it" (no modifier) and "On the selected track (replaces its instrument)" (Alt).

### tools-29 [MEDIUM] [CONFIRMED] Main.cpp:7635 - with the Master selected, Quick Actions > Instruments puts an instrument on the master bus, where it cannot be seen
- Why: the target is nullptr; `insertAtSlot` handles a synth only when `track != nullptr`, so it goes into the master list as an effect, and the strip does not show synths (`isFxPlugin`). What the mix sounds like then depends on the plug-in [PLAUSIBLE: silence].
- Fix: in `insertChoice`, slot mode with an instrument and no audio track: `targetTrack = newInstrumentTrack (choice.name)`.

### tools-30 [MEDIUM] [CONFIRMED] QuickFX.h:913 - "Clear list and rescan everything" empties the plug-in list at once and scans nothing
- Why: the list is cleared without a question, then only the list window opens; the user must find Options > Scan there. "Scan for new or changed plugins" too only opens the window.
- Fix: ask first ("1 500 plug-ins will be scanned again, this takes minutes"); start the scan (`PluginListComponent::scanFor` for each format) when the window opens.

### tools-31 [MEDIUM] [CONFIRMED] MatchReference.h:761 - after Stop, Match to Reference cannot be started again with the same reference
- Steps: Match, press Stop during the analysis: "Stopped - pick the reference again to start". Pick it again: nothing happens.
- Why: the box still holds that id, and a ComboBox tells nobody when the same item is picked (juce_ComboBox.cpp:273). The same after "The reference could not be read": `lastRef` stays (337).
- Fix: in both places `lastRef = -1; refBox.setSelectedId (0, dontSendNotification);`

### tools-32 [MEDIUM] [CONFIRMED] MatchReference.h:180 - closing the Match window during a render freezes the app, and the ordered take is thrown away
- Steps: "Render as a new take", then Esc.
- Why: the destructor joins the worker and a render has no cancel check (679-724: `cancel` is never read), so the app stands until it ends; then the finished take is dropped, because `finished()` is not called.
- Fix: hold the worker's data in `Job` (it already is) and `detach` on close; for kind 2 let the job deliver its result to `onRender` by `callAsync` without the panel. A cancel flag in `renderMatchChannels`.

### tools-33 [MEDIUM] [CONFIRMED] MatchReference.h:549 - the "AI notes - LIVE" list shows random numbers as its work
- Why: `feedPush ("frames " + String (fxRandom.nextInt (9000)) + " read")`, "path 5312 lined up", "note 871 weighed" are dice. FRAMES and FRAMES/S (1128-1139) are the length times the progress, and the first four stages are the progress cut in quarters
  (852), not what is running. CLAUDE.md: "Never claim a number that was not measured".
- Fix: take out line 548-549; show the job's real step (add an `std::atomic<int> stage` to `Job`) and the real percent.

### tools-34 [MEDIUM] [CONFIRMED] RebuildSong.h:77 - Rebuild Song lists every audio track in a window without a scroll: rows and options fall off the screen
- Why: height = 386 + 66 per track: 12 tracks 1178 points, 40 tracks 3026. The rows are children of the window itself, so making it smaller lays the footer over them. `scan()` also listens to every track's file on the window's thread
  (`AI::classify`, up to 40 s of audio each, and `Warp::analyse`) before the window opens.
- Fix: the rows in a Viewport, height `jmin (rows, 7)`; the classification through `runInBackground`, the row says "listening..." until then; a tick per row to leave a track out.

### tools-35 [MEDIUM] [CONFIRMED] RebuildSong.h:140 - stems dropped on the Rebuild Song window do not appear in it, and may land in the middle of the song
- Why: more than one file opens the "Insert Multiple Media Items" question (Arrange.h:5559); the table is read again after 400 ms, before the answer. The place is x = 300 of the arrange view (Main.cpp:12770): with the view scrolled to 2:00, the stems start there.
- Fix: call `placeFiles (audio, nullptr, 0 s, separateTracks)` directly, then `rescan()`.

### tools-36 [MEDIUM] [CONFIRMED] RebuildSong.h:387 - the original stem is muted or deleted although its instrument did not load
- Why: only the conversion has `skipRestOnFail`; the plug-in, the 808 and the kit jobs have it off, so "Delete Bass" runs after "addPlugin: it would not load". The new track has notes and no sound.
- Fix: `skipRestOnFail = true` for the three instrument jobs (340, 384, 387); the preset and Human may fail.

### tools-37 [MEDIUM] [CONFIRMED] Main.cpp:13671 - a stem made of several clips is converted only in its first clip
- Why: "audioToMidi" without "bar" takes the first audio clip. Rebuild Song sends no bar and then mutes or deletes the whole track: the rest of the part is silent. The drum kit's portrait and Max AI "groove" read the first clip too.
- Fix: in `planRow` one conversion per clip (with its bar) onto the same new track; until then say in the row "3 clips - only the first" and leave the original on Keep.

### tools-38 [MEDIUM] [CONFIRMED] Main.cpp:11920 - splitting one clip mutes the whole track
- Steps: a track with several clips, Stem Splitter on one of them.
- Fix: `wc->setMuted (true)` instead, and the message "the original clip is muted".

### tools-39 [MEDIUM] [CONFIRMED] Main.cpp:6753 - Create in Auto FX throws away the mix on the AUTO FX bus
- Steps: Auto FX, Create; set the bus fader, its EQ, a send, a lane's pan; open Auto FX again, change one FX, Create.
- Why: the old folder is deleted with its plug-ins, faders and sends, and a new one gets the standard chain. Clip fades and lane levels are not read either (`eventsFromFolder` takes the clip gain only). The message does not say it.
- Fix: keep the folder: remove only its FX clips, put the new ones on its lanes, and add the live chain only when the folder has none.

### tools-40 [MEDIUM] [CONFIRMED] AutoFxDialog.h:862 - the 7th recipe cannot be seen or chosen
- Why: the cards stop at `y < leftArea.getY() + 330`, there is no scroll (6 cards fit; 4 come with the app). "+ New recipe" picks the unseen one. In "Edit" the effects after the 4th are cut off the same way (954).
- Fix: both lists in a Viewport, or a wheel offset over `leftArea`.

### tools-41 [MEDIUM] [CONFIRMED] AutoFxDialog.h:637 - "right-click: another FX there" in the Auto FX window locks the FX instead
- Why: the help line (1444) promises it; `mouseDown` calls `toggleLock` for every button. It exists only in the arrange's clip menu.
- Fix: `if (e.mods.isPopupMenu())` -> a menu: Another FX here / Remove / Lock; or take the words out.

### tools-42 [MEDIUM] [CONFIRMED] Dialogs.h:513 - Tempo Match stretches a trimmed clip out to the end of its file
- Steps: a loop cut to 4 bars (or one of several pieces of a recording), Tempo Match, Apply: the clip covers what comes after it.
- Why: `srcLen` = file length minus offset; the clip's own length is never used. "Trim to whole bars" only rounds that.
- Fix: `const double srcLen = c->getPosition().getLength().inSeconds() * c->getSpeedRatio();` before the ratio is set.

### tools-43 [MEDIUM] [CONFIRMED] AIGen.h:489 - "Find the parts of the song": Cancel in the render writes "Break" over the song's parts
- Why: a cancelled render returns bars at -100 dB; `analyse` then works on what the clips show, names everything under -50 dB "Break", and `detect` has already deleted the user's own sections (669). Also without Cancel hand-made sections go without a question.
- Fix: `listen` returns an empty vector on failure; `detect`: `if (bars.empty()) return "Song structure: stopped - nothing was changed";`. Ask before replacing sections.

### tools-44 [MEDIUM] [CONFIRMED] AI.h:66 - a file "... Beat.wav" is named Drums
- Steps: drop the instrumental "Sevgi Beat.wav" on an empty project.
- Why: "beat" in the name is a sure "drums" (0.95), so the track gets the name, icon and colour of drums; Mix balance then sets it at the drums' level, and Max AI's readSong takes it for the drum stem.
- Fix: for "beat", "break", "loop drum", "top" listen first when the file is longer than 25 s; a full mix stays as it is.

### tools-45 [MEDIUM] [CONFIRMED] MaxRemix.h:675 - the Max Remix FX window does not follow automation, Undo or MIDI
- Why: the timer repaints only the gate's step and Tape Stop. The XY dot, the pads lit by automation or by C1-G1, the mix bar and the preset name stay as they were until the mouse clicks.
- Fix: in the timer compare `plugin.settings()` (x, y, mix, pads, filterOn, gateOn, steps, modes) with the last one and repaint when it differs.

### tools-46 [LOW] [CONFIRMED] MediaBrowser.h:489 - right-click on a location changes the page without changing the list
- Why: `category = {}` is set before the popup test: the title becomes the folder's name, the list still shows the Library, the filters are missing. Fix: test `isPopupMenu()` first.

### tools-47 [LOW] [CONFIRMED] MediaBrowser.h:54 - Back from the Library or Recent skips the last folder
- Why: `history.removeLast()` always. Fix: when `category.isNotEmpty() || showingRecent || similarTo != File()`, open `history.getLast()` without removing. "Show in its folder" (1083) should also select the file.

### tools-48 [LOW] [CONFIRMED] MediaBrowser.h:1004 - Rename does nothing when only capitals change, and says nothing when the name is taken; Trash and Rename do not warn that the open project uses the file
- Why: `if (to.exists()) return;` (the Mac's disk takes "kick" and "Kick" for one). Favourites and Recent keep the old path. Fix: allow it when `to == f` ignoring case; a message otherwise; look through the project's clips and say "3 clips of this project use it".

### tools-49 [LOW] [PLAUSIBLE] MediaBrowser.h:1130 - the preview reads the disk in the audio callback
- Why: `transport.setSource (reader, 0, nullptr, sr)` has no read-ahead: a sleeping external drive holds up the callback, and the song that plays with it. Fix: a `TimeSliceThread` and 32768 samples of read-ahead.

### tools-50 [LOW] [CONFIRMED] QuickFX.h:818 - Return in an empty Quick FX window inserts the first pinned plug-in, though nothing is marked
- Fix: in `activateCurrent` return when the search is empty and `! navActive`; with a search draw the first hit as chosen.

### tools-51 [LOW] [CONFIRMED] MatchReference.h:105 - "Rebuild from your own voice" does not make the voice again, though the panel says a change does
- Why: it does not go through `settingsChanged`; the tiles and the marks stay from the other render. Fix: `rebuild.onClick = [this] { settingsChanged(); };`

### tools-52 [LOW] [CONFIRMED] MaxAI.h:645 - a microphone is drawn in the Max AI input, and nothing happens on a click
- Fix: leave it out until voice exists.

### tools-53 [LOW] [CONFIRMED] MaxAI.h:1092 - "Details" shows only the first few changed tracks
- Why: `if (r.getHeight() < h) break;`, no scroll and no "and 7 more". Fix: a Viewport, or the last line with the rest's names.

### tools-54 [LOW] [CONFIRMED] Main.cpp:13388 - Max AI "listen" and "compare" of one bar measure eight
- Why: `b1 > b0 ? b1 + 1 : b0 + 8` also when toBar == fromBar. Fix: `b1 >= b0 ? b1 + 1 : b0 + 8`. "listen" with track names it does not find renders the whole mix (13393): return "no track ..." when tracks were given and none was found.

### tools-55 [LOW] [CONFIRMED] MaxAIKnowledge.h:24 - the brain is told it cannot edit MIDI notes or stretch
- Why: "Not yet: MIDI note edits, warping / time-stretch", while the steps "notes", "clip quantize / velocity / stretch" exist (promptActions). Max Guide is missing in the plug-in list. Fix: correct the two lines.

### tools-56 [LOW] [CONFIRMED] SoundCatalogue.h:114 - "pad", "pluck", "sub" are never looked up in preset names once sounds were learned
- Why: `soundScore` takes the word away, so every long sound fits "pad", also basses; a preset called or filed under "Pad" gets no bonus. Fix: +0.6 when the word is in the name or the category.

### tools-57 [LOW] [CONFIRMED] MaxGuide.h:329 - Max Guide shows a project key when the project has none
- Why: it reads the pitch sequence, which is filled with "Cm" when `maxKey` is empty (Main.cpp:16772). If the song is in C minor it says "(the same)" and greys the button, so the key is never set. Fix: read `maxKey`; empty = "not set".

### tools-58 [LOW] [CONFIRMED] MaxRemix.h:380 - presets with the filter on leave "Hold" dark; the first click on Hold changes nothing
- Why: Hold is its own value; the presets set `filterP` only. Fix: draw and toggle Hold from `filterP`.

### tools-59 [LOW] [CONFIRMED] PluginLab.h:620 - "Plugin Lab finished: N plugins" counts the date line, and says finished after a crash of the helper
- Fix: count without the first line; compare the report's lines with the number asked for and say "stopped at ...".

### tools-60 [LOW] [CONFIRMED] NeuralModels.h:51 - models downloaded without the T9 drive are downloaded again with it (and the other way round)
- Why: `have()` looks in one folder only, chosen by the drive. Up to 810 MB for "Best" (five files). Fix: look in both, as `rmvpeFile()` does.

### tools-61 [LOW] [CONFIRMED] Dialogs.h:436 - "Apply ↵" in Tempo Match does not answer to Return
- Why: no shortcut on the button and no `keyPressed`. Fix: `apply.addShortcut (KeyPress (KeyPress::returnKey));`

### tools-62 [LOW] [PLAUSIBLE] Dialogs.h:245 - after the project is opened again, a clip that is open in the external editor does not follow its saves
- Why: the watcher lives in the session only (`stopAll` at a project change). Fix: for clips whose file is in "Edits", start a watcher at load.

### tools-63 [LOW] [PLAUSIBLE] AutoFxDialog.h:389 - Cancel during "making..." holds the window until the FX are made
- Why: the destructor waits for the job up to 10 s and `computeFx` cannot be stopped. Fix: the pool in a `shared_ptr` that the job holds too; do not wait.

### tools-64 [GAP] [CONFIRMED] MediaBrowser.h:1106 - the preview does not play in the song's tempo or key
- Logic, Cubase and Ableton-type browsers preview a loop at the project's tempo, in time with the running song. Here it plays at its own. A loop is chosen by ear in the song: without it he must insert to judge. MIDI files cannot be heard at all.

### tools-65 [GAP] [CONFIRMED] MediaBrowser.h:1092 - plug-ins, instruments and presets cannot be dragged out of the browser
- `getDragSourceDescription` returns nothing for them. Dragging an effect onto a track or an insert slot is the usual way in all four programs he knows.

### tools-66 [GAP] [CONFIRMED] MatchReference.h:823 - in Match to Reference one cannot go to the places it marks
- There is no mouse handling: the overview with the "places to look at" cannot be clicked, Play starts at 0:00 or where it was stopped. To hear a mark at 2:31 he listens 2:31. And the voice is played alone, without the song, so tuning cannot be judged in context.
- Fix: click = `playPos` (jump while playing), click on a mark = 1 s before it, "next mark" key; a "With the song" switch as in Auto FX.

### tools-67 [GAP] [CONFIRMED] Dialogs.h:399 - Tempo Match has no way to type the tempo
- Only ÷2 and ×2; a detected 93 for a 92 loop cannot be corrected. Any number from 60 to 200 in the name is "sure", also when the length says otherwise. Fix: double-click the BPM cell = a text field; mark it unsure when the bars are not whole.

### tools-68 [GAP] [CONFIRMED] AutoFxDialog.h:297 - the knobs of Auto FX have no typed value and no double-click reset
- Everywhere else in the app a double-click resets. Fix: `setDoubleClickReturnValue` and a popup field.

### tools-69 [GAP] [CONFIRMED] MaxRemix.h:639 - what is played on the Max Remix pads cannot be recorded
- Held pads are `livePress`, "not saved, not automation"; Shift-click sets the parameter without a gesture. The hint says "Everything is automatable", but a performance has to be drawn. Fix: held pads write the parameter with gesture begin / end when automation write is on.

# Part 2 - the inventory

## Browser (MediaBrowser.h)
| element | what it does | verdict |
|---|---|---|
| Dock, Close | right / bottom; hides and stops the preview | ok |
| Back | the last folder | tools-47 |
| Up, Backspace | parent folder (off in the Library) | ok |
| Search: type, Return, Esc | after 250 ms; Library by relevance, folder with sub-folders | ok; Recent / Similar tools-23 |
| All, Loops, One-shots, Instruments, Effects, Plug-in presets, MIDI & chords, Favorites | Library pages | count and limit tools-25, new files tools-22, new plug-ins tools-27 |
| Locations: click | opens the folder | ok |
| Locations: right-click: Rename, Move up, Remove, Add to shortcuts, Reveal, Clear recent | place menu | page changes tools-46; the actions ok; a name with "\|" loses the shortcut (not proved to matter) |
| + Add shortcut | folder chooser | ok |
| Filters All / Loops / One-shots / MIDI | folder pages | tools-24; All, MIDI ok |
| List: click, arrows | selects and plays | ok |
| List: double-click / Return, audio | at the playhead, selected track or a new one | ok |
| List: double-click / Return, MIDI | - | tools-21 |
| List: Return on a folder | - | tools-20 |
| List: double-click, instrument / effect / preset | new track / selected track | instrument ok; effect tools-26 |
| List: drag of files | to arrange, Drum Kit, Sampler | ok |
| List: drag of plug-ins | - | tools-65 |
| Item menu, folder: Open, Add to shortcuts, Reveal | | ok |
| Item menu, plug-in: New track, Selected track, Favorites, Show in Finder | | ok; Add to Master for a folder tools-26 |
| Item menu, sound: New track, At the playhead, Sampler, Drum Kit (n), Find similar | | ok |
| Item menu: Show the chords, Info, Favorites, Show in Finder, Show in its folder, Add folder | | ok; its folder tools-47 |
| Item menu: Rename, Move to Trash | | tools-48 |
| Waveform click | jumps and plays | ok |
| Play / Stop, Loop, Auto-play, Volume | preview | ok; disk tools-49; tempo tools-64 |
| Esc | stops the preview | ok |
| Index, FeatureCache | background list, similar.cache | tools-22; ok |

## Quick FX / Quick Instrument / slot search (QuickFX.h)
| element | what it does | verdict |
|---|---|---|
| Tabs, Tab key | FX / instruments | ok |
| Search, arrows, Return, Esc | | Return with nothing marked tools-50 |
| Sidebar (types) | jumps | ok (types that do not fit are not drawn; the wheel reaches them) |
| Tile: click, Alt, Cmd | insert, all selected, pin | ok on FX; instrument on the master tools-29 |
| Tile menu: Insert, Insert on all | | tools-28 on the instrument tab |
| Tile menu: Pin, Retake the picture, Move to group, Automatic | | ok |
| Slot list: maker folders, columns, click, Alt, Cmd+Return | | ok; from Quick Actions with Master tools-29 |
| Corner drag, window place | remembered | ok |
| Plugin manager: Scan, Clear and rescan | | tools-30, tools-27 |
| Find missing VST3 | one bundle at a time, in the app | ok (a plug-in that crashes takes the app with it; not tried) |
| Quick Actions pages, Ctrl+arrows | | ok |

## Auto FX (AutoFxDialog.h, Main.cpp)
| element | what it does | verdict |
|---|---|---|
| Create, Cancel, Random, My styles (save, load, delete) | | Create tools-39, tools-6; Cancel tools-63; the rest ok |
| Automatic / By hand / Mixed | remembered | tools-6 on reopening |
| Style chips (9), effect rows (17) with switch and value chips, Word Repeat filter | | ok |
| 10 knobs | | ok; tools-68 |
| Recipes: cards, New, menu (Rename, Duplicate, Delete) | | tools-40; the rest ok |
| Recipe effects: add, value, level, remove | | tools-40; the rest ok |
| At every section end, Clear marks | | ok |
| Place triangles: recipe, one effect, remove | | ok |
| Play / Stop / Back, Space, Dry / With FX | with the project's transport | ok (the FX go past the master fader: louder than after Create when the master is down) |
| Time line click, wheel, Cmd+wheel, Zoom | | ok |
| FX clip: click, right-click | lock | click ok; right-click tools-41 |
| Live FX bus | EQ, comp, reverb, ducking | ok |
| Arrange: another FX here, one track / a track per effect | | ok |

## Match to Reference (MatchReference.h, Main.cpp)
| element | what it does | verdict |
|---|---|---|
| Reference box, Choose a file | starts the analysis | tools-31 |
| How far, Steady, Nola, Feel (double-click = reset) | render and check again | ok |
| Song's scale, Own notes in tune, Keep formants, Reference's key | | ok |
| Rebuild from your own voice | | tools-51 |
| Timing Off / Gentle / Tight, Your own way Strict / Balanced / Loose | | ok |
| Play, Stop, Space, Original / Matched | | ok; place and context tools-66 |
| Overview strip, marks | | not clickable tools-66 |
| Stages, AI notes, counters | | tools-33 |
| Stop (work) | | analysis and check ok, then tools-31 |
| Render as a new take, Open in Melodyne | | ok; closing meanwhile tools-32 |
| Result tiles | measured on the render | ok |

## Max AI panel (MaxAI.h, MaxAIBridge.h)
| element | what it does | verdict |
|---|---|---|
| Input, Return, Esc | ask, Keep when empty, hide | ok |
| Send / Stop | | tools-7 |
| Mic | nothing | tools-52 |
| Plan / Key / Offline | the brain | ok; changing it during a request with rounds sends the rest to the other brain |
| Clear | off while it works | ok |
| Close | hides, the work goes on | ok; then tools-2 |
| Suggestions | | ok with Claude; Offline tools-9 |
| Keep, Undo all, Details | | tools-2, tools-10, tools-11, tools-53 |
| Chat list, steps, scroll | | ok (text cannot be copied) |
| Rounds (API key) | up to 12 | tools-8 |
| Live session: server, secret, process, stop, 10 minutes of silence | | ok |
| Project change in the middle | stopped | ok |

## Max AI steps (Main.cpp aiRun / aiSongStep)
| step | verdict |
|---|---|
| tempo, timeSig, key, play, stop, goto, marker, cycle, master | ok; no Undo bar tools-10 |
| volume, volumeBy, pan, mute, solo, select, rename, colour, addTrack | ok; numbers tools-3 |
| deleteTrack | tools-3 |
| addPlugin, removePlugin, bypass, openWindow, sidechain, inspect | ok |
| set, automate (plug-in values) | tools-1; automate volume and pan ok |
| findPreset, preset | ok; tools-56 |
| clip: split, delete, mute, move, duplicate, gain, fades, pitch, stretch, reverse, normalise, quantize, velocity | ok |
| listen, compare | tools-54; the rest ok |
| measure, balance, songForm, chords, bass, melody | ok |
| beat | tools-11 |
| findSamples, placeSample, rackSample, placeMidi | ok |
| stems | tools-14 |
| audioToMidi | tools-37, tools-12 |
| learnSounds | tools-12 |
| drumKit | ok (first clip only, tools-37) |
| groove | tools-19 |
| notes: read, write | read ok; write with replace takes all clips off (tools-4) |
| readSong | tools-15, tools-16 |
| alignStems | tools-17 |
| readPart, checkPart | ok |
| writePart | tools-4 |
| pickSound (and "choice") | tools-18 |
| recArm, setting, send | ok; setting is not undone (tools-11) |
| command, Quick Action | tools-13 |
| SongRead: grid, chords, form, parts, bass, drums, tune | read, no fault found besides tools-16 (two stems with one name share one level curve) |

## Rebuild Song (RebuildSong.h)
| element | verdict |
|---|---|
| Table | tools-34 |
| Row: Play it as, Instrument, Preset, Human, Original | ok; Original tools-36, tools-37 |
| Style box and words, Instrumental version (instrument, preset), Listen + Balance | ok |
| Drop of files | tools-35 |
| Rebuild, Stop / Cancel / Close | ok (Stop ends after the running step; closing the window ends the run half way) |

## The AI menu (AI.h, AIGen.h)
| element | verdict |
|---|---|
| Name / Rename / Name the selected, names on drop | tools-44; if the selected tracks are deleted while it listens, all tracks are renamed (`again` empty = all, Main.cpp:8120; add `if (! keep.isEmpty() && again.isEmpty()) return;`) |
| What is on this track? | ok (listens on the window's thread: a short stop) |
| Drum beats (6), chords, bass (3), melody | beat tools-11; the rest ok |
| Balance the mix | ok (sets every fader from the raw clips, not from what the plug-ins make of them) |
| Find the parts | tools-43 |
| Song forms (5) | ok |

## Max Remix FX (MaxRemix.h)
| element | verdict |
|---|---|
| Previous, preset menu, next, Undo, Redo, power | ok (Undo is the project's) |
| XY pad, filter mode, Hold | Hold tools-58 |
| Gate title, 16 steps, rate; 6 pads; Shift-click; MIDI C1-G1 | ok; tools-69 |
| Sync, Mix | ok |
| Display | tools-45 |
| Sound (reverse, scratch, tape stop, repeat, downsample, wobble, filter, gate) | ok |

## Max Guide, Plugin Lab, Dialogs, models
| element | verdict |
|---|---|
| Max Guide: Analyse, Set key, Set tempo, Key to Match | ok; the project's key shown tools-57 |
| Plugin Lab: request, settings, report | ok; the message tools-59 |
| Clip properties: name, gain, fades, mode, pitch, rate, preserve pitch, reverse, OK | ok |
| Clip properties: external editor 1, 2 | ok; tools-62 |
| Tempo Match: list, ÷2, ×2, three modes, trim, Apply, Cancel | tools-42, tools-61, tools-67 |
| About | ok |
| Controllers: FaderPort switch, in, out, reconnect; Komplete Kontrol switch, reconnect; other surfaces | ok (a port that is not plugged in is shown as "automatic") |
| Appearance: three themes | ok |
| Tool windows and dialogs: Esc, one per title, place kept, closed with the project | ok |
| Old Settings panel (OptionsPage, Backups) | not reachable in the app, not checked |
| Models: download, resume, choice of device, pitch, content, notes, stems | tools-5, tools-60; the rest ok |

Not looked at: how anything looks or feels on the Mac; StemSplitUI.h, DrumKit.h, ChordAI.h, StemBench.h beyond the calls from here; the maxdsp engines behind Match and Auto FX; the sign-in to Claude and the network.
