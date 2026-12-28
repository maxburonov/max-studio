# Round 2: the code read from zero (snapshot /home/claude/wt/read)

Method: reading; one small program (6/8 grid, /tmp/read/p/q.cpp). The app was not built or run. Nothing was heard.
CONFIRMED = follows from the code read on both sides (or measured where said). PLAUSIBLE = a step was not checked.
The code was NOT read in full: see "Files" at the end for what was read and what was not.
Line numbers are the snapshot's.

## Findings

### code-1 HIGH CONFIRMED - a duplicated (or cut and pasted) Step Rack track loses all its notes
- Where: src/Arrange.h:473 (FinderSel::duplicateTracks), src/Clipboard.h:421-434 (pasteTracks), src/Session.h:1003-1031 (fillClip, regenerate), 1060-1070 (Follow).
- Steps: a drum track of the Step Rack with a pattern in the arrange > Duplicate Tracks (Cmd+Shift+D) > click any step of that pattern, change its swing or length, or Undo / Redo a step.
- Expected: the copy keeps playing the pattern. Happens: every linked clip of the copy goes empty.
- Why: the copy keeps the rack role and its clips keep `patternId`, but the PATTERN has no CHANNEL for the new track ID. regenerate() goes over every channel track; fillClip() does `seq.clear (nullptr)` and getStep() gives 0 for the unknown track. The clear is past Undo, so Undo does not bring the notes back.
- Same fault: tracks deleted, then pasted in the same project: `getChildWithProperty (patternId)` finds the old pattern and skips the pasted one, so the new IDs have no steps.
- Fix: (1) duplicateTracks: for each old -> new track ID, copy the CHANNEL child of the old ID in every PATTERN with the new ID, in the same undo step. (2) pasteTracks: when the pattern exists, add the pasted CHANNEL children (IDs mapped) to it. (3) fillClip: return without clearing when the pattern has no CHANNEL for the track (safety net).

### code-2 MEDIUM CONFIRMED - Glue drops notes that are heard
- Where: src/Main.cpp:8176-8180 (glueMidi).
- Steps: a MIDI clip with a long note, split or trimmed inside that note; glue the right part with another clip.
- Expected: the held note still sounds. Happens: it is gone.
- Why: glue skips notes with `b0 < from`. The engine plays them from the clip's start: tracktion_MidiList.cpp:371-373 adds the note at `max (0.0, downTime)` when `upTime > 0`. Our own rule noteHeard (Session.h:806) and Export MIDI count them as heard too.
- Fix: skip only when `b1 <= from` or `b0 >= to`; else `b0 = jmax (b0, from)`, length `b1 - b0`. Controllers: the last value before `from` should be written at `from` (sustain pedal, pitch bend) - PLAUSIBLE, engine chase not checked.

### code-3 MEDIUM CONFIRMED (program) - quantize and warp to the grid are wrong in 6/8, 12/8 and any x/8, and "1 bar" in 3/4
- Where: src/Main.cpp:8047-8069 (Quantize command, MIDI and audio), 15349-15355, 16809-16821 (audio quantize, warp, triplets, 6/8 feel), 11772-11785 (drums to MIDI); src/AudioQuantize.h:24-52; src/Arrange.h:4415; src/AudioEditor.h:24-25; src/PianoRoll.h:589-604 (snap, Q, nudge, duplicate), 899-906 and 957-966 (lines and bar numbers always in 4).
- Why: `view.gridBeats` is in quarter notes; the engine's beat is the signature's note (lengthOfOneBeatDependsOnTimeSignature = true), an eighth in 6/8. The arrange view converts (ArrangeView::stepAt), these places do not.
- Measured in 6/8, grid 1/8 (hits in engine beats): 0.42 -> 0.50, 1.55 -> 1.50, 5.60 -> 5.50 (a 1/16 grid); grid "1 bar": 5.8 -> 4.0 instead of 6.
- Fix: one helper: step = ArrangeView::stepAt (ts, beat, gridBeats) from barOf (ts, beat).start (as nearestLine does), used by all the places above; the piano roll's lines and bar numbers from barOf / toBarsAndBeats.

