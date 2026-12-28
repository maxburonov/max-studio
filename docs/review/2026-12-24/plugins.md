Read in full: src/MaxVoicePlugin.h, MaxRack.h, MaxVerb.h, MaxComp.h, MaxSampler.h, MaxTape.h, MaxGlow.h, MaxAType.h, MaxHardware.h, MaxGBus.h, MaxBreath.h, MaxModule.h, DrumKit.h, QuickFX.h, ChainClipboard.h, MaxFresh.h, MaxVoiceHeard.h; in maxdsp the src + include of MaxVoice, VoiceTame, VoiceTune, VoiceSpace, VoiceColor, VoiceLearn, CompModel, GateModel, BreathControl, Rack* (all), FirConvolver, Tape, Enhancer, Dop361, AType, GBus, Adaa, SoundFeatures, vocal/PYin.cpp. Engine code followed where needed: PluginNode.cpp, Plugin.cpp (initialise / listeners), EditItemID remapping, juce ValueTree / AsyncUpdater / Identifier. Skipped: *.inc data and the preset tables (GBusPresets.h, ATypePresets.h: first lines only), maxdsp files these plug-ins do not use (AutoFx, BeatTrack, KeyFinder, NoteClean, QuantizeGrid, the other vocal/ files), the drawing's looks, maxdsp/tests and tools. Method: reading only; nothing was built or run.

Checked and found right: bypass keeps the latency for every plug-in with latency (PluginNode.cpp:146-162, 337-352 replaces the output with the delayed input), the reported latency is read after initialise() in PluginNode's constructor (so 44.1 / 48 / 96 kHz follow), Max Tape's, Max Glow's, Max Breath's and Max A-Type's latency equals the delay in their DSP.

## HIGH

### plugins-1 [HIGH] [CONFIRMED] src/MaxRack.h:157-159, 267-287 - a module removed from a rack slot keeps processing the sound
- Steps: Max Virtual Mix Rack, put a module in slot A, play, press the slot's X (or "Empty" in the menu, or the clear key, or Undo of the insert). The face goes empty, the sound does not change. Moving a module into an empty slot is worse: it then runs in both slots.
- Why: `rebuild()` hands the new module over through `incoming[i]`; for an empty slot that is a null pointer (:284). The audio side takes a hand-over only `if (auto* inc = incoming[i].exchange (nullptr))` (:158), so null means "nothing new" and `live[i]` stays. Nothing else ever clears `live[i]` (only the destructor; initialise() calls the same rebuild). A move sets `index`, every slot is rebuilt (:303), the emptied slot gets null and keeps its old module while the target slot gets a new copy. `slotLatency` is already 0 for the removed one, so a removed colour / console module also leaves the track 128 samples late. The self-test (Main.cpp ~10620) never empties a slot.
- Fix: an atomic flag per slot, `clearSlot[i]`, set in rebuild() when there is no module and reset when there is one; processRange (and preview) then moves `live[i]` to `retired[i]` and leaves it null.

### plugins-2 [HIGH] [CONFIRMED] src/MaxRack.h:307-309 - Undo of a knob's first move, and A / B, leave the old value in the sound while the face shows the default
- Steps: a rack module at its defaults, turn Attack once, Undo: the knob jumps back, the sound does not. The same: A at defaults, switch to B, turn a knob, back to A: A shows its defaults but sounds like B. The same again: choose the module that is already in the slot ("start at its defaults").
- Why: a knob never moved has no `k_...` property. Undo of the first move removes the property (juce ValueTree, `isAddingNewProperty`), A / B removes it in `copyPropertiesFrom` (:1223), setModule removes it (:111) and the `module` value is then unchanged, so there is no rebuild. In all three the listener returns at `if (! t.hasProperty (p)) return;`, so the running module is told nothing. It stays wrong until the slot is rebuilt.
- Fix: on a removed `k_` / `c_` property push the control's default (from `controlsOf (moduleOf (i))`) when the module has that control. The generation check already discards moves made for a module that was replaced.

