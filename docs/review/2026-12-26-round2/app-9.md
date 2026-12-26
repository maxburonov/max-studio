# App tester 9 - the code under load (threads, lifetimes, undefined behaviour), 0.1.183
Source: /home/claude/wt/next (0.1.183). app9-1 and app9-2 are fixed in 0.1.184 by the coordinator (not checked again here).

Counts: 2 HIGH, 1 MEDIUM, 4 LOW.

### app9-1 [HIGH] [CONFIRMED] src/MaxSampler.h:400 + 405 (same: MaxVerb.h:610 + 614, MaxRemix.h:342 + 353, MaxVoicePlugin.h:444) - a tempo or time signature change while one of these plug-ins runs can freeze the whole app for good
- Steps: a song with Max Sampler tracks plays; change the tempo or the signature (also Undo of it). The window and the sound stop and never come back; what was not saved is lost.
- Proof: my program (real Project, real engine, hosted device, TempoEdit::setBpm / change as the app calls them). Ordinary build, no sanitizer: 4 seeds of 4 froze, after 38, 62, 30 and 26 changes (2 to 4 s). Stacks by gdb, the same in the ordinary and in the sanitizer build:
  - graph worker thread: MaxSamplerPlugin::applyToBuffer (MaxSampler.h:400) > TempoSequence::getBpmAt > updateTempoDataIfNeeded > updateTempoData (tracktion_TempoSequence.cpp:592) waits for the audio callback lock
  - audio thread: AudioDeviceManager::audioDeviceIOCallbackInt HOLDS that lock > ... > waitForFinalNode waits for that worker
  - message thread: TempoEdit::setBpm > restore (TempoEdit.h:483) > TempoSequence::toTime > updateTempoData waits for the lock too
- Why: TempoSequence::getBpmAt / toBeats / toTime first do a waiting update (updateTempoDataIfNeeded). In the short time between the change and the message thread's own update a worker does it instead. It also rebuilds the tempo lists on two audio threads at once (thread sanitizer: TempoSequence.cpp:581 and :584, writes from two threads), and getTimeSigAt hands the audio thread a TimeSigSetting that the message thread may be deleting.
- Fix: on the audio thread read the finished sequence only, it is swapped under the lock that the callback holds: `auto& seq = edit.tempoSequence.getInternalSequence();` then `seq.getBpmAt (t)`, `seq.toBeats (t)`, `seq.getTimeSignatureAt (t).denominator` in the four plug-ins (no TempoSequence call in applyToBuffer). As a second wall: updateTempoDataIfNeeded returns at once when it is not on the message thread (check that offline renders on their own thread start with an up-to-date sequence).

### app9-2 [HIGH] [CONFIRMED] MaxComp.h:255, MaxGlow.h:44, MaxTape.h:43, MaxBreath.h:39, MaxRemix.h:293, MaxGBus.h:49, MaxAType.h:63, MaxVerb.h:564, MaxSampler.h:361 - every one of these nine plug-ins reads freed memory when it is deleted
- Steps: remove the plug-in (it is deleted when the undo list lets it go), or close / open a project that has one.
- Proof: thread sanitizer, heap-use-after-free in the destructor, once per knob (Max Verb: all 21 parameters). Stack: ~MaxVerbPlugin > ~AutomatableParameter (tracktion_AutomatableParameter.cpp:1061) > AttachedFloatValue::detach (:919) > ValueTree::removeListener; freed just before by ~CachedValue in the same destructor. Seen for all nine. (Channel EQ has the same dead loop at ChannelEQ.h:925, but its parameters are declared after their values and go first: no fault there today.)
  What it can do: ordinary build with freed memory filled with a pattern (MALLOC_PERTURB_=90): crash within 1 s in 3 runs of 3 (SIGSEGV in ValueTree::removeListener under ~MaxGBusPlugin). Without the fill, 2 runs of 25 s did not crash: it depends on what the memory holds by then, so in his hands it would be a rare crash without a visible cause.
- Why: notifyListenersOfDeletion() calls Plugin::selectableAboutToBeDeleted, which empties the parameter list (tracktion_Plugin.cpp:142-149). The loop after it, `for (auto p : getAutomatableParameters()) p->detachFromCurrentValue()`, runs over an empty list (gdb: no call of detachFromCurrentValue). The members go in reverse order: first the CachedValues, then the parameters that still point to them.
- Fix: in the nine destructors and Channel EQ's take the list first: `auto ps = getAutomatableParameters();` ... detach them, THEN notifyListenersOfDeletion() (swap the two lines). Or once for all in Plugin::selectableAboutToBeDeleted: `for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();` before deleteAutomatableParameters().

