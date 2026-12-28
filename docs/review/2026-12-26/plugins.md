# plugins - big test of 0.1.177

Method: all listed files read; small programs in /tmp/plugins, linked against the existing objects, rendered our plug-ins and read their parameters ("measured" below = such a run). No window was clicked on a screen and no third-party plug-in was run: window findings come from the code. "verified" after a fix = the fix was compiled in a copy in /tmp/plugins and measured again. Overlaps with others: session-14 (A/B), session-23 (Intel undo), commands-34.

## Part 1 - findings

### plugins-1 [HIGH] [CONFIRMED] tracktion_AutomatableParameter.cpp:1244 - Undo / Redo of a knob in our own plug-ins (and of the fader / pan) changes only the saved text: sound and knob stay
- Steps: Max EQ, turn a gain 0 -> +6 dB, Cmd+Z. The knob and the sound stay at +6, the state says 0; the project opens later with 0.
- Why: `attachedValue->updateIfMatches (v, i)` only calls `forceUpdateOfCachedValue()`; `Cmd::undo` (Main.cpp:15718) and the undo arrows only call `um.undo()`; `updateFromAttachedValue()` is called only from the restore functions. Measured, set 0.3 -> 0.8, then `um.undo()`: not back in EQ 169 of 169, Verb 21/21, Comp 3/3, Breath 3/3, Glow 4/4, Tape 4/4, G-Bus 6/6, A-Type 15/15, Transient 4/4; the track's volume parameter also stayed (0.9, state 0.5). Rack and Voice are not affected (no automatable parameters).
- Fix (verified for undo: 0 not back in all of these, fader too; redo not run): before `listeners.call (&Listener::currentValueChanged, *this);` add `if (getEdit().getUndoManager().isPerformingUndoRedo() && ! isAutomationActive()) attachedValue->updateParameterFromValue();`

### plugins-2 [HIGH] [CONFIRMED] tracktion_ExternalPlugin.cpp:1629-1671 - MIX of a hosted plug-in with latency adds an undelayed dry signal: comb filter or doubling
- Steps: a limiter, a linear-phase EQ or any Intel plug-in (always 512 samples or more late), header MIX at 50 %. From the code, not measured with a real plug-in.
- Why: `dryAudio` is copied from the input block and added after `processBlock` without the plug-in's latency. Also `applyGain (0, n, wet)` steps once per block when MIX moves.
- Fix: a dry delay line per channel of `latencySamples`, allocated in initialise and when the latency changes; write the input to it always, read the delayed samples into `dryAudio` before `addFrom`. Use `applyGainRamp` / `addFromWithRamp` from the last block's values.

### plugins-3 [HIGH] [CONFIRMED] maxdsp/src/RackCurve.cpp:41 - the rack's console, tape, preamp and mic modules sound different at 44.1 and 96 kHz: about 4 dB / 2.5 dB quieter
- Steps: Hollywood, London, New York, Revival, FG-73, FG-76, Blackbird, Classic Instruments, Classic Tubes, VCC Channel or VCC MixBuss in a 44.1 or 96 kHz project; compare with 48 kHz.
- Why: `FirConvolver::resample48k (rackcurve::fir (s), sampleRate, 32)` assumes the FIR's peak at tap 32, but these FIRs peak at tap 0, so half of the interpolation sinc is cut off. Measured against 48 kHz: about -4 dB at 44.1 kHz (top end -1.7), about -2.5 dB at 96 kHz. EQ and dynamics modules agree within about 0.3 dB (Custom Opto -0.95 dB at 16 kHz, 44.1 kHz). At 48 kHz, the user's usual rate, there is no fault.
- Fix (padding verified exact): when `sampleRate != 48000` and the FIR's peak index is 0, insert 32 zeros in front, resample with peak 32, and add `lround (32 * sampleRate / 48000)` to `latency()`.

