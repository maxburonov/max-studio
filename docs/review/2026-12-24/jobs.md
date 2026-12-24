Read in full: MaxAI.h, MaxAIListen.h, MaxAIRebuild.h, AutoFxDialog.h, MatchReference.h, AIGen.h, MaxRemix.h, PluginLab.h, RebuildSong.h, Neural.h, NeuralModels.h, ChordAI.h, MaxGuide.h, AudioQuantize.h, AudioToMidi.h, Tools.h, AI.h, StemSplitUI.h, StemBench.h, JobProgress.h, Reference.h. Followed into (parts only): Main.cpp 480-520, 5795-6480, 7295-7735, 10885-11395, 12060-13330, 13363-13570; ChordTrack.h 55-240; NoteClean.h, QuantizeGrid.h; Warp.h 205-255, 415-520; DrumKit.h 201-219; Project.h 1058-1160; engine: Edit, Renderer, ClipOwner, AudioClipBase, Plugin; JUCE URL (mac), ChildProcess. Skipped: painting code whose numbers decide nothing, the inside of maxdsp/vocal and maxdsp/AutoFx. Nothing was run on a Mac; the only experiment was the app's Basic Pitch model in Python (see "The bass notes").

## Findings

### jobs-1 [HIGH] [CONFIRMED] src/Main.cpp:12713 - A project closed while Max AI listens, compares or learns sounds is destroyed under its own render thread
- Steps: ask Max AI for something that listens (or "Compare", "Learn my sounds", about 1 s a preset). While it renders, New Project or Open.
- Why: `aiListen` / `learn->render` run `te::EditRenderer` on a thread that uses the edit's plug-ins. `onEditAboutToChange` (Main.cpp:493-514) releases neither; every use of `aiListen` and `learn` was listed, none is there. The guards at Main.cpp:14633 and 16494 ask `RenderView::busy()`, which these renders do not set. `Project::setEdit` then frees the edit (Project.h:1116). `learn` also keeps a `Track::Ptr` and a `Plugin::Ptr` (guardHolders covers tracks and clips, not plug-ins); `learnNext` goes on with the old plug-in in the new project.
- Fix: in `onEditAboutToChange`: `aiListen.reset(); if (learn) { learn->render.reset(); learn.reset(); }` (`~Handle` cancels and joins). The callbacks must then accept that `learn` / `aiListen` is gone.

### jobs-2 [HIGH] [CONFIRMED] src/MaxAI.h:798 - A Max AI answer or plan started in one project is run on the project opened meanwhile
- Steps: ask "make a first balance", open another project while it is thinking (up to 3 minutes) or between steps.
- Why: `send()` only checks that the panel exists; `gotPlan` and the timer (MaxAI.h:1305-1318) call `aiRun`, which takes `project.getEdit()` at that moment (Main.cpp:12657) and finds tracks by number or name. Nothing resets the panel at a project change, and no `editSerial` is compared (`runInBackground` does compare it). Faders, clips and tracks of the wrong project are changed.
- Fix: keep `project.editSerial` when `ask()` starts; in `gotPlan`, before each step and in `stepFinished`, stop with "the project was changed" when it differs. Simplest: a `Panel::projectChanged()` called from `onEditAboutToChange` that clears `pending`, `busy`, `waiting` and drops a late answer.

### jobs-3 [HIGH] [CONFIRMED] src/Main.cpp:12182 - "Undo all" in Max AI undoes only the last piece, or the user's own later edit, and says the project is as it was
- Steps: (a) a request with more than one round (inspect, then set), then Undo all: only the last part goes back. (b) After a plan move a clip by hand, then Undo all: the clip move is undone, the plan stays.
- Why: `h.undo` ignores the name it is given and calls `um.undo()` once. The engine starts a new transaction 350 ms after the last change (tracktion_Edit.cpp:42-59), so thinking between rounds, a render or a slow plug-in splits the plan. Some steps also open their own (`writeNotes` MaxAIRebuild.h:150, `toTrack` AudioToMidi.h:269). The panel's message for "other changes came after it" (MaxAI.h:1195) is reached only when there is nothing to undo.
- Fix: hold `te::Edit::UndoTransactionInhibitor` for the whole request, let the steps skip their own `beginNewTransaction` while it is held, and undo only when `um.getUndoDescription()` equals the plan's name; else return false.