### app9-3 [MEDIUM] [race CONFIRMED, crash PLAUSIBLE] tracktion_AutomatableParameter.cpp:1586 (called at :1234 and :1609) - the first automation point of a knob builds the same list on the audio thread and on the message thread at once
- Steps: the project plays (or only stands: the graph runs then too), a knob without automation gets its first point (drawn, pasted or written).
- Proof: thread sanitizer, seen in 2 runs of mixed actions, and on purpose (first points on about 70 knobs a round): 18 reports in 134 rounds. Stacks: message thread AutomationCurveSource::updateIterator > updateToFollowCurve > getAutomationSourceList (:1590) > ValueTree::addListener; audio thread Plugin::applyToBufferWithAutomation (tracktion_Plugin.cpp:760) > updateFromAutomationSources > getAutomationSourceList (:1590) > the same addListener. Both sides grow (realloc) the same listener array.
- What it can do: damaged heap or a list deleted while the audio thread walks it. NOT reproduced as a crash: 3 runs of 60 s of an ordinary build (822 rounds) ended cleanly. Hence MEDIUM.
- Why: `if (! automationSourceList) automationSourceList = make_unique...` is lazy and has no guard; addPoint makes the parameter active, so the next audio block and the timer (10 ms) meet.
- Fix: the audio thread never builds it. In updateFromAutomationSources: `if (automationSourceList != nullptr || juce::MessageManager::existsAndIsCurrentThread())` before `getAutomationSourceList().visitSources (...)`: without a list there is no modifier, the curve itself is already in newBaseValue. Better with an atomic "list ready" flag set after initialise(). Tried in a private copy of the engine: 238 rounds, 0 reports of this kind. To check with it: an offline render of a project with modifiers (Max Studio makes none).

### app9-4 [LOW] [race CONFIRMED, crash PLAUSIBLE] tracktion_VolumeAndPan.cpp:255-271 (getParentVcaDb) - the audio thread walks to the parent folder while the message thread moves the track out of it
- Steps: a track is moved into or out of a folder, or the folder is taken away, while it plays.
- Proof: thread sanitizer, 13 reports in one run of 183 s (Track::updateCachedParent, tracktion_Track.cpp:518 and :532, against Track::getParentFolderTrack from VolumeAndPanPlugin::getVCAPosDelta).
- Why: vcaTrackLock guards vcaTrack only, not the parent pointer that is read after it; FolderTrack::Ptr on the audio thread can even hold the last reference of a deleted folder, which is then deleted there. The window is a few instructions; no crash in any run (address sanitizer: 302 s with 41 folders made, 45 removals).
- Fix: collect the parent folders on the message thread (refreshVCATrack) into an array of FolderTrack::Ptr under vcaTrackLock, let getVCAPosDelta walk that array; refresh it in Track::updateCachedParent; swap the old array out under the lock and release it outside, as deinitialise() does.

### app9-5 [LOW] [race CONFIRMED] tracktion_WaveInputDevice.cpp:175 / 191 (RetrospectiveRecordBuffer) - "Save as" changes the project's reference (two strings) while the audio thread compares it
- Proof: thread sanitizer: Project::saveAs > Edit::setProjectItemRef (tracktion_Edit.cpp:791) against syncToEdit > std::map lookup by ProjectItemRef in every input block. The lookup also copies strings and may allocate on the audio thread at every new reference.
- What it can do: a string freed while it is compared; only in the moment of a "Save as" with an audio input on. No crash seen.
- Fix: key the map by something that never changes and needs no string: `std::map<const Edit*, PerEditInfo>` (removeEditSync already takes the entry out; line 1229 reads the map too).

### app9-6 [LOW] [race seen, harm PLAUSIBLE] juce_ThreadPool.cpp:397-410 with tracktion_RenderManager.cpp:134 - a finished background job (reversed clip, proxy) can be deleted before the pool has let go of it
- Why: the pool sets `job->isActive = false` and only then writes `shouldStop` and `pool` into the job; RenderManager::Job::handleMessage deletes the job as soon as isRunning() is false, without the pool's lock. Seen by the thread sanitizer in the harmless order only (6 runs); the window is a few instructions. An old weakness of the engine, not ours.
- Fix: in handleMessage, before `selfReference = nullptr`, ask the pool under its lock too (juce::ThreadPool::contains (this)) and post again while it still holds the job, as it does now for isRunning(). BackgroundJobManager needs a small accessor for its pool.