### plugins-4 [HIGH] [CONFIRMED] src/Plugins.h:170 - Transient "Clip guard" (on by default) tears the loudest hits
- Steps: Transient on drums, Attack up, until a peak passes 0.98.
- Why: `if (guard && std::abs (wet) > 0.98f) wet = 0.98f * std::tanh (wet / 0.98f);` jumps: just above 0.98 the output falls to 0.746. Measured on a sine peaking over 0.98: sample steps of 0.23 of full scale (the sine's own: 0.01).
- Fix: `const float a = std::abs (wet), t = 0.8f, c = 0.98f; if (guard && a > t) wet = std::copysign (t + (c - t) * std::tanh ((a - t) / (c - t)), wet);`

### plugins-5 [HIGH] [CONFIRMED] src/PluginWindow.h:785-788, 936-949 - a factory preset from the menu and "Randomize settings" cannot be undone
- Steps: a set-up vocal plug-in, preset name > a factory preset (or ... > Randomize settings), then Undo.
- Why: the menu calls `ext->setCurrentProgram (i, true)` without the undo step that the arrows use (`PluginStateUndo::run`, :853); Randomize opens a transaction but only flushes the state.
- Fix: wrap both in `PluginStateUndo::run (*ext, "preset" / "randomize", [&] { ... });`.

### plugins-6 [MEDIUM] [CONFIRMED] maxdsp/src/RackModule.cpp:255 (pickCurve) - in the rack's colour modules only the knob moved farthest is heard
- Steps: VCC Channel, turn Drive, then a little Input: Input does nothing. FG-73 / FG-76: Phase kills Virtual Drive.
- Why: pickCurve takes one measured curve, that of the control farthest from its default. Measured: 11 dead pairs each in Hollywood, London, New York (Mode, Color, Saturation, High-Pass); VCC Channel / MixBuss: Console kills Drive and Input, Drive kills Input; mics: Intensity against Microphone, Microphone against Proximity.
- Fix: phase as an exact sign flip, Input as an exact gain in front, High-Pass through RackCut; for the rest multiply the curves' differences from the default. Until then grey out the knob that is not heard. This changes the sound of saved projects: keep the old way for old states.

### plugins-7 [MEDIUM] [CONFIRMED] src/MaxVoicePlugin.h:503, maxdsp/MaxVoice.h:127 - Max Voice: MATCH back to automatic shows the automatic value but keeps the old sound
- Steps: MATCH to 100 %, double-click it (or A/B, "Every knob back to automatic").
- Why: `if (matchAmount() >= 0) mv.setMatchAmount (...)` has no else; `matchUser` never returns to -1. Measured: window 41 %, curve stays -2.57 dB; the same settings opened fresh give -1.08 dB.
- Fix: `void setMatchAuto() { matchUser = -1; }` in MaxVoice, called in the else, before `mv.setIntensity (intensity())`.

### plugins-8 [MEDIUM] [CONFIRMED] maxdsp/src/VoiceColor.cpp:45 - Max Voice starts with a thump
- Steps: Max Voice with COLOR on, silence at the start, render or play.
- Why: after `reset()` the shaper's previous value is 0 while its bias is `gb`. Measured with silent input: -36.9 dBFS in the first 50 ms, followed by its echo and reverb; COLOR off: -300 dB.
- Fix (verified, -300 dB): `for (auto& a : adaa) { a.reset(); a.prev = gb; }`

### plugins-9 [MEDIUM] [CONFIRMED] src/MaxBreath.h:109, src/MaxVoicePlugin.h:479 - LISTEN left on in Max Breath or in Max Voice's TAME goes into the render
- Steps: switch LISTEN on, forget it, export.
- Why: `s.listen = listenV.get();` and `flag ("tDelta", false)` do not look at rendering, and both are saved. Measured while rendering: Breath, a sung tone -300 dB (gone); Voice -52.9 dB instead of -14.7. The EQ's solo was fixed for this on 24 December, these were not.
- Fix: `s.listen = listenV.get() && ! rc.isRendering;` and in Voice a rendering flag, set in applyToBuffer, that switches delta off.

### plugins-10 [MEDIUM] [CONFIRMED] src/MaxRack.h:179 - removing a soloed rack module bypasses the whole rack
- Steps: module in A, solo B, remove B's module.
- Why: `anySolo |= soloFlag[i].load()` also counts empty slots. Measured: Trimmer +24 dB in A gives 0.00 dB.
- Fix: `anySolo |= soloFlag[i].load() && live[i].load() != nullptr;` and clear the slot's solo in `setModule (i, "")`.

### plugins-11 [MEDIUM] [CONFIRMED] maxdsp/src/RackModule.cpp:369 - FG-S, FG-N and CS-EQ are later than they report
- Steps: one of them on a track that is also heard over a parallel path: comb filter.
- Why: `latency()` leaves out the delay of the "_F_" FIRs. Measured at 48 kHz: FG-S, FG-N 160 (reported 128), CS-EQ 320 (reported 256).
- Fix: add the peak index of each such FIR (`lround (32 * sr / 48000)`, twice for CS-EQ).

### plugins-12 [MEDIUM] [CONFIRMED] src/PluginWindow.h:638; ChannelEQ.h:1607, MaxAType.h:281, MaxComp.h:468, MaxFresh.h:201, MaxGBus.h:282, MaxGlow.h:355, MaxModule.h:218, MaxRack.h:1007, MaxTape.h:257 - the undo arrows in plug-in windows undo other things
- Steps: edit a clip, then press the undo arrow in Max EQ's window: the clip edit is undone. Or two instances of one hosted plug-in: Undo in the first takes back the change in the second.
- Why: our windows call `um.undo()` without a look; the header compares only the name (`startsWith (plugin.getName() + ":")`).
- Fix: remember the itemID of the plug-in with each plug-in step; one shared `undoIfMine (plugin, redo)` for the header and all our windows; the arrow is grey when the last step is not its own.

### plugins-13 [MEDIUM] [CONFIRMED] src/PluginWindow.h:1233 - "Generic controls" blocks the whole program while it is open
- Steps: ... > Generic controls, then press play in the main window or move the plug-in's own window.
- Why: `o.launchAsync()` puts the dialog in the modal state.
- Fix: `auto* w = o.create(); w->setVisible (true);` in a window that deletes itself on close, and is closed with the plug-in's window and with the project.

### plugins-14 [MEDIUM] [CONFIRMED] src/PluginWindow.h:49-53 - Generic controls: a typed value is read as 0..1
- Steps: the box says "-6 dB", type -12: the parameter goes to its minimum.
- Why: only the text-from-value function is set. Our own parameters also read "25 %" as 25 and clamp to 100 % (Verb, Comp, Glow, Tape), and Breath's Reduce "-12.0 dB" becomes 0.
- Fix: `slider.valueFromTextFunction = [this] (const String& t) { return param.stringToValue (t); };` with the slider's range in mind, and divide by 100 in the percent parameters' text-to-value functions (range 0..1); Reduce takes the absolute value.

### plugins-15 [MEDIUM] [CONFIRMED] src/PluginWindow.h:217 - the header's MIX does not follow Undo or automation
- Steps: MIX 100 -> 50 %, Undo: the knob stays at 50; the next drag starts from there.
- Why: `mix.value` is read only in the constructor and in loadPresetFile (:817).
- Fix: in timerCallback, when the mouse is not down on `mix`: read `wetGain->getCurrentValue()`, set `mix.value` and repaint if different.

### plugins-16 [MEDIUM] [CONFIRMED] src/PluginWindow.h:607 - MIX by the wheel jumps
- Steps: scroll over MIX with a trackpad; then with Shift.
- Why: `set (value + (w.deltaY > 0 ? 0.05f : -0.05f))`: every event is 5 %, a trackpad sends dozens; with Shift a Mac scrolls sideways (deltaY 0), so it always goes down. No undo step of its own.
- Fix: `const float d = w.deltaY != 0 ? w.deltaY : -w.deltaX;` move by `d * (shift ? 0.02f : 0.2f)`, return when d is 0, one named undo step per scroll.

### plugins-17 [MEDIUM] [CONFIRMED] src/PluginWindow.h:610-611, 870-882 - A/B of hosted plug-ins loses a setting, and forgets everything when the window closes
- Steps: (1) A > B, Undo, then A: B's settings are overwritten (same as session-14). (2) Set up B, close and reopen the window: B is gone and the preset name says "Default".
- Why: `abState`, the slot and `presetName` live in the window only; Undo does not move the slot. MIX is not part of A/B either.
- Fix: put the slot index into the undo action; keep both states, the slot and the preset name in `plugin.state` (undo manager nullptr); use stateOf / the "wet" value for MIX.

### plugins-18 [MEDIUM] [CONFIRMED] src/ChannelEQ.h:1649 - a click on a switched-off EQ point switches it on
- Steps: switch a band off, click its point to look at it.
- Why: `if (pr.on->getCurrentValue() < 0.5f) pr.on->setParameter (1.0f, ...)` in mouseDown.
- Fix: do this in mouseDrag, once the drag has really begun.

### plugins-19 [MEDIUM] [CONFIRMED] maxdsp/src/AType.cpp:166, 194 - Max A-Type: LINK off still gives both sides one common gain
- Steps: back panel, LINK off, loud right and quiet left side.
- Why: `0.5 * (|s0| + |s1|)` drives one gain. Measured, L -40 dB and R -6 dB: both get -20.76 dB; L alone would get +10.58.
- Fix: with scLink false keep envelope, gain and gate per channel. Changes projects saved with LINK off.

### plugins-20 [MEDIUM] [CONFIRMED] maxdsp/src/MaxVoice.cpp:460, 480, 503 - Max Voice: COLOR, AIR's width / doubler and SPACE are silent when TONE and DYNAMICS are off
- Steps: switch TONE and DYNAMICS off; the cards of COLOR, AIR and SPACE still show ON.
- Why: `&& (toneOn || dynOn)` in the three places.
- Fix: remove that condition.

### plugins-21 [MEDIUM] [CONFIRMED] src/MaxVerb.h:696 - Max Verb presets leave Freeze, Echo, Gate and Output as they were
- Steps: Freeze on, then the preset "Snare Plate": an endless tail.
- Why: loadPreset sets 15 parameters only. Measured after a preset: freeze 1, echo 0.50, gate on, Output +6 dB, pre-delay 500 ms (synced) instead of the preset's 25 ms. The same kind: Comp presets leave Knee and Auto gain, EQ presets Output, Auto gain and Linear, Glow presets Auto gain, Tape presets Hiss.
- Fix: in loadPreset set freeze, echo level, gate, clean, output, sync and duck release to their defaults first; the same in the others.

### plugins-22 [MEDIUM] [CONFIRMED] src/MaxVerb.h:372-386 - turning SPACE in Max Verb while it plays crackles
- Steps: sound through Max Verb, turn SPACE, Pre-delay or Output, or automate them.
- Why: the line lengths `len[k]` jump per block. Measured with a 200 Hz sine at -12 dBFS (peak of the second difference; about -68 dB at rest): Size -12 dB, Pre-delay -31, Mod Depth -27, Output -35, High Cut -41, Mix and Ducking -48.
- Fix: read the old and the new lengths and crossfade over about 50 ms; Output, Mix and Duck per sample with a 20 ms smoother.

### plugins-23 [MEDIUM] [CONFIRMED] maxdsp/src/BreathControl.cpp:29-35 - Max Breath: Auto-learn OFF does not keep the learnt voice
- Steps: let it learn, Auto-learn off, reopen the project or render.
- Why: `reset()` clears voiceLevel, floor and voiceSeen always, and nothing is saved. Measured: learnt 1 -> 0 after reset.
- Fix: with learn off keep them in reset(); save voiceDb / floorDb in the state and give them back when loading.

### plugins-24 [MEDIUM] [CONFIRMED] src/MaxVerb.h:795 - Max Verb's Duck knob overwrites Duck release
- Steps: More page, set Duck rel. to 1000 ms, then move Duck: the release is 200-500 ms.
- Why: `plugin.duckRelease->setParameter (200.0f + 300.0f * v, ...)` on every move.
- Fix: remove that call.

### plugins-25 [MEDIUM] [CONFIRMED] maxdsp/src/RackModule.cpp:191 (called at src/MaxRack.h:167), src/ChannelEQ.h:579 - knob moves still allocate memory on the audio thread (half-done fix of 24 December)
- Steps: turn or play back a knob of a rack dynamics or colour module in a full project: risk of a dropout; none was measured.
- Why: measured 20-74 allocations per `setKnob` in dynamics and curve modules, 0-2 in the EQs (FG-N 34). `spectral.setBands (target)` runs in the EQ's audio callback on each move of a Spectral band (from the code).
- Fix: compute the module's parameters on the message thread and hand over a plain struct, as with the modules themselves.

### plugins-26 [MEDIUM] [CONFIRMED] src/Bridge.h:375-381, 611-614 - a crashed Intel plug-in makes its track early, and he learns of it only if its window is open
- Steps: the helper process dies during playback.
- Why: audio passes undelayed while the reported latency (512 samples or more) stays; `hasCrashed()` is used only by the editor. Its text says "Remove it and add it again", which loses the settings; ... > Reload plugin keeps them.
- Fix: on that path delay the audio by the reported latency; a notice in the main window; the text "Use ... > Reload plugin (the settings are kept)."

### plugins-27 [MEDIUM] [PLAUSIBLE] src/bridge/BridgeMain.cpp:529-538 - an Intel plug-in's sound can break when its state is read during playback
- Steps: play longer than 3 minutes (recovery copy, Project.h:1622), or save a preset / press A/B while playing.
- Why: getState pauses the audio until `getStateInformation` returns. Not run with a real plug-in.
- Fix: read the state without pauseAudio (hosts do this for VST3 / AU), or pause only for formats that need it.

### plugins-28 [MEDIUM] [PLAUSIBLE] src/PluginWindow.h:127, 147, 806, 877 - a mono plug-in on a stereo track: preset, A/B, paste and undo reach the left side only
- Steps: a plug-in that runs as two mono instances, load a preset.
- Why: only `getAudioPluginInstance()` gets the state; `syncDualMono()` is called only at tracktion_ExternalPlugin.cpp:1207 and 2079. Settings that are not parameters stay old on the right.
- Fix: call `ext->syncDualMono()` after each setStateInformation (make it public, now private at ExternalPlugin.h:245).

### plugins-29 [MEDIUM] [CONFIRMED] src/PluginWindow.h:798-806 - "Paste settings" accepts the settings of another plug-in
- Steps: Copy settings in one plug-in, Paste settings in another.
- Why: "MAXPLUGINSTATE:" carries no plug-in id; the foreign state goes to `setStateInformation`.
- Fix: put `ext->desc.createIdentifierString()` in the text, compare, else flash "These settings are from another plug-in".

### plugins-30 [MEDIUM] [CONFIRMED] src/PluginWindow.h:794, 826-833 - "Save preset" overwrites an existing name without asking, and "Default saved" appears even if writing failed
- Steps: save a preset under a name that exists.
- Fix: if the file exists, move the old one to the trash or save as "name 2" and say so; check the result of `PluginPresets::save`.

### plugins-31 [MEDIUM] [CONFIRMED] src/PluginWindow.h:1064, 1154 - after "Reload plugin" knob moves in the open window are no undo steps any more
- Steps: ... > Reload plugin, turn a knob, Undo.
- Why: `paramUndo` is made only in the window's constructor and stays tied to the old instance.
- Fix: make `paramUndo` again in recreateEditor().

### plugins-32 [LOW] [CONFIRMED] src/PluginWindow.h:768-775, 674-678, 1050, 1057 - small faults of the plug-in window
- The star on a factory preset never brings it into the favourites (only user files are listed). The side-chain chip is lit but says "off" after the source track was deleted. After reopening, the title shows the plug-in's name, not the name given with Rename. A resized window does not come back in its size. AraPanel's title does not follow a clip rename.
- Fix: list favourite factory programs too; light the chip only when the source exists; use the custom name in the title; store width / height in resized().

### plugins-33 [LOW] [CONFIRMED] src/ChannelEQ.h:140, 669, 1671-1673, 1848 - Max EQ, small faults
- On a mono track a Right / Side band works in Natural (+6 dB measured) but not in Linear (0 dB). Q is enabled but without effect at 6 dB/oct. GAIN NOW shows 0 for a Spectral band with a positive range (`jmin` only). A point jumps to the pointer at the first drag pixel, Shift = fine does not work on points, and the graph is +-18 dB while gains go to +-24. Pressing Shift in the middle of a knob drag jumps (in all our editors).
- Fix: treat Side / Right on mono alike in both modes; disable Q there; take the value with the largest magnitude; keep the grab offset; restart the drag's start values when Shift changes.

### plugins-34 [LOW] [CONFIRMED] src/MaxTape.h:68 - Max Tape: HISS "Auto" and "Off" do the same
- Fix: remove "Auto", or let it do what its name says.

### plugins-35 [LOW] [CONFIRMED] src/MaxGBus.h:102 - Max G-Bus: with IN off the needle stays where it was; the RATE scale is wrong
- Measured: IN off, needle stays at 15.23 dB. The scale prints 1, 3, 5 ... 60 evenly on a skewed knob: at "3" it is 1.5 s, at "5" 4.0 s, at "40" 37 s.
- Fix: `grShown = k.in ? comp.grDb.load() : 0.0f;` place the numbers through the parameter's own range.

### plugins-36 [LOW] [CONFIRMED] src/MaxAType.h - Max A-Type: the GR meter shows 6 dB of reduction as "+6" in red; the mouse wheel does nothing; the IN reading stays after bypass
- Fix: show the sign; add the wheel as in the others; reset the reading when bypassed.

### plugins-37 [LOW] [CONFIRMED] src/MaxVoicePlugin.h:853-886, 1013, 1036 - Max Voice, small faults
- "Listen again" starts Learn whole song instead of listening. "Every knob back to automatic" leaves Drive, Even/Odd, Focus, Warmth, Echo and Reverb. The first click on SMOOTH joins the previous undo step. No wheel anywhere.
- Fix: give Listen again its own action; add the six keys to the list; open the transaction before pageDrag.

### plugins-38 [LOW] [CONFIRMED] src/MaxRackFacesData.inc:9, 69; src/MaxRack.h - Max Virtual Mix Rack, small faults
- VCC Channel and VCC MixBuss have a drawn knob (at 158, 430) with no control behind it. FG-116, FG-116 Modern and FG-116 Vintage have a "Compression" control that is not on their face. The wheel over two knobs within 0.6 s is one undo step. A slot switched on again first plays a few ms of old sound. Double-click does nothing on faders and sliders.
- Fix: remove the drawn knob or give it its control; put Compression on the face or take it out; one step per control; reset the module when it is switched on.

### plugins-39 [LOW] [CONFIRMED] output and level knobs step per block in our other plug-ins
- Measured as in plugins-22: A-Type Output -39 dB (Mode switch -12), G-Bus Make-Up -45, Transient Sustain -43 / Attack -52, Glow Level -50 / Comp -51 / Wet -53, Tape Input -52. Max Comp and Max EQ are clean. Audibility not judged.
- Fix: a 20 ms per-sample smoother on these gains.

### plugins-40 [GAP] [CONFIRMED] our own plug-ins have no user presets
- Factory lists only: no save, no favourites; Max Voice has no presets at all; the rack's CHAIN box always says "Manual" and saves no chain. G-Bus and A-Type have no A/B. None shows that a preset was changed.
- Fix: a common "Save preset..." in the preset menus (the state as a file, as PluginPresets does); needs a design for the rack.

### plugins-41 [GAP] [CONFIRMED] no value can be typed in our plug-in windows, and some knobs show no number
- G-Bus, A-Type's front (Amount, Mix) and the rack's measured faces print no value. Double-click = default everywhere.
- Fix: a common number box (for example Cmd-click on a knob), and the value in a bubble during a drag.

### plugins-42 [GAP] [CONFIRMED] Max Virtual Mix Rack and Max Voice cannot be automated; Max Comp has no external side-chain
- "This plugin has no parameters to automate". Max Comp only has the internal SC HPF, so kick-to-bass ducking needs another plug-in. G-Bus AUTO FADE cannot be automated, and a render started with it on fades.
- Fix: for Voice at least Intensity, Output, Mix and the card switches as parameters; for Comp two more input names in getChannelNames and the key in the detector.

### plugins-43 [GAP] [CONFIRMED] Intel plug-ins: values in automation and generic controls are raw numbers ("0.503"), and only Space reaches Max Studio from their windows
- The protocol has a paramInfo message that nobody uses. Cmd+Z, Cmd+S and Esc do nothing there.
- Fix: ask paramInfo for the text of the shown value; pass these keys on like Space.

### plugins-44 [GAP] [CONFIRMED] Max EQ "Natural" is steeper near the top at 44.1 / 48 kHz
- Measured high cuts near Nyquist: 6 dB/oct gives 6.6, 48 dB/oct gives 54.4. Linear is there for exact work. No change needed now.

## Part 2 - inventory

"(n)" = n elements in the row; no number = one. "ok" = followed in the code to its end; "ok, measured" = also rendered.

### Plug-in window (header)
| element | what it does | verdict |
|---|---|---|
| Power | bypass, timing kept | ok |
| Track chip | menu, go to a track's plug-ins | ok |
| Preset name | menu | ok |
| Menu: favourites | user presets with a star | plugins-32 |
| Menu: your presets | load | plugins-28 |
| Menu: factory | load a program | plugins-5 |
| Menu: Save preset | write a file | plugins-30 |
| Menu: Set as default | write the default | plugins-30 |
| Menu: Clear default | remove it | ok |
| Menu: Reset to factory | first state | ok |
| Menu: Copy settings | to the clipboard | plugins-29 |
| Menu: Paste settings | from the clipboard | plugins-29 |
| Menu: Show folder | Finder | ok |
| Previous / next (2) | step through presets, undoable | ok |
| Star | favourite | plugins-32 |
| A, B, copy A to B (3) | compare | plugins-17 |
| Undo, redo (2) | this plug-in's changes | plugins-12, 31 |
| Side-chain chip | choose the source | plugins-32 |
| Latency chip | shows the delay | ok |
| MIX drag, Shift-drag, double-click (3) | dry / wet | plugins-2, 15 |
| MIX wheel | dry / wet | plugins-16 |
| Automate | choose a parameter | ok (rack, Voice: plugins-42) |
| Pin | window on top | ok |
| "..." compact items | the hidden header buttons | ok |
| "..." Generic controls | sliders for all parameters | plugins-13 |
| "..." Randomize | random values | plugins-5 |
| "..." Rename | own name | plugins-32 |
| "..." Reload | new instance, settings kept | plugins-31 |
| Close, move, keys (3) | window | ok (Cmd+W: commands-34) |
| Resize | window size | plugins-32 |
| Thumbnail | picture for the lists | ok |
| Generic: slider | value | ok |
| Generic: typed value | value | plugins-14 |
| Generic: scroll | list | ok |

### Monitor, Transient, melodic-editor panel
| element | what it does | verdict |
|---|---|---|
| Monitor: mono, polarity, DIM, reference (4) | listening | not proved (read, not rendered) |
| Transient: attack, sustain (2) | shape | plugins-39 |
| Transient: speed, mix, mode (3) | shape | ok |
| Transient: clip guard | limit | plugins-4 |
| Panel: Refresh, Float, Close (3) | panel | ok |
| Panel: analysis bar | progress | ok |
| Panel: title | clip name | plugins-32 |

### Intel bridge
| element | what it does | verdict |
|---|---|---|
| Load, spare process, preload (3) | start | not proved (needs a Mac) |
| Scan, blacklist (2) | find plug-ins | ok |
| State read | save | plugins-27 |
| State write | load | ok |
| Parameters, gestures (2) | knobs, undo | ok; undo during play: session-23 |
| Parameter texts | automation | plugins-43 |
| MIDI, transport, latency change (3) | host data | ok (SysEx not carried) |
| Editor follow | window | not proved (needs a Mac) |
| Keys | shortcuts | plugins-43 |
| Hang / crash | bypass | plugins-26 |

### Max EQ
| element | what it does | verdict |
|---|---|---|
| Previous, next, preset menu (3) | presets | plugins-21 |
| A, B (2) | compare | ok |
| Natural, Linear (2) | phase; latency 0 / 4608 at 48k | ok, measured; mono: plugins-33 |
| Analyser off / pre / post (3) | display | ok |
| Undo, redo (2) | project undo | plugins-1, 12 |
| Power | bypass | ok |
| Graph: double-click, Delete, arrows, right-click menu, Option-click solo, wheel Q, hover (7) | bands | ok |
| Graph: click on a point | select | plugins-18 |
| Graph: drag a point | freq, gain | plugins-33 |
| Band: power, shape, mode, stereo, solo, remove (6) | band bar | ok |
| Static, Dynamic (2) | band kind | ok, measured |
| Spectral | band kind | ok, measured; plugins-25 |
| Stereo, L, R, M, S (5) | placement | ok, measured; mono: plugins-33 |
| Freq, Gain / Slope (2) | Hz, dB, dB/oct | ok, measured |
| Q | width | plugins-33 |
| Threshold, Range (2) | dynamics | ok, measured |
| GAIN NOW | reading | plugins-33 |
| Output, Auto gain (2) | level | ok |
| Meter, resize (2) | window | ok |

### Max Comp (new and classic look)
| element | what it does | verdict |
|---|---|---|
| Preset previous, next, menu (3) | presets | plugins-21 |
| A, B (2) | compare | ok |
| Undo, redo (2) | project undo | plugins-1, 12 |
| Power | bypass | ok |
| Character keys (one group) | sound | ok, measured |
| Amount, Ratio, Knee (3) | 2:1 - 20:1 | ok, measured (Knee read) |
| SC HPF | detector | ok |
| Output, Mix, Auto gain (3) | level | ok, measured (+6.00 dB) |
| Display, meters (2) | reading | ok |
| Classic look, new look (2) | faces | ok |
| Wheel, double-click (2) | knobs | ok |

### Max Verb
| element | what it does | verdict |
|---|---|---|
| Preset previous, next, menu (3) | presets | plugins-21 |
| A, B, undo, redo, power, More / Back (6) | bar | ok; undo: plugins-1, 12 |
| Freeze, Clean (2) | tail | ok |
| Echo: switch, time, ping-pong, feedback (4) | delay | ok |
| Gate: switch, rate, Random (3) | rhythm gate | ok |
| Gate: 8 steps (8) | levels | ok |
| Tone, Width (2) | sound | ok |
| Mix | dry / wet | plugins-22 |
| Space | size, decay | plugins-22 |
| Pre-delay, sync menu (2) | ms / notes | plugins-22 |
| Characters (7) | modes; RT60 1.99-2.04 s at 2.00 s | ok, measured |
| More: Duck | ducking | plugins-24 |
| More: Size, Pre-delay, Mod Depth, High Cut, Output (5) | values | plugins-22 |
| More: other knobs (14) | values | ok; no default on Gate atk / rel / depth |
| Display, tail bar (2) | reading | ok |

### Max Glow, Max Breath, Max Tape
| element | what it does | verdict |
|---|---|---|
| Glow: preset previous, next, menu (3) | presets | plugins-21 |
| Glow: A, B, undo, redo (4) | bar | ok; undo: plugins-1, 12 |
| Glow: 361, 180 (2) | model | ok, measured |
| Glow: Dry | level | ok |
| Glow: Wet, Comp, Level (3) | levels | plugins-39 |
| Glow: Power, Auto gain, title menu, VU, lift (5) | rest | ok |
| Breath: presets (3), A, B, undo, redo (7) | bar | ok; undo: plugins-1, 12 |
| Breath: Auto-learn | learn the voice | plugins-23 |
| Breath: Voice, Room (2) | readings | ok |
| Breath: Reduce, Under the voice, Sensitivity (3) | amount | ok; typed: plugins-14 |
| Breath: Listen | breaths only | plugins-9 |
| Breath: Power, analyser (2) | rest | ok |
| Tape: presets (3), A, B, undo, redo (7) | bar | ok; undo: plugins-1, 12 |
| Tape: Tape, Speed, Machine, Bias (4) | sound | ok, rates within 0.5 dB |
| Tape: Hiss | noise | plugins-34 |
| Tape: Input | drive | plugins-39 |
| Tape: Output, Wow, Mix (3) | values | ok |
| Tape: Power, reels, H2 / H3, saturation (4) | rest | ok |

### Max G-Bus, Max A-Type
| element | what it does | verdict |
|---|---|---|
| G-Bus: preset previous, next, menu (3) | 32 presets | ok |
| G-Bus: undo, redo (2) | project undo | plugins-1, 12 |
| G-Bus: Threshold, Ratio, Attack, Release (4) | compressor | ok (follows the fit) |
| G-Bus: Make-Up | level | plugins-39 |
| G-Bus: Rate | fade time | plugins-35 |
| G-Bus: IN | bypass | plugins-35 |
| G-Bus: AUTO FADE | fade | plugins-42 |
| G-Bus: needle | reduction | plugins-35 |
| A-Type: preset previous, next, menu (3) | 105 presets | ok (their "Auto Cal" value is unused) |
| A-Type: undo, redo (2) | project undo | plugins-1, 12 |
| A-Type: BACK / FRONT, Power (2) | panel | ok |
| A-Type: modes (5) | sound | ok, rates within 0.4 dB; switch: plugins-39 |
| A-Type: Amount, Mix (2) | values | plugins-41 |
| A-Type: SC filter | detector | ok |
| A-Type: IN, GR (2) | meters | plugins-36 |
| A-Type back: Limit, Knee, Release, Headroom (4) | values | ok |
| A-Type back: band gains (4), crossovers (3) (7) | bands | ok |
| A-Type back: Out | level | plugins-39 |
| A-Type back: Link | stereo | plugins-19 |

### Max Virtual Mix Rack
| element | what it does | verdict |
|---|---|---|
| CHAIN box | name | plugins-40 |
| Undo, redo (2) | project undo | plugins-12 |
| A, B, clear, power, latency (5) | bar | ok; latency: plugins-11 |
| Family filters, list click, drag, wheel (4) | add modules | ok |
| Slots (8) | module places | ok |
| Slot power | on / off | plugins-38 |
| Slot solo | only this | plugins-10 |
| Slot menu, tab, drag, remove (4) | order | ok |
| Out gain, meters, scroll (3) | rest | ok |
| EQ and dynamics faces (19) | sound | ok, measured; FG-S, FG-N, CS-EQ: plugins-11; FG-116 (3): plugins-38 |
| Curve faces (11) | sound | plugins-3, 6 |
| Control kinds: knob, selector, ratio, key, toggle, value key, screw (7) | input | ok |
| Control kinds: fader, slider (2) | input | plugins-38 |
| Wheel, double-click (2) | input | plugins-38 |

### Max Voice
| element | what it does | verdict |
|---|---|---|
| A, B (2) | compare | plugins-7 |
| Learn whole song, ON / BYPASS (2) | bar | ok |
| IN, OUT (2) | meters | ok |
| Cards (7) | open a page | ok |
| Card switches (7) | module on / off | plugins-20 |
| TUNE: key menu, Vibrato, Formant, Speed, Humanize, Amount, keyboard, key wheel, trace (9) | pitch | ok, latency measured |
| TUNE: Auto key | key | ok |
| TONE: Learn, Ref menu, Live (3) | match | ok |
| TONE: nodes (5) | curve | ok |
| TONE: Match | amount | plugins-7 |
| TONE: Smooth | amount | plugins-37 |
| TONE: Low cut, Mud, Body, Presence, Air (5) | values | ok |
| DYNAMICS: styles (3) | sound | ok |
| DYNAMICS: Amount, Mix, Threshold, Ratio, Attack, Release, Makeup (7) | values | ok |
| COLOR: modes (3) | sound | plugins-8 |
| COLOR: Drive, Mix, Warmth, Even / Odd, Tone, Focus, Output (7) | values | ok; automatic: plugins-37 |
| TAME: Static, Dynamic, Spectral (3), Wide, Split (2) (5) | modes | ok |
| TAME: Listen | delta | plugins-9 |
| TAME: Smooth, De-ess, Sensitivity, Focus, Range, Speed, Harsh (7) | values | ok |
| AIR: Air, Width, Doubler, Freq (4) | values | ok; plugins-20 |
| SPACE: notes (3), Sync, filters (2) (6) | echo | ok; plugins-20 |
| SPACE: Echo, Reverb, Feedback, Decay, Pre-delay, Size, Duck (7) | values | ok |
| Gear menu | settings | plugins-37 |
| Analysis | page | ok |
| Listen again | listen | plugins-37 |
| Intensity, Input, Output, Mix (4) | bar | ok |

## Not looked at
- Real third-party and Intel plug-ins, windows on a Mac, AU / VST3 editors: nothing was run with them.
- MaxRemix.h, MaxSampler.h, MaxGuide.h (not in the task's list); maxdsp parts that are no plug-in (key, beat, song analysis); the .inc data tables; the fit tools.
- Read only in part: VoiceLearn.cpp, parts of MaxVoice.cpp, Vst2Clean.h, drawing code of MaxHardware.h and MaxRack.h, a few lines of MaxVerb.h and MaxAType.h.
- No null test against the reference plug-ins was repeated.