### jobs-4 [HIGH] [CONFIRMED] src/RebuildSong.h:290 - Rebuild Song uses a stem track that was deleted (crash)
- Steps: Bass: Original = Delete; Other: "Chords -> Pad" (its default); Rebuild. Or: delete a listed track in the arrange while the window is open, then Rebuild with the pad or the library Drum Kit.
- Why: `Row::track` is a raw pointer (line 147), filled only by `scan()`. Rows run in track order, so the bass track is deleted (job at line 247) before the Other row's job reads `h->box->track->getClips()` (lines 290-291). Lines 289 and 343 have the same use. The rows are not read again after a run, so a second Rebuild has it too.
- Fix: keep `te::EditItemID` in the row and look the track up when used; skip it when it is gone. Put all Mute / Delete jobs after all conversions.

### jobs-5 [HIGH] [CONFIRMED] src/Tools.h:141 - Strip Silence, Audio Quantize and Audio to MIDI use wrong times on loops that follow the tempo
- Steps: drop a 124 BPM loop into a 109 BPM project ("follow on drop" is on by default), then Strip Silence, Audio Quantize (Cut or Stretch) or Convert Audio to MIDI.
- Why: `Warp::followTempo` sets `autoTempo` and leaves the speed ratio as it was, normally 1.0 (Warp.h:224); the engine then maps time by beats (tracktion_AudioClipBase.cpp:1500-1506). `readClipAudio` (Tools.h:141-147) and `readUsed` (AudioToMidi.h:20-22) know only `getSpeedRatio()`, so the times are file seconds taken as song seconds: at 124 -> 109 a hit 8 s into the clip is placed 0.97 s early. Strip Silence then removes sounding audio, Quantize cuts in the wrong places, the MIDI runs ahead. Warp markers and loops (`getLoopStart`) are ignored in the same way; `readUsed` also ignores Reverse (`readClipAudio` handles it).
- Fix: one helper "file seconds <-> clip seconds" used by both readers: for `autoTempo` the ratio is project BPM / `getLoopInfo()` BPM (by beats when the tempo changes). Until then refuse looped / warped clips with a message, as Match to Reference does (Main.cpp:11033).

### jobs-6 [MEDIUM] [CONFIRMED] src/Main.cpp:13252 - Max AI "compare" keeps raw track pointers through two renders
- Steps: a compare of a muted stem runs; delete that track or open another project before it ends.
- Why: `finish` calls `tt->setMute (true)` on the pointers in `unmuted`, and the second render uses the pointers in `B` (line 13288). No check that they still exist or that it is the same project.
- Fix: keep item IDs and `editSerial`; look the tracks up in `finish` and before the second render.

### jobs-7 [MEDIUM] [CONFIRMED] src/Main.cpp:13201 - Max AI "drumKit" builds its kit into a track of a closed project
- Steps: the step listens to the sample library; open another project meanwhile.
- Why: the callback checks only `self`, then calls `DrumKit::build (new edit, *keep, ...)` with the old project's track. The track is kept from being freed (guardHolders), but its edit is gone.
- Fix: capture `itemID` and `editSerial` instead of `Track::Ptr`; look the track up in the callback.

### jobs-8 [MEDIUM] [CONFIRMED] src/Main.cpp:10978 - Max AI stays "working" for ever when the project changes during its Audio to MIDI step
- Steps: the audioToMidi step runs; open another project.
- Why: `runInBackground` calls `done` only for the same project (line 7563), and only `done` calls `a2mAIDone`. `a2mForAI`, a Rebuild Song `aiAsyncHook` and the panel's `waiting` / `busy` stay set: `ask()` returns at once (MaxAI.h:757), Stop cancels only `aiListen`, and the clear button is off while busy. Only the menu's "Max AI: Clear the Conversation" helps.
- Fix: pass an `always` function that ends the step with "the project was changed"; clear `aiAsyncHook` and `a2mForAI` in `onEditAboutToChange`.