### plugins-3 [HIGH] [CONFIRMED] src/MaxVoicePlugin.h:145-151 - Undo / Redo in Max Voice moves the knobs but not the sound
- Steps: drag Intensity (or any control, a module's on / off, the Tame mode), then Cmd+Z. The window shows the old value, the sound keeps the new one until another control is touched or the project is opened again. Undo of "Learn whole song" also leaves the learnt processing on.
- Why: values are written with the undo manager, but the DSP is set only by `applyState()` from `set()`, `resetKey()`, `switchAB()` and so on. The class does not override `valueTreePropertyChanged`, and the base version only calls `changed()` (Plugin.cpp:404-418). Undo writes the state directly, so applyState() and restoreSpectra() never run. After undoing a Tame mode change the real latency also differs from what the page says.
- Fix: override valueTreePropertyChanged, call the base, and for our own keys set a flag handled once in an async update: applyState(), plus restoreSpectra() for `voiceSpec`, `refSpec`, `learnt`. Keep it apart from the "wait for the audio thread" branch (plugins-6).

## MEDIUM

### plugins-4 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:253-312 - "Learn whole song" still running when the project is changed: crash
- Steps: press Learn whole song on a long vocal, open or make another project before it is done.
- Why: the detached thread keeps the plug-in alive (`keep`) but not its Edit. The finish on the message thread calls `edit.getUndoManager()` and writes the state (:302-307) after the Edit is gone; the plug-in is then also destroyed after its Edit. onEditAboutToChange (Main.cpp:493-519) does not stop it, and guardHolders looks at tracks and clips only. Besides, the last reference can be let go on the worker thread, which would destroy the plug-in there.
- Fix: do not hold the plug-in in the thread. Give the thread only the data and a shared "cancelled" flag; on the message thread find the plug-in through a weak reference (juce::WeakReference) and stop if it or the project is gone.

### plugins-5 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:135, 362 - the audio thread reads the project state and takes a lock in every block
- Steps: play with Max Voice on while turning controls, above all one that was never moved before (it adds a property).
- Why: applyToBuffer calls `mixPct()` -> `state.getProperty ("mix")`. (a) The `const char*` makes an Identifier: a CriticalSection in JUCE's string pool, shared with the message thread, once per 1024 samples. (b) The property array can be reallocated by the message thread at that moment: a read of freed memory, so a rare crash or a wrong Mix for one block.
- Fix: a `std::atomic<float> mixNow` set in applyState(); the audio thread reads only that.

### plugins-6 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:162-166, 483-488 - LIVE switched off while stopped: the message thread spins and the result does not come
- Steps: Tone page > LIVE, play the vocal, stop, wait until the track is quiet for 2 s, press LIVE again.
- Why: stopListening() waits until two more blocks have run; handleAsyncUpdate re-triggers itself until then. With "Rest plug-ins while stopped" (on by default, 2 s) PluginNode does not call a quiet plug-in, so `blocks` stands still and the update posts itself again without a pause: a core busy, the window slow, "learnt" missing until the next Play. The same with the audio device closed.
- Fix: a 50 ms Timer instead of re-triggering, and finish after about 200 ms in any case (feeding is off by then).

### plugins-7 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:138, 1185 - the synced echo and AUTO KEY follow the song only while the window is open
- Steps: (a) Max Voice with SYNC on, close its window, change the project tempo, play or render: the echo stays at the old tempo. (b) AUTO KEY without a learnt song: with the window closed the key heard is never used; the same passage is corrected differently with the window open.
- Why: `syncTempo()` and `refreshTune()` are called from the editor's timer; otherwise only applyState() (a control move or a new initialise) sets them. The tempo is also always the one at time 0, so a tempo change inside the song is ignored.
- Fix: a slow timer (4 Hz) in the plug-in, as Max Verb has, or the tempo taken in applyToBuffer from `rc.editTime` as Max Sampler does (MaxSampler.h:329).

### plugins-8 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:247-272 - "Learn whole song" reads the raw files: clip gain, clip speed and a second sample rate are ignored
- Steps: (a) a vocal clip with clip gain -8 dB: the learnt input gain and output level are for the file, so the compressor gets the voice 8 dB low and the output is off by about as much. (b) A clip with a speed other than 1, trimmed on the left: another part of the file is read. (c) A 44.1 kHz and a 48 kHz clip on one track: the second is added at the first one's rate, its pitch about 9 % off, which moves the Key and the low cut.
- Why: `Seg` holds file, offset and length only; the offset is not multiplied by getSpeedRatio() (other code does: AudioToMidi.h:21, AIGen.h:748), the clip gain is not read, `rate` is the first file's.
- Fix: keep the speed ratio and clip gain in Seg, use them, and resample a clip whose rate differs from the first.

### plugins-9 [MEDIUM] [CONFIRMED] src/MaxVerb.h:547-549, 710-715 - with a tempo change in the song the Gate runs off the grid, and a render can differ from playback
- Steps: Max Verb's Gate on, 120 BPM changing to 100 at bar 9, play after bar 9. Or park the cursor in the other tempo's part and render.
- Why: the song position in beats is computed as seconds x the current BPM / 60, which is right only when the tempo never changed before that point. The BPM comes from a message-thread timer at the transport's position, not at the time being rendered, so a render uses the cursor's tempo for the Gate and for synced Echo / Pre-delay throughout.
- Fix: `edit.tempoSequence.toBeats (rc.editTime.getStart())` and `getBpmAt (rc.editTime.getStart())` in applyToBuffer, as Max Sampler does.

### plugins-10 [MEDIUM] [CONFIRMED] src/MaxRack.h:162 + maxdsp/src/RackModule.cpp:190-326, RackCut.cpp:103-135 - rack knob moves allocate memory on the audio thread
- Steps: drag a knob of a compressor, a console / colour module or AirEQ's cut while playing at a small buffer: clicks are possible.
- Why: every queued move calls `setKnob (std::string, ...)` in processRange: map inserts, `pickCurve()` builds a map of vectors of strings, `updateDyn()` builds vectors, variants rebuild vectors. pickCurve also primes a new chain with 4608 samples at once. RackCut::process builds a new vector every 32 samples while the frequency glides. A module replaced a second time is deleted there too (:159). The file's header says none of this happens.
- Not measured: how long a move takes on his Mac.
- Fix: compute the parameters on the message thread and hand over plain values (indices and weights for curve modules, the CompModel / GateModel Params for dynamics); a fixed array of sections in RackCut.

### plugins-11 [MEDIUM] [SUSPECT] src/MaxRack.h:178-181 - a slot that is switched off, or silenced by another slot's solo, still applies its OUT GAIN
- Steps: OUT GAIN +6 dB on a slot, switch the slot's power off: the signal stays 6 dB up.
- Why: the gain is applied whenever a module is present, not only when it runs. The file's header says the others "pass dry". An on / off comparison is therefore not a true one.
- What would settle it: his word on whether the gain belongs to the module or to the slot. Fix, if it belongs to the module: apply it only when `run` is true.

### plugins-12 [MEDIUM] [CONFIRMED] src/MaxRack.h:991-997 - a click on a slot tab does not bring that slot into view
- Steps: click tab F, G or H while A - E are shown: the slot is chosen but stays out of sight. Without a sideways wheel the only way there is to drag a slot.
- Why: the first tab loop (:991, picking up a slot to drag) returns for every tab, so the second one (:996), which sets `first`, is never reached; mouseUp without a drag does not scroll either.
- Fix: in mouseUp, when a slot was pressed and not dragged and is not visible, set `first` as line 997 does; delete the dead loop.

### plugins-13 [MEDIUM] [CONFIRMED] src/ChainClipboard.h:86-93 - plug-ins pasted into another project keep the old project's side-chain source
- Steps: copy the plug-ins of a bass whose compressor is fed by the kick, open another project, paste. If a track there has the same ID number, the compressor is driven by that unrelated track.
- Why: `sidechainSourceID` is copied with the state. remapIDs changes only IDs declared inside the copied tree (EditItemID applyNewIDs leaves others as they are), and IDs count from 1 in every project - the reason `projectToken` was added for routing, but chains do not use it.
- Fix: write projectToken into MAXCHAIN as in MAXROUTING; on paste with another token remove `sidechainSourceID` (or match the source by name).

### plugins-14 [MEDIUM] [CONFIRMED] src/DrumKit.h:415-418 - closing the Drum Kit window during "Pick all again" lets the worker read freed memory
- Steps: Pick all again (the first time up to 600 files per sound are listened to), close the window before it ends.
- Why: the thread's stop test is `[&] { return generation.load() == gen; }`, which reads the Editor's member through `this`; only the finish is guarded by the SafePointer. After the window is gone every file checked reads freed memory: a possible crash, or a worker that runs on.
- Fix: a `std::shared_ptr<std::atomic<int>>` for the generation, captured by value and raised in ~Editor.

## LOW

### plugins-15 [LOW] [CONFIRMED] src/MaxVoicePlugin.h:353 - a stereo track with sound only on the left is moved to the centre
- Steps: a stereo ad-lib file panned hard left (the right side digital silence) through Max Voice: it comes out in the middle. Hard right stays right.
- Why: any block with an exactly silent right side and sound on the left is taken for a mono track, block by block.
- Fix: decide it from the node's input channel count, not from the audio.

### plugins-16 [LOW] [CONFIRMED] src/MaxBreath.h:70, src/MaxGBus.h:96 - buffers sized on the audio thread in the first block
- Why: `bypassLine.assign (0.2 s)` and, on a mono track, `monoBuf.setSize` run in applyToBuffer; initialise() does not size them.
- Fix: size both in initialise().

### plugins-17 [LOW] [CONFIRMED] src/MaxGBus.h:317-327, src/MaxSampler.h:697-709, 717, 793 - changes without an undo step of their own
- Steps: Max G-Bus knobs by the wheel; Max Sampler's mode, layer on / off, Loop, Reverse, Sync, Glide, Voices and Root. Done right after another edit, one Undo can take both back.
- Why: no beginNewTransaction / MaxWheel::step (the engine's own idle timer usually separates them).
- Fix: add it, as the other windows do.

### plugins-18 [LOW] [CONFIRMED] src/MaxComp.h:945 - IN / OUT above 0 dBFS is shown with a minus
- Steps: a hot vocal peaking at +3 dBFS reads "-3.0".
- Why: a fixed minus sign in front of `std::abs (dB)`.
- Fix: the sign from the value.

### plugins-19 [LOW] [CONFIRMED] src/MaxGBus.h:323, src/MaxComp.h:547-548 - a sideways scroll steps the stepped knobs down
- Steps: a horizontal trackpad move over Attack / Release / Ratio (G-Bus): each event turns the knob one step down. In Max Comp's classic window an event with no movement does the same to the character and SC HPF.
- Why: `deltaY > 0 ? 1 : -1` also counts 0 as down.
- Fix: return when the delta is 0.
