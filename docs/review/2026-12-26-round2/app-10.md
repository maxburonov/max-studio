# App tester 10 - the devil's advocate: what the fixes broke (6f9c423 0.1.177 -> v0.1.180)
2026-12-26. Read: the difference of the source files. Run: the 0.1.180 binary (copy in /tmp/app10), small programs linked to the same objects, the old and the new maxdsp built side by side. Linux, 2 cores shared; nothing ran on a Mac.
Counts: HIGH 0, MEDIUM 3, LOW 1.

## Findings

### app10-1 [MEDIUM] [CONFIRMED, run] tracktion_WaveNode.cpp:3771-3790 (replaceStateIfPossible) - Undo of a cut behind the playhead leaves a hole in a stretched clip
- Steps: a clip that follows the tempo (or is transposed / has stretch markers) plays. Split it just behind the playhead, then Cmd+Z while the right half sounds. The same when the right half is deleted and the left half's end is pulled over it.
- What happens: the clip is silent for a moment, then fades in. Expected: it goes on, as it does at the cut itself.
- Why: the clip that comes back has the ID of the left half, so its old node is found by ID and the function returns. Only that node's stretchers go into voicesBefore; what sounds now is in the right half's node, which is not looked at.
- Proof (/tmp/app10/pl.cpp, hosted device, 48 kHz / 512, 2 tracks x 12 clips, counted: windows of 5 ms under a level, in 1 ms steps, so the numbers are approximate):

| action | silent ms, each edit (0.1.180) | with the fix below |
|---|---|---|
| cut (for comparison) | 0 0 0 0 0 | 0 0 0 0 0 |
| Undo of the cut, Signalsmith | 20 20 20 20 20 20 (first run 10 20 9 9 20) | 0 0 0 0 0 0 |
| the same with stretch markers | 84 85 85 41 52 42 (first run 41 41 42 31 32) | 0 0 0 0 0 0 |
| the same, Soloist | 9 10 10 10 10 | not run |
| 12 tracks | 20 10 20 20 21 | not run |
| right half deleted, left one pulled over it | 10 20 20 9 20 9 | 0 0 0 0 0 0 |

- Against 0.1.177: not measured (my program did not run on the old objects). By the code the stretcher was filled inside the block then: a late block instead of a hole.
- Fix (built and run on a private copy, /tmp/app10/fixsrc): after `replaceStateIfPossible (*oldWaveNode);` and before its `return`: when `oldWaveNode->stateHash != stateHash && ! isOfflineRender`, go through `nodeGraphToReplace->sortedNodes`; every other WaveNodeRealTime with a preparedStretch, the same audioFile hash and speedRatio, and the same `start - offset` in time AND beats: `voicesBefore.push_back (other->preparedStretch->getVoices())`. takeOverAt() already checks sound, pitch and place, so a wrong one is never taken.