### jobs-9 [MEDIUM] [CONFIRMED] src/MaxGuide.h:181 - Max Guide's analysis keeps the plug-in alive after its project is gone (crash)
- Steps: open Max Guide on a long backing track (it listens by itself), then open another project before it ends.
- Why: the worker and its callback hold `te::Plugin::Ptr keep`. The plug-in dies after the edit, and `~AutomatableEditItem` then uses `edit.automatableEditItemCache` (tracktion_AutomatableEditItem.cpp:23-26). `cancel` is never set to true anywhere. The last release may also happen on the worker thread.
- Fix: do not hold a Ptr. Put `progress`, `cancel` and the result in a shared struct, let the callback use a weak reference, set `cancel` in the destructor.

### jobs-10 [MEDIUM] [CONFIRMED] src/RebuildSong.h:246 - Rebuild Song mutes or deletes the original stem even when its conversion failed
- Steps: a stem in which no notes are found, Original = Mute (default) or Delete; Rebuild.
- Why: the Mute / Delete jobs have no group (-1), so `failedGroups` does not skip them (line 385). The part is silent or gone with nothing in its place; only the note line tells.
- Fix: give both jobs the row's `group`.

### jobs-11 [MEDIUM] [CONFIRMED] src/RebuildSong.h:115 - Rebuild Song says "One undo step" but makes many
- Steps: rebuild 3 stems, press Undo once: only the last piece goes back.
- Why: as in jobs-3 (the engine's 350 ms timer), and `toTrack`, `Chords::apply` and `Chords::toMidi` (ChordTrack.h:63, 223) each begin a transaction.
- Fix: the same inhibitor for the whole run.

### jobs-12 [MEDIUM] [CONFIRMED] src/RebuildSong.h:246 - Rebuild Song finds its tracks by name
- Steps: two stems with the same track name, or a track called "2".
- Why: `stepFor (..., r.label, ...)` goes through `aiTrack`, which takes a name of digits as a track number, else the first equal name (Main.cpp:12226-12233). The wrong track is converted, muted or deleted.
- Fix: put the item ID in the step and let `aiTrack` accept it first.

### jobs-13 [MEDIUM] [CONFIRMED] src/MaxAIRebuild.h:152 - "notes ... replace" removes clips from the list it is walking over
- Steps: Max AI rewrites a part on a track that has 3 or more MIDI clips.
- Why: `getClips()` returns a reference (tracktion_ClipOwner.h:41) and `removeFromParent()` takes the clip out of that array at once (valueTreeChildRemoved). The loop keeps its old end: with clips A, B, C it removes A, skips B, removes C, then reads C again after it was freed.
- Fix: copy the array first (`const auto clips = at->getClips();`), as the "clip delete" step does.

### jobs-14 [MEDIUM] [CONFIRMED] src/MaxAI.h:761 - A new Max AI request carries the last request's results as its own
- Steps: "vox 2 dB louder", then a second request.
- Why: `ask()` clears `looked` but not `outcomes`; `send()` (line 779) then tells the brain "YOUR EARLIER PLAN FOR THIS REQUEST HAS RUN ... If nothing is left, steps: []". The brain can answer that all is done.
- Fix: `outcomes.clear(); wantMore = false;` in `ask()`.

### jobs-15 [MEDIUM] [CONFIRMED] src/MaxAI.h:136 - With an API key, a long plan is cut at 4096 tokens and lost
- Steps: brain "Claude - API key"; a careful rebuild that writes a few hundred notes.
- Why: `max_tokens` is 4096 and `stop_reason` is not read. A cut answer is not valid JSON, so the user sees "The answer was not a plan". By estimate one note is about 10 tokens, so about 400 notes is the limit.
- Fix: a larger `max_tokens`; when `stop_reason` is "max_tokens", say so and ask for smaller parts.

### jobs-16 [MEDIUM] [SUSPECT] src/MaxAI.h:144 - With an API key, an answer that takes over 30 s is reported as "No connection to Claude (internet?)"
- Steps: a long plan, model "Strongest".
- Why: JUCE hands the 30000 ms to macOS as the request's `timeoutInterval` (juce_Network_mac.mm:980-990), which counts time without data. The request is not streamed, so nothing may arrive until the whole answer is written.
- What would settle it: one long request on the Mac, timed.
- Fix: 180000 ms, as for Claude Code.

### jobs-17 [MEDIUM] [CONFIRMED] src/MaxAI.h:304 - The offline brain takes a number in the track's name as the level
- Steps: brain Offline; "808 -3 db", or "audio 2 -3 db".
- Why: `anyNumber()` returns the first number in the sentence. "808" becomes the fader value, limited to +12 dB (Main.cpp:13366): a sudden very loud track. "audio 2 -3 db" sets +2 dB.
- Fix: take the found track name out of the text first, then use the last number.

### jobs-18 [MEDIUM] [CONFIRMED] src/Main.cpp:11375 - Stems land out of time when the clip's left edge was changed during the split
- Steps: start the Stem Splitter ("You can keep working"), trim the clip's start, wait.
- Why: the audio is read with the old offset, but the new clips go to the clip's present start with offset 0. Audio to MIDI does the same (`toTrack`, AudioToMidi.h:275).
- Fix: keep start and offset from the beginning of the job and place the result at `new start - (new offset - old offset)`.

### jobs-19 [MEDIUM] [CONFIRMED] src/Tools.h:420 - Merge to Stereo ignores sample rate and clip speed
- Steps: a 48 kHz and a 44.1 kHz mono clip (or a stretched one), then merge.
- Why: the file is written at the left file's rate, and the right file's samples are copied without conversion: at 44.1 into 48 kHz the right side is about 9 % fast and sharp, and ends early. `getSpeedRatio()` is not used.
- Fix: read through a resampler with `r.sampleRate * speed / sr`.

### jobs-20 [MEDIUM] [CONFIRMED] src/Main.cpp:6095 - Auto FX opened again at another device rate plays and writes its FX at the wrong speed
- Steps: make Auto FX with the interface at 48 kHz, switch it to 44.1 kHz, open Auto FX on the same vocal, press Create.
- Why: `eventsFromFolder` reads samples at the file's rate but counts and labels them with `job.source->sampleRate`, the present device rate (line 5900). 48 kHz audio becomes 44.1 kHz audio: 8 % slower, lower, cut at the end. Create writes these files.
- Fix: resample when `r->sampleRate != sr`.

### jobs-21 [MEDIUM] [CONFIRMED] src/MatchReference.h:299 - Picking another reference while the take renders throws the take away and holds the window
- Steps: Match to Reference > Render as a new take; pick another reference (or close the window) before it ends.
- Why: `working()` is false for a take render (line 842), so the reference box stays on. `startAnalysis` then joins the worker (line 383), which cannot be cancelled in a render, and replaces the job: the finished take is never used. The destructor (line 180) waits the same way.
- Fix: disable `refBox` while `job != nullptr`; ask or wait visibly on close.

### jobs-22 [MEDIUM] [CONFIRMED] src/MaxGuide.h:213 - "Set as the project's key" does not set the key the app uses
- Steps: Max Guide > Set as the project's key; look at the top bar, chords, Max AI.
- Why: it writes only `edit.pitchSequence`. The app's key is the edit property `maxKey` (top bar, piano roll, AI, Auto FX, Audio to MIDI). Main.cpp:16043-16056 copies `maxKey` over the pitch sequence when the key or chords change, so the button's result is also overwritten later.
- Fix: set `maxKey` with the undo manager; the existing copy does the rest.

### jobs-23 [MEDIUM] [CONFIRMED] src/MaxRemix.h:114 - Max Remix "Repeat" changes to other audio after 8 seconds
- Steps: preset "Stutter", or Repeat kept on, for more than 8 s.
- Why: the slice is read from an 8 s ring (line 42) at a fixed `anchor` while `write` goes on. After 8 s the slice is overwritten by new input; it changes again every 8 s. Scratch reads around its anchor in the same way.
- Fix: copy the slice into its own buffer when the pad goes on (allocated in `prepare`).

### jobs-24 [MEDIUM] [CONFIRMED] src/Neural.h:439 - Audio to MIDI note times jump by up to 10 ms along the song
- Steps: convert any clip longer than about 2 s.
- Why: the windows are joined with 142 frames each (172 - 30), but `timeOf` corrects the time once per 172 frames. Computed over 30000 frames, against the frames' true times: -8.3 to +10.4 ms, 5th-95th percentile -5.5 to +7.5, median +1.0. The published decoder has the same step. It adds unevenness, not a constant shift.
- Fix: `t = (f / 142) * hopSize / sr + (f % 142) * hop / sr` (`hopSize` = nSamples - overlap * hop).

### jobs-25 [MEDIUM] [CONFIRMED] src/PluginLab.h:446 - Plugin Lab settings overwrite each other when the request line is long
- Steps: a request with several `name=value` items plus a sweep.
- Why: the folder name is "[all the set values] parameter - value", and `safeName` cuts it at 60 characters (line 82). When the bracket alone is that long, every setting writes into one folder and only the last stays.
- Fix: put the sweep value first, or add the setting's number.

### jobs-26 [LOW] [CONFIRMED] src/MatchReference.h:636 - After "Render as a new take" the message is always "Live: the track plays the matched voice", also when the render failed
- Steps: render a take without Melodyne.
- Why: the `else` belongs to `kind == 2 && melodyneAfter`, so it overwrites the message set on line 630.
- Fix: `else if (j.kind == 4)`.

### jobs-27 [LOW] [CONFIRMED] src/Reference.h:60 - "Remove reference" does not last
- Steps: remove the reference, restart the app.
- Why: `clear()` leaves the setting `referenceFile`; the master strip loads it again (ChannelStrip.h:419).
- Fix: remove the setting in `clear()`.

### jobs-28 [LOW] [CONFIRMED] src/AudioQuantize.h:341 - The Audio Quantize preview is wrong for stretched clips and in 6/8
- Steps: open it on a clip with speed other than 1 and a trimmed start; or use "6/8 feel" in a 6/8 project.
- Why: the picture starts at `off` instead of `off * speed`; the arrows (line 385) use `feelTarget (b)` without the beat factor that `previewMoves` uses (line 225). The result itself is not affected.
- Fix: `(off + (t0 - cs)) * speed`; the same formula as line 225.

### jobs-29 [LOW] [CONFIRMED] src/MaxRemix.h:130 - Tape Stop reads one sample ahead when it starts
- Steps: press Tape Stop.
- Why: `readPos` starts at `write` and is moved before the read, so for about the first 4 ms part of the sound is what was in the ring 8 s ago, under the 4 ms fade-in: a small click.
- Fix: start at `write - 2`.

### jobs-30 [LOW] [CONFIRMED] src/AI.h:70 - "Reverse ..." files are named Vocals
- Steps: drop "Reverse Piano.wav", let AI name tracks.
- Why: `n.contains ("verse")` is true inside "reverse", and vocal is tested before keys and FX.
- Fix: whole words only for "verse" and "hook".

## The bass notes 10 ms before the grid
No constant 10 ms shift was found in the code. The path was read end to end (`readUsed`, the 22.05 kHz step, the model's window and padding, `timeOf`, `cleanNotes`, `toTrack`): none of it moves all notes one way. With "Quantize" off, `cleanNotes` does not touch the starts.

Checked with the app's own model file, the same decoder rewritten in Python, and a synthetic bass at 109 BPM with known attacks (MIDI 33-46, about 300 notes a run): median +4 ms (late), standard deviation 9 ms. So the model does not place every bass early. A real stem is another sound, so this does not prove what it did there.

What the numbers say:
- Your measurement has the notes 10 ms before the grid and the attacks 3 ms after the notes. So the attacks in the audio are themselves about 7 ms before the grid. That larger part is in the stem, not in the conversion: WORKLOG 09:11 has this song's stems 2-6 ms before the grid.
- About 3 ms is the conversion.
- The spread fits the model's time step: one frame is 11.6 ms, which alone gives a standard deviation of 3.4 ms and a 5-95 % width of 10.4 ms (measured: 3 and 9 ms). jobs-24 can add more.

Not proven: why the 3 ms is early on this stem. To settle it: the stem's attacks against the notes, listed by song position.
Smallest useful change: after the conversion move each start to the audio's own attack within +-20 ms (`velocitiesFromAudio` already reads the audio around each note), and fix jobs-24. For notes on the grid, not on the stem: Quantize.