### code-4 MEDIUM CONFIRMED - Tempo Detect: wrong in x/8, and wrong on a clip that follows the tempo
- Where: src/Main.cpp:11658-11716 (smartTempo).
- (a) `bpb = numerator`, `period = 60 / bpm` (a quarter), `startBeat` = quarters given as engine beats: in 6/8 a "bar" is six quarters and the tempo points land on the wrong beats.
- (b) The hits are read before `setAutoTempo (false)`: clipTransients (Tools.h:263-298) divides by fileRate (the song's tempo over the file's). After the switch the audio plays at its own speed, so the hits are at other times. Dropped loops follow the tempo by default (followOnDrop = true). If the project already has the loop's tempo nothing is seen.
- (c) A clip with a speed other than 1: info.bpm is the file's tempo, the hits are at the clip's speed.
- Fix: setAutoTempo (false) first (inside the undo step), then read the hits; period = 60 / (info.bpm * speedRatio); quarters per bar = num * 4 / den; engine beat = quarter * den / 4. Cap the tempo at 300 (code-12).

### code-5 MEDIUM CONFIRMED (different path; how audible: PLAUSIBLE) - the Render Queue does not open the project as the program does
- Where: src/RenderQueue.h:223 against Project::makeEdit / loadLive in src/Project.h.
- Why: the queue uses te::loadEditFromFile (role forEditing): stretched, pitched and tempo-following clips play through proxy files; the program and the Render window use live readers (proxies off). Also left out: wakePlugins, the 0 dB master of an older project, the Lagrange -> sincMedium step (Project.h:1316-1321), the stored project ID (frozen tracks do not find their freeze files). The comment there says "the same settings".
- Result: a queued file can differ from the same render made in the window.
- Fix: one public Project function that makes an edit for rendering (makeEdit + the same upgrades), used by the queue. Test: null test of the two files, one stretched clip and one frozen track.

### code-6 MEDIUM CONFIRMED - track templates and Paste Routing carry another project's bus numbers
- Where: src/Main.cpp:5882 (insertTrackTemplate), 5901 (applyTrackTemplate); src/ChainClipboard.h:143-179 (pasteRouting).
- Steps: save a vocal track that sends to the reverb on bus A; insert it in a project where bus A is the drum bus.
- Happens: the vocal goes to the drum bus, without a word. A template of a bus track can make two returns on one bus. Side-chain sources and "to track N" outputs in a template are stale numbers too.
- Why: only the IDs are remapped. Clipboard.h (describeSource / mapBuses) already does this right for Cmd+C / Cmd+V and Import from Project; pastePlugins drops foreign side-chains, pasteRouting does nothing for buses of another project.
- Also: showTemplateMenu holds the track while the menu is open; applyTrackTemplate does not check that it is still in the song.
- Fix: write describeSource data into the .maxtrack and into MAXROUTING; run mapBuses and the side-chain / output handling of pasteTracks on load; return if t.getOwner / parent state is gone.

### code-7 MEDIUM CONFIRMED - Undo does not give the sound back after a factory preset or Randomize
- Where: src/PluginWindow.h:787-789, 939-952. stepPreset does it right (PluginStateUndo::run).
- Fix: wrap both in PluginStateUndo::run.
- Beside it: PluginWindow.h:1064-1067 makes paramUndo in the constructor only, so after "Reload plugin" knob moves are no undo steps. Fix: make it again after the reload.

### code-8 MEDIUM CONFIRMED by code - closing a plug-in window or Cmd+C on a track can empty Redo
- Where: src/PluginWindow.h:1082 (~PluginWindow: flushPluginStateIfNeeded), src/Clipboard.h:201 (copyTracks), src/ChannelStrip.h:1538 (a plug-in dragged as a copy).
- Steps: open a third-party plug-in, move its window (moved() marks it changed), Undo something, close the window. Redo is gone and an unnamed step is in the history.
- Why: the state is written through the UndoManager when it differs. ChainClipboard and saveTrackTemplate already set te::ExternalPlugin::flushWithoutUndo for this reason; these three do not.
- Fix: `const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);` around each.