### app10-2 [MEDIUM] [CONFIRMED, run] Warp.h:259 (li.setDenominator, c2-1) - a loop that follows the tempo, dragged from a 6/8 part into a 4/4 part, plays at half speed
- Steps: a song 6/8, from beat 24 on 4/4, 120 BPM. A 120 BPM loop in the 6/8 part, Follow Project Tempo: right. Drag it into the 4/4 part.
- What happens: it plays half as fast, while the clip still says speed 1. Expected: the same speed.
- Why: since c2-1 the loop keeps the note its beat is (denominator 8 here). Paste, Paste Time and a changed signature write it anew (TempoEdit::mapContent); a plain move does not. In 0.1.177 the denominator stayed 4, so by the code this direction was right then (not run on 0.1.177).
- Proof (/tmp/app10/sigmove.cpp): a file with a hit every 0.5 s, rendered after the move: hits at 0.005 and 0.995 s in 2 s; Tools::fileRate says 1, denominator 8.
- Next to it, older than these fixes: a MIDI note 0.5 s after its clip's start in 6/8 is 1 s after it once the clip is moved into 4/4. From 4/4 into 6/8 a loop should run twice as fast by the same rule (not run).
- Fix: one helper in TempoEdit, called after every move in time (ClipView's release, nudge, moves by Max AI, moves and copies of a section): k = denominator at the new start / at the old start; if k != 1, mapContent (clip.state, k, x*k, x*k, um), the Quantize as in mapClips, and the clip's start, length and offset set again in seconds.

### app10-3 [MEDIUM] [CONFIRMED by the code and a gain measured, 0.1.177 itself not run] tracktion_VolumeAndPan.cpp:206-211 (sound-6) - in an older project an instrument track that is played from another track is 3 dB louder
- Steps: a project from before: an instrument on track B without clips of its own, a MIDI track A with its output to B (several MIDI tracks on one Kontakt). Open it in 0.1.180.
- Why: 0.1.177 gave a track without clips the pan law (`stereo = anyClip && anyStereo`, false), 0.1.180 gives every track with a synth the stereo rule. The same comment keeps buses in older projects at their old level by "mix_busLaw"; the instrument line above it has no such guard.
- Proof (/tmp/app10/law.cpp, "mix_busLaw" off as in an older project): the law's gain at the centre is -3.01 dB (default law), now 0 dB; B renders at -13.13 dB without a clip and -13.13 with one, so the rule for stereo is used in both.
- Fix: for an older project (mix_busLaw off) keep the old rule only when the instrument is fed by another track: `if (! anyClip && (busLaw || ! isFedByOtherTracks (*at))) for (...) stereo = stereo || p->isSynth();`. An instrument that is only played live keeps the new, right level.

### app10-4 [LOW] [CONFIRMED for the time map, the paste itself read only] Clipboard.h:409-411, GridToAudio.h:296-306 - a tempo ramp loses its step count when the tempo map is copied
- Steps: a song with a tempo ramp whose signature was changed (4/4 to 6/8) after the ramp was made. Copy its tracks into an empty project (or Import from Project), which takes the tempo map. Or Grid to Audio before that ramp.
- Why: c2-1 keeps "maxRampSteps" on the tempo point; both places insert the point anew with bpm and curve only.
- Proof (/tmp/app10/ramp.cpp, 90 to 150 BPM in 6/8): the end of the ramp moves by 16.81 ms (8 quarters), 12.05 ms (16 quarters), 0.00 ms (32 quarters). Everything after it shifts against recorded audio by that much.
- Fix: after insertTempo, when the source point has "maxRampSteps", set it on the new one (`t->state.setProperty ("maxRampSteps", ..., um)`); in GridToAudio keep it in `Later`.

## Tried and not broken
| what | how | result |
|---|---|---|
| old projects, sound of our plug-ins | old and new maxdsp, same signal: every rack module (sound 0) at its defaults at 44.1 / 48 / 96 kHz, each control at two values at 48 kHz, three controls together; A-Type 24 settings, G-Bus, Tape, CompModel, Max Voice, Breath at three rates | 687 cases: 677 identical, 1 under -100 dB, 9 (Max Voice) -70 to -76 dB at the start, -110 dB or lower in the second half |
| rack, plugins-25 mailbox and the six made chains | 120 - 200 random changes in 4 ways (with blocks, between blocks, stopped, in groups), then against a fresh module | all modules agree (under -60 dB); four with a long memory only after a longer wait. No chain is lost |
| rack, two threads | thread sanitizer, 4 modules (London, U73b, Revival, Custom_Opto) | no race reported |
| stretchers handed over | cut, cut with markers, copy onto another track, two graphs at once, while playing | no hole, no crash; is the old graph still processed? read: the new one is swapped in between two blocks, no counter-example found |
| AudioFileCache pinned readers | read: every way a file leaves the list | purgeOrphanReaders() removes without looking at `users`, but it runs only with both cache threads stopped: safe |
| old offsets (keepOldOffsets) | read: every way a project is opened | all go through it once; new projects and copies carry the mark |
| record alignment | read with c9's numbers | order of the callback fits getUnloopedStartOfNextBlock; not measured again |
| the app | monkey test, seeds 7101 - 7103, 2500 steps each | 7500 steps, 133 undo / redo checks, 39 save / load checks, 0 failed, 3 clean exits |
| macOS compile traps | clang 18: engine playback and audio-files units; BridgeMain.cpp; the new key code of BridgeMain as Objective-C++ in a small copy; MacKeys.mm read | no new error. One old error in a Linux-only line (Vst2Host.h:367). The Mac-only parts themselves were not compiled |

## Hand test on the Mac (not findings)
1. First start of the build: the start-up window is there while macOS asks for the microphone; double-click a .maxs at that moment: it opens.
2. An input offset that was set by ear before 0.1.180: takes made while playing lie one buffer later now (c9-1), so that offset may have to go back.
3. A plain clip on the T9 drive after a jump: the audio thread no longer waits up to 3 ms for the file; listen for a missing first moment.

## Files
Difference read to the end: tracktion_WaveNode, AudioFileCache, CombiningNode, TrackMutingNode, AuxSendNode, MidiInputDeviceNode, EditNodeBuilder, EditPlaybackContext, DeviceManager, TransportControl, both input devices, Tempo.h, MidiList, the model files, VolumeAndPan, PluginManager, TimeStretch; TempoEdit.h and Handling.h whole; MacKeys, bridge/. Main.cpp: the whole difference, very long lines cut at 420 characters, test hooks only skimmed. maxdsp: RackDyn.h, RackCurve, AType, Tape, BreathControl; RackModule and MaxVoice nearly to the end (RackDyn.cpp and GBus.cpp by the comparison above).
In part: ExternalPlugin, Arrange (all but the last lines), Clipboard (lines 195 - 550), Project, Automation, Groove, Arranger, PianoRoll, RenderDialog, MaxRack, MaxLook, Bridge.
Not reached: ChannelStrip, Routing, MediaBrowser, SmartInspector, PluginWindow (but presets), MaxVoicePlugin, MaxSampler, ChannelEQ, AudioEditor, Tools, AutoFxDialog, Inspector, TopBar, Dialogs, MaxAI*, ChordTrack, Session, MatchReference, MaxVerb, MaxRemix, RebuildSong, ControlSurface, Stream, MissingAudio, the Settings files and the other small windows; recording and TempoEdit's Undo were not run by me.