### app9-7 [LOW] [CONFIRMED] Common.h:387-398 (treeHash), MaxSampler.h:999, MaxLook.h:218 - the hashes overflow a signed 64-bit number
- Undefined behaviour by the letter of C++; undefined sanitizer: 8 places. The numbers are only compared, no wrong result was seen.
- Fix: calculate in uint64 and cast the result to int64.

## Noise, and how it was decided
Harmless here because each is one aligned number (float, int, double, bool, pointer) read whole on arm64 and x86, with the old or the new value both valid for one block:
- AudioFileInfo rewritten by the file mapper while sampleRate / channels / length are read (the same file gives the same numbers; its strings are not read in the reported places)
- Plugin::baseClassInitialise writing sampleRate / blockSize (same values), CachedValue bool / int / double of the level meter, the transport position and the time signature, NodePlaybackContext latencySamples, AudioTransportSource gain, MaxVerb's gate levels and tempo (MaxVerb.h:786 can put the cursor's tempo in for one block)
- WaveNodeRealTime's last samples (tracktion_WaveNode.cpp:3833 / 4023): floats of a fade, one block old at worst
- TransportControl::isPlayContextActive (tracktion_Plugin.cpp:752): only asks whether a pointer is null
- HostedMidiInputDevice (tracktion_HostedAudioDevice.cpp:201-231): the test device only, never on the Mac
No lock-order warning was reported in any run.

## What was run
Program /tmp/app9/st.cpp: the real Project class and engine, hosted device 48 kHz / 512 with input noise and MIDI notes from a thread of its own, 6 to 18 tracks (samplers, clips of 44.1 / 48 / 96 kHz, clips that follow the tempo), random actions while it plays: cut (SplitHold), undo, redo, plug-ins in / out / bypass / state, knobs, master chain, automation drawn / written, tempo, signature, tracks, folders, stretch, pitch, reverse, move, fades, loop, jumps, mute, solo, record, save, backup, open, new, reference, spectrum, notes, samples, editors, renders, the Intel helper with its test plug-in.
Engine, JUCE audio parts and the program compiled with g++ 13 -O1 and the sanitizer; the JUCE drawing parts and maxdsp in this program are the ordinary objects.
| build | run | result |
|---|---|---|
| thread, original | 325 + 872 + 701 actions, 215 + 174 + 173 s, no tempo changes | app9-2, races above |
| thread, original | tempo changes in | froze (app9-1) |
| thread, with fixes 1 and 2 in a private copy | 843 + 402 + 1183 actions, 197 + 235 + 183 s | no freeze, no freed memory; app9-3, app9-4 |
| thread, Intel helper set | 241 actions, 95 s, 26 helpers started | nothing new (the helper process itself had no sanitizer) |
| address + undefined, with fixes 1 and 2 | 938 + 1510 actions, 223 + 302 s, 24 takes, 72 render actions | no memory fault; app9-7 |
| ordinary | tempo changes, 4 seeds | 4 of 4 froze (app9-1) |
| ordinary | first automation points, 3 x 60 s | clean |
No block of any run had a NaN in the output (left channel looked at).
DSP under address + undefined sanitizer: maxdsp tests all 161 passed (in three goes because of a time limit), maxvocal tests all 22 passed (298 s); no report.

## macOS compile traps
- src/Main.cpp with every header, 9 engine units, all of maxdsp and maxvocal: clang 18 syntax check with macOS's integer types (size_t unsigned long, int64_t / uint64_t long long; a planted jmax (size_t, uint64_t) was caught): 0 errors.
- src/bridge/BridgeMain.cpp the same way: 1 error, Vst2Host.h:367, in the part for Linux only (dlerror); the Mac does not compile it.
- src/MacKeys.mm (maxKeepAwake too) against declarations written by hand for the Apple classes it uses: 0 errors; retain / release are balanced and the file is built without ARC. This proves syntax and types only, not Apple's real headers.
- `#if JUCE_MAC` parts of the headers: read, no size_t / int64 mix found. Not compiled: only the Mac can.
- Clang warnings in our files: nothing that changes behaviour (Main.cpp:18983 dangling else is only a warning; Warp.h:282 "may be uninitialized" is false, parseKey is asked first).

## Not reached
- The whole app window (MainComponent, its hooks) under a sanitizer; background workers of Match to Reference, Auto FX, stems, Max AI, media browser, Stream
- ARA, real AU / VST3 plug-ins, real Core Audio device changes, sleep and wake: only on the Mac
- The Intel helper's own process under a sanitizer (its code was read to the end: no finding)
- The thread sanitizer on the DSP tests (address + undefined only)
- The fixes as they went into 0.1.184