### code-9 MEDIUM CONFIRMED by code - Max Sampler's Motion jumps in 6/8
- Where: src/MaxSampler.h:331, 341 and 146, 165.
- Why: `beat` = toBeats() (eighths in 6/8), but inside a block it moves by bpm / 60 (quarters). In x/8 the wobble runs at twice the rate from block to block and at the right rate inside one, so it jumps at every block: a rough sound on pitch, filter and pan. In x/4 it is right. MaxVerb.h:553 converts (`* 4 / denominator`).
- Fix: the same conversion in applyToBuffer.

### code-10 LOW PLAUSIBLE - openWhenReady after the project was closed
- src/Session.h:683: the retries (about 2.4 s) use p->getOwnerList() without asking whether its edit is alive. Fix: return if LiveEdit::current != &p->edit.
### code-11 LOW CONFIRMED - "Send to Arrange" of the Step Rack in 3/4 and 6/8
- src/ChannelRack.h:63-71: start = floor (beats / 4) * 4, not a bar line there; the undo step has no name. Fix: Tools::barAt + beginNewTransaction.
### code-12 LOW CONFIRMED - tempo limits do not agree
- src/TempoEdit.h:104, 109 and src/Main.cpp:11702 allow 400 BPM, the engine's top is 300 (tracktion_TempoSetting.h:45): 350 is accepted and becomes 300. Fix: 300 in one constant.
### code-13 LOW CONFIRMED - Recall Mix Snapshot with "Exclusive solo" on
- src/Tools.h:134: each setSolo clears the one before, only the last track stays soloed. Fix: ScopedValueSetter on SoloSends::adding.
### code-14 LOW CONFIRMED - Merge to stereo leaves out clip gain and fades
- src/Tools.h:474: reads the file at offset / length only (stretched clips are refused by the command). Fix: apply gain and fades, or refuse and say so.
### code-15 LOW CONFIRMED - Comp resets fades outside the edited range
- src/Comping.h:252-259: every adjoining same-take join on the whole track gets fades of 0. Fix: only joins inside the range.
### code-16 LOW PLAUSIBLE - idle tracks switched during a render
- src/Project.h:1646: handleAsyncUpdate has no isRendering check (the timer has one). Fix: the same check.
### code-17 LOW CONFIRMED - Save As and the save before closing keep no `_previous.maxs`
- src/Project.h:730, 824 against writeInBackground. Fix: one shared step.
### code-18 LOW PLAUSIBLE - a background job may outlive the program's engine
- src/Main.cpp:8349 (runInBackground, detached) with &project.engine in aiNameTracks. Fix: wait for or cancel jobs at quit.
### code-19 LOW CONFIRMED - "Reset all settings" removes the AI key
- src/SettingsCore.h:194 resetAll; resetSection leaves ai.apiKey alone. Fix: the same exception.
### code-20 LOW PLAUSIBLE - a glitch after a jump in stretched audio
- tracktion_WaveNode.cpp, ReadAheadTimeStretchReader::takeOver may build the stretcher or wait on the audio thread. Measure before changing.
### code-21 LOW CONFIRMED - MIDI clip pitch cannot be taken back at the ends of the range
- src/Main.cpp:12825-12835: each note is clamped to 0..127 alone, then maxTranspose says it moved in full: up and back down (or Reset) leaves a chord squashed. Fix: limit the move by the clip's highest / lowest note, as the piano roll does.
### code-22 LOW CONFIRMED - Choose External Editors: Cancel loses the editor
- src/Main.cpp:15405-15410: the setting is emptied before the file chooser. Fix: write only on a choice; a separate "None" item.
### code-23 LOW CONFIRMED - Max Sampler's root menu and "Middle C is called C4"
- src/MaxSampler.h:788-797: the menu always says C3 for note 60, the chip and "last key played" follow the setting. Fix: oct + Prefs::middleC() - 3.
### code-24 LOW CONFIRMED - the Routing window says "Master" for a track that goes nowhere or to a hardware output
- src/Routing.h:362-366, 477-478 (only getDestinationTrack is asked). The menu also changes the output without beginNewTransaction and holds a bare `this`. Fix: outputsToNone / usesDefaultAudioOut as in ChainClipboard::copyRouting; SafePointer; a named step.
### code-25 LOW CONFIRMED - "Add to Render Queue" says nothing on a song without a file
- src/Main.cpp:15505. Fix: "Save the project first".
### code-26 GAP CONFIRMED - Collect Media leaves the samplers' sounds behind
- src/Main.cpp:6124: Sampler, Max Sampler and Step Rack sounds are not copied, though MissingAudio.h knows them. On another Mac the drums are silent.
### code-27 GAP CONFIRMED - MIDI import takes notes only
- src/MidiImport.h:41-57: sustain pedal, pitch bend and controllers are dropped without a word.
### code-28 LOW CONFIRMED - code done twice, or not used
- Main.cpp: the old region inspector is dead (`smartInsp = true`, 7427, 7445-7453). RenderDialog.h: Wave::rmsSq / binCount are computed, never drawn; the "finished" page (keepWindow false, 1386) is reached by a test only. ChannelRack / PatternModel: setStep and setStepNoRegen.
- Four readers of "a clip as mono" (Tools::readClipAudio, GridToAudio::readClipMono, AudioToMidi::readUsed, readClipsDry) and three transient finders (Tools::clipTransients, findTransients, Groove::detectOnsetsSeconds): faults get fixed in one of them only.

