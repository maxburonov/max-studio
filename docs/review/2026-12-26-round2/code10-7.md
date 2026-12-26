# code10-7 - plug-in shells: ChannelEQ, Max* (not AI), PluginWindow, QuickFX, PluginLab, Bridge, bridge/*  (tester 7, snapshot 0.1.178)
Findings: 1 HIGH, 9 MEDIUM, 7 LOW. "CONFIRMED, run" = seen in /tmp/c7/t.cpp: the real headers with the real engine (the object files of msbuild without Main.cpp),
real editors, the real Max Bridge with TestVst2Gain.so. Mouse, wheel and key events were given to the editors directly; the whole app was not run, nothing on a Mac.
None of these is in the earlier lists (compared after the reading with ../2026-12-26/*.md, code*.md, control.md, done-*.md); where one comes from a fix of last night, the fix is named.

### c7-1 [HIGH] [CONFIRMED, run] src/PluginWindow.h:1359-1383 with src/Dialogs.h:109-117, src/ChannelStrip.h:2270 - "Generic Controls" opened from the mixer survives its project: the next slider move crashes the app
- Steps: mixer, right-click an outside plug-in whose window is closed > Generic Controls. Open another project (or New). Move a slider in the window that is still there.
- Why: at a project change closeAllDialogs() takes windows that are a DialogWindow or carry "maxDialog", closeProjectToolWindows() those with "maxTool". Until plugins-13 this window was a DialogWindow
  (the comment in closeAllDialogs still names it: "a plug-in's plain controls ... hold the project's objects"); now it is a plain DocumentWindow with neither mark. PluginWindow's destructor closes it, but here there is no
  PluginWindow. The window keeps Plugin::Ptr; `plugin.edit` is gone.
- Run: after both close functions 1 generic window is open; project deleted; slider.onDragStart -> SIGSEGV (exit 139).
- Fix: in the constructor of GenericPluginWindow: `getProperties().set ("maxDialog", true);` (closeAllDialogs then deletes it). Also in Plugin::hideWindowForShutdown's way: a plug-in deleted from the track should close it too - call
  PluginWindow::closeGeneric (*p) where the strip deletes a plug-in, or let the 500 ms timer of InternalPluginEditor close the window when `! plugin.state.getParent().isValid()`.

### c7-2 [MEDIUM] [CONFIRMED, run] src/MaxVoicePlugin.h:1256-1270, 1271-1311, 1368-1374 - Max Voice at rest: knobs turn but the window does not move
- Steps: Max Voice window open, song stopped and silent for 3 s. Drag Output, Input, Mix or any knob of a page (not Intensity / Match). Or double-click one, or Cmd+Z in the main window.
- Why: the 60 Hz timer stops repainting after 180 still ticks; only sound, Learn, and the eased Intensity / Match start it again. mouseDrag, mouseDoubleClick and the plug-in's own state changes neither repaint nor reset idleTicks.
- Run: idle 5 s, Output dragged 0 -> +3 dB: 0 repaints, 0 after the mouse is let go, 0 after Undo from outside, 0 after a double-click on Mix.
- Fix: in timerCallback, every 6th tick: `const auto h = UI::treeHash (plugin.state) * 2 + (plugin.isEnabled() ? 1 : 0); if (h != seenHash) { seenHash = h; idleTicks = 0; }` (before `if (idleTicks < 180) repaint();`), and `idleTicks = 0;` first in mouseDown,
  mouseDrag, mouseDoubleClick and mouseWheelMove. (The hash covers Undo, automation, presets, a change by Max AI.)

### c7-3 [MEDIUM] [CONFIRMED, run] src/MaxRack.h:1460-1482 - Max Virtual Mix Rack: after Undo (Cmd+Z), automation or a change from outside the knobs keep the old picture
- Steps: rack open, song stopped, turn a knob, move the mouse out, Cmd+Z in the main window. The same with a parameter moved by a controller or Max AI.
- Why: the timer repaints only the top bar (0, 0, w, 53) when the undo arrow changes; a slot is drawn again only when its meter moves. dsp-16 gave A-Type and G-Bus MaxState::shown(), the rack was left out.
- Run: Input -60 -> Undo -> -36: 0 whole repaints, one part "0 0 1200 53"; set through its parameter: nothing at all (faces start at y 126).
- Fix: in timerCallback, every 3rd tick: `const auto h = UI::treeHash (plugin.state) * 2 + (plugin.isEnabled() ? 1 : 0); if (h != seen) { seen = h; repaint(); }`. The hash must cover the SLOT children (power, solo, OUT GAIN, module are no parameters).

### c7-4 [MEDIUM] [CONFIRMED, run] src/ChannelEQ.h:1855 with 1859, 1866 - Max EQ: every press of an arrow key is an undo step of its own (two fixes against each other)
- Steps: pick a band, hold the right arrow; Cmd+Z.
- Why: control-17 put MaxWheel::step (plugin, &pr, ...) in front, dsp-8 MaxWheel::step (plugin, pr.freq / pr.gain, ...) behind it. MaxWheel remembers one control: each press asks for &pr, then for pr.freq - always "another control", so both begin a new step.
- Run: 5 presses, 5 undo steps to come back (meant: 1). A held key fills the undo list with dozens.
- Fix: delete line 1855.

### c7-5 [MEDIUM] [CONFIRMED, run] src/ChannelEQ.h:1161, 1046-1051 - Max EQ: a soloed band taken away by Undo or A / B goes on being soloed, with no point to switch it off
- Steps: double-click to add a band, Solo in its bar, Cmd+Z (or A / B to a slot without that band).
- Why: only removeBand() clears soloBand; Undo and A / B change "bNused" directly. The band's bar is gone with the band.
- Run: 0 bands, soloBand 0, a 100 Hz tone of 0.354 rms comes out at 0.032 - until the window is closed.
- Fix: in pull(): `const int so = soloBand.load(); core.setSolo (rendering || so < 0 || so >= ChannelEQ::numBands || ! values[(size_t) so].used.get() ? -1 : so);`, and in the editor's timer: if that band is not used, `plugin.soloBand = -1`.

### c7-6 [MEDIUM] [CONFIRMED, run] src/MaxSampler.h:849-862, src/MaxRemix.h:684-692 - Sampler and Remix FX: the wheel turns the other way than in every other plug-in, and goes on by momentum
- Steps: natural scrolling (the Mac's default), two fingers up over a knob of the Sampler or MIX of Remix FX; a quick swipe.
- Why: dsp-19 wrote its own rule (`w.deltaY != 0 ? w.deltaY : -w.deltaX`), control-18 at the same time put Wheel::turn() (isReversed) and `if (w.isInertial) return;` into all the others.
- Run (deltaY +0.1, reversed): Glow Dry .5 -> .492, Remix Mix .5 -> .512, Sampler Sustain -30 -> -29.28. As momentum: Glow stays, the other two turn.
- Fix: in both `if (w.isInertial) return;` first and `const float d = Wheel::turn (w)` (Remix: times 0.02 / 0.12 as now).

### c7-7 [MEDIUM] [CONFIRMED, run] src/PluginWindow.h:1027 (against 232) - "..." > Copy Settings A to B forgets MIX and is lost when the window closes
- Steps: an outside plug-in in a narrow window (under 513 px, with a side-chain chip under about 615: the copy button is then in the "..." menu). A: MIX 40 %, "..." > Copy Settings A to B. Go to B: MIX is B's old one. Or: copy, close the window, open it: B is empty.
- Why: plugins-17 put `abMix` and keepAB() into the button's onClick; the menu line still calls copyAB() alone.
- Run: maxABother in the state after the menu's call: no; after the button's: yes.
- Fix: move both into copyAB(): after getStateInformation: `if (ext->wetGain != nullptr) abMix[1 - abSlot] = ext->wetGain->getCurrentValue(); keepAB();`, and let the button call copyAB() only.

### c7-8 [MEDIUM] [CONFIRMED, run] src/MaxLook.h:346-352, 402 with src/PluginWindow.h:276 - "Keep on top" of our own plug-ins is treated as part of their sound
- Steps: Max Glow with a preset, press the pin: the preset gets its "changed" dot. A / B, or load a preset: the window is no longer on top.
- Why: the pin is the state property "maxPinned"; MaxAB::skipped() leaves out "maxEditor..." but not this one, so it goes into the A / B snapshots, the presets and their check sum, and is removed as "missing in the other slot".
- Run: changed 0 -> 1 by the pin alone; pinned 1 -> 0 after A -> B and after loading a preset.
- Fix: in MaxAB::hostProps() add "maxPinned".

### c7-9 [MEDIUM] [CONFIRMED, run] src/PluginWindow.h:1081-1086 with 709-721, 741 - the header's messages ("Could not write it", "From another plug-in", "Default saved") are wiped within a quarter of a second
- Steps: Presets > Set as Default, or Paste Settings from another plug-in.
- Why: flash() writes presetB.label for 1.2 s, but the 4 Hz timer calls updateLabels(), which writes presetName back. The same for "Copied" on the A / B copy button. A preset that could not be saved is so told to nobody.
- Run: gone after 140 ms (at most 250).
- Fix: `String flashText; uint32 flashUntil = 0;` set by flash(); in updateLabels: `presetB.label = Time::getMillisecondCounter() < flashUntil ? flashText : presetName;` (copyB the same).

### c7-10 [MEDIUM] [CONFIRMED, run with TestVst2Gain] src/bridge/Vst2Host.h:304-305, src/bridge/BridgeMain.cpp:573-579, src/Bridge.h:609-631 - Intel VST2: wrong texts for values, and a typed value jumps to the end of the range
- Steps: an Intel VST2 plug-in; read a point of its automation lane, or type "-6 dB" / "25 %" in Generic Controls.
- Why: plugins-43 asks the helper for the text of any value, but a VST2 plug-in can only say the text of the value it has now: getText() ignores v. The host keeps the wrong text for good (`texts[key]`). Typed: getValueForText is getFloatValue(), and what is
  outside 0..1 is limited to 0..1 in the host.
- Run (the parameter at 0.5 = "1.00"): 0 -> "1.00 x", 0.25 -> "1.00 x", 0.9 -> "1.00 x". Typed "-6 dB" -> 0, "25 %" -> 1, "1.50" -> 1.
- Fix: Bridge.h getText: ask only when `owner.kind != MaxBridge::vst2 || std::abs (v - value.load()) < 0.0005f`, else the number as before. BridgeMain paramText for vst2: when `std::abs (p->getValue() - v) > 0.001f` (the move has not arrived yet) answer with
  an empty text, and the host erases that entry (`texts.erase (key)`) so that it is asked again. getValueForText: in Vst2Host return -1 when the text is not a plain number 0..1; in Bridge.h the last line becomes: a plain number 0..1 is taken, everything else returns getValue().

### c7-11 [LOW] [CONFIRMED, run] src/MaxBreath.h:431-434 - Max Breath: its knobs do not follow automation once the room level is learnt
- Why: the "has anything changed" number is one float: round (floorDb) * 1.0e6 is about -6e7, where a float has steps of 4; the knobs add 0..1, 0..3 and 0..7. (dsp-16's fault, in the third window.)
- Run: Under the voice moved 20 times from outside: 20 repaints with room 0 dB, 0 with room -60 dB.
- Fix: use MaxState::shown (plugin) for the parameters in an int64 of its own, compare the rest beside it.

### c7-12 [LOW] [CONFIRMED, run] src/PluginWindow.h:70, 75 - Generic Controls: a typed value (or the wheel) has no undo step of its own
- Why: MaxUndo::begin is only in slider.onDragStart. Run: after a set value the last undo step is still "Something else": Cmd+Z takes both back.
- Fix: in onValueChange: `if (! slider.isMouseButtonDown()) if (auto* pl = param.getPlugin()) MaxWheel::step (*pl, &slider, pl->getName() + ": " + param.getParameterName());` before setParameter.

### c7-13 [LOW] [CONFIRMED, run] src/MaxSampler.h:233 (against 210) - Sampler, Slice with Loop on: Fade Out does nothing, every slice ends with a click
- Why: midi-26 made Slice ignore Loop (`loops`), the fade's condition still asks `L.loop && mode != oneShot`. Run: last sample of a slice with Fade Out 40 ms: 0.0026 with Loop off, 0.5 with Loop on.
- Fix: line 233: `&& ! loops`.

### c7-14 [LOW] [CONFIRMED, run] src/MaxRemix.h:122-129 - Remix FX: Scratch that stays on (Shift-click) changes to other audio after 8 s
- Why: the 8 s ring goes on being written; the Repeat pad got its own buffer for this on 24 Dec, Scratch did not. Run: tone before the press, silence after it: 0.354 rms for 7 s, then 0.
- Fix: while source == scratch read from `kept`, filled with the last sliceLen + a little before `anchor` at the press (the hand moves at most about 0.26 of a slice back), clamp readPos to it.

### c7-15 [LOW] [CONFIRMED, run] src/MaxRack.h:120-134 - "Empty rack" (and a removed module) leaves the slot's Power and OUT GAIN: a new module there starts switched off, 12 dB down
- Run: power off, out -12, Empty rack, a new module: power 0, out -12. The comment says "a new module starts at its own defaults".
- Fix: in clearAll() and in setModule() with an empty id also removeProperty "power" and "outDb" (um). A module changed for another one may keep them.

### c7-16 [LOW] [CONFIRMED by reading] src/QuickFX.h:80, 948 with src/Bridge.h:866 - "Find Missing VST3" and "Clear list and rescan everything" never look again at an Intel plug-in that once took over 60 s
- Why: both clear only the engine's black list; the bridge has its own (bridge-blacklist.txt) and skips the file: "Nothing found in". The way out ("Allow Again") is in a sub-menu of the diagnostics.
- Fix: QuickFX.h:80 also `BridgeSupport::removeFromBlacklist (f);` 948 also `BridgeSupport::blacklistFile().deleteFile();`

### c7-17 [LOW] [CONFIRMED by reading] src/MaxVoicePlugin.h:1281-1282 - Max Voice: a double-click on the echo filter / reverb EQ makes two undo steps (one Cmd+Z gives back half)
- Fix: one MaxUndo::begin, two state.removeProperty, one applyStateNow().

## Checked and found right (no finding)
Max EQ: the FIR hand-over, the folded Mid / Side response, solo behind the FIR, latency reports. Bypass delay: PluginNode delays every plug-in with latency (A-Type, EQ), the plug-ins' own lines are harmless beside it.
Rack: module hand-over between the threads, moves by index with one rebuild, uid kept by A / B and presets, automation in a render. Voice: background Learn after the project is closed. PluginStateUndo, PluginParamUndo after Reload. Bridge: owed samples, dead helper in time, Preload, the ring protocol.

## Read, every line to the end
| file | lines | what it is for |
|---|---|---|
| ChannelEQ.h | 2215 | Max EQ: DSP, plug-in, window |
| MaxAType.h | 563 | Max A-Type |
| MaxAiGlyph.h | 44 | the Max AI sign (drawing) |
| MaxBreath.h | 438 | Max Breath |
| MaxComp.h | 1036 | Max Compressor, both windows |
| MaxFresh.h | 208 | look shared by Glow / Breath / Comp, top bar |
| MaxGBus.h | 498 | Max G-Bus |
| MaxGlow.h | 684 | Max Glow |
| MaxGuide.h | 408 | Max Guide: key and tempo of a track |
| MaxHardware.h | 454 | hardware look |
| MaxLook.h | 490 | shared look, undo, typed values, wheel, A / B, presets |
| MaxModule.h | 373 | module look, base window of Max Verb |
| MaxRack.h | 1481 | Max Virtual Mix Rack |
| MaxRackFaces.h | 142 | the rack's faces |
| MaxRemix.h | 761 | Max Remix FX |
| MaxSampler.h | 1104 | Max Sampler |
| MaxTape.h | 691 | Max Tape |
| MaxVerb.h | 1087 | Max Verb |
| MaxVoiceHeard.h | 150 | what Max Voice heard |
| MaxVoicePlugin.h | 2127 | Max Voice shell and window |
| PluginWindow.h | 1526 | window of every plug-in, generic controls, presets, engine / UI behaviour |
| QuickFX.h | 1055 | Quick FX, scanning |
| PluginLab.h | 652 | measuring plug-ins |
| Bridge.h | 1007 | Intel plug-ins, our side |
| bridge/BridgeMain.cpp | 734 | the helper process |
| bridge/BridgeProtocol.h | 274 | messages, rings, CPU check |
| bridge/BridgeShm.h | 101 | shared memory, semaphores |
| bridge/Vst2Clean.h | 157 | VST2 interface |
| bridge/Vst2Host.h | 442 | VST2 host |

20902 lines, none left out (MaxRackFacesData.inc is data and was not read; MaxAI*.h belong to part 10). For the seams, read in part: Handling.h, Dialogs.h:85-117, Main.cpp:548-582 and 17305-17314, ChannelStrip.h:2255-2280, tracktion_PluginNode.cpp (whole), tracktion_Edit.cpp ~Edit.