Looked at and in order: our changes in tracktion_engine (whole diff read; only code-20), Copy / Paste Time, Cut Section, the Arranger's section moves, ripple delete, ChainClipboard within one project, the start / recovery / quit paths of the app class.

## Known before? (compared after the findings were written, by searching the reports and done files of 2026-12-26 for each subject; those reports were not read in full)

- Known: code-7 = plugins-5 and plugins-31; code-26 = midi-8 (also in session.md); code-27 = midi-24; code-23 = midi-33.
- Partly known: code-3 (midi-6 names the piano roll, the audio editor, the chord track and AudioQuantize; the Quantize command, the audio quantize / warp entries of the menus and drums to MIDI are new); code-8 (session-26 fixed the same fault elsewhere; these three places are left); code-17 (session.md's table notes it for the save from the quit box); code-19 (render-settings-36 is the section button; this is Reset all).
- New: code-1, 2, 4, 5, 6, 9, 10 to 16, 18, 20, 21, 22, 24, 25, 28. render-settings.md calls Glue MIDI "ok", mixer.md calls Send to Arrange "ok": code-2 and code-11 say otherwise.
- The snapshot may be behind the fixes still being made for midi, tools, plugins and design.

## Map of the program

- src/Main.cpp (18,000 lines): includes everything; Cmd list; MainComponent (all commands, menus, dialogs, Max AI steps); MainWindow; MaxStudioApp (start, recovery, quit). Lines 1204-5730 and 8607-11485 are test hooks and self-tests.
- Project.h: engine + edit, load / save / backups / recovery, idle tracks. Session.h: TrackHelpers, PatternModel. Clipboard.h, ChainClipboard.h, ImportProject.h: material between tracks and projects.
- Arrange.h: the timeline, clips, headers, FinderSel; Arranger.h, ChordTrack.h, TempoTrack.h: the lanes. PianoRoll.h, AudioEditor.h, Comping.h, ChannelRack.h: editors.
- ChannelStrip.h, Routing.h, TrackManager.h: mixing. PluginWindow.h, Bridge.h: third-party plug-ins. Max*.h: our plug-ins' shells and faces, their sound in maxdsp/.
- Tools.h, Warp.h, AudioQuantize.h, Groove.h, GridToAudio.h, AudioToMidi.h: audio work. RenderDialog.h, RenderQueue.h, Everyday.h: files out.
- Too tangled: Main.cpp (the Max AI steps, the menus and the tests could each be a file of their own; the tests are over a third of it). "What is a grid step" lives in ArrangeView, so everything outside the arrange makes its own (code-3, 4, 9, 11).
- Could be removed: see code-28.

## Files

Read to the end (last line): src/Project.h 2044, Session.h 1105, Clipboard.h 502, Common.h 1943, Comping.h 271, RenderDialog.h 1811, RegionTools.h 146, Everyday.h 250, UnusedAudio.h 125, MissingAudio.h 226, NewFromTemplate.h 201, ImportProject.h 360, RenderQueue.h 313, Resample.h 80, ClipRate.h 17, TempoEdit.h 111, MidiImport.h 69, TestDevice.h 67, UndoHistory.h 117, MasterTap.h 255, GridToAudio.h 818, Warp.h 730, BatchFades.h 273, AudioQuantize.h 401, Groove.h 272, Tools.h 520, AudioToMidi.h 290, ChannelRack.h 636, JobProgress.h 233, Automation.h 705, PluginWindow.h 1343, SettingsCore.h 316, Bridge.h 949, ChainClipboard.h 180, PianoRoll.h 1165, MaxSampler.h 814, Plugins.h 191, Routing.h 528; maxdsp/include/maxdsp/QuantizeGrid.h 60.

Read in part:
- src/Main.cpp: 1-200, 527-587, 5731-7709, 7789-8606, 11480-12710, 12710-12960, 13335-13350, 13545-13560, 14300-15874, 16000-16420, 16740-17996 (long lines of menus and command names cut at 420 characters). Not read: 200-526, 588-1203, 7710-7788, 12961-13334, 13351-13544, 13561-14299, 15875-15999, 16421-16739; test code 1204-5730 and 8607-11479 left out on purpose.
- src/Arranger.h 1-420 of 629, ChordTrack.h 1-360 of 694, Arrange.h 45-100 and 395-560 of 6662, AudioEditor.h 400-425, ChannelStrip.h 1525-1550.
- tracktion_engine: the whole diff of our changes since the first import, and the older marked places (ExternalPlugin.cpp 2030-2090 not seen).

Not read at all:
- src/: AI, AIGen, ActionIds, ActionList, AiLook, AraPanel, AudioDevicePanel, AutoFxDialog, BigClock, BrowserIndex, ChannelEQ, ChordAI, ChordPad, ChordPlay, ControlSurface, Dash, Dialogs, DrumKit, Glass, GlobalTracks, Inspector, KompleteKontrol, Loudness, MacKeys (.h, .mm), MatchReference, MaxAI, MaxAIBridge, MaxAType, MaxAiGlyph, MaxBreath, MaxComp, MaxFresh, MaxGBus, MaxGlow, MaxGuide, MaxHardware, MaxLook, MaxModule, MaxRack, MaxRackFaces, MaxRemix, MaxTape, MaxVerb (three lines only), MaxVoiceHeard, MaxVoicePlugin, MediaBrowser, MouseActions, Neural, NeuralModels, Panels, PeakFiles, PerfLog, PerformanceView, PluginLab, PluginThumbs, QuickActions, QuickFX, RebuildSong, Reference, SettingsCatalogue, SettingsWindow, ShortcutSheet, SmartInspector, SoundCatalogue, Splash, StartupWindow, StemBench, StemSplitUI, Stream, TempoTrack, TopBar, TrackIcons, TrackManager, ViewPanels; src/bridge/*.
- maxdsp: everything except QuantizeGrid.h.
- Third-party, left out: src/qr, pocketfft_hdronly.h. Generated tables, left out: MaxRackFacesData.inc, ATypeFit.inc, MaxVoiceData.inc, Rack*Data.inc, TapeData.inc, VocalMatchWeights.inc, MaxF0Weights.cpp.

