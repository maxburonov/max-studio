# done-c7 - the findings of code10-7 (branch fix-c7)
"Run" = the tester's harness (a copy in /tmp/c7fix, a few checks added) built from this branch, with the helper of this branch and TestVst2Gain.so, on Linux. Nothing was run on a Mac.

number | state | what was changed | by hand
---|---|---|---
c7-1 | fixed, run (2 windows -> 1 after Remove, 0 at a project change) | the property was in main; now a 250 ms timer closes the window when its plug-in's state is no longer under an EDIT (plug-in or track deleted) | mixer > right-click a plug-in > Generic Controls, then Remove the plug-in: the window closes
c7-2 | fixed, run (repaints 32 for a drag, 51 with let go, 82 with Undo; was 0) | Max Voice looks at its state 10 times a second, a change wakes the drawing; mouse down / drag too | Max Voice open, stopped 5 s, turn Output, Cmd+Z: the window follows
c7-3 | fixed, run (one whole repaint after Undo, one after a parameter move) | the rack: the same look at the state, slots included | rack, stopped: turn a knob, Cmd+Z in the main window
c7-4 | fixed, run (5 presses = 1 step) | the first of the two MaxWheel::step calls removed | Max EQ: pick a band, 5 x right arrow, one Cmd+Z
c7-5 | fixed, run (tone 0.354 comes out 0.355) | solo of a band that is not used is ignored in the sound, and cleared by the window's timer | Max EQ: add a band, Solo, Cmd+Z: everything is heard
c7-6 | fixed, run (Glow, Remix, Sampler the same way round; momentum turns none) | Sampler and Remix FX use Wheel::turn, momentum ignored | two fingers up over a Sampler knob: up
c7-7 | fixed, run | MIX and keepAB() are inside copyAB(), for the button and the menu | narrow plug-in, MIX 40 %, "..." > Copy Settings A to B, B: MIX 40 %
c7-8 | fixed, run | "maxPinned" is the host's; an A / B slot stored before is filtered too. Beside it: A - B - A gave the "changed" dot by itself (numbers stored one digit short in the slot): every digit now | Max Glow with a preset: pin it, A / B: no dot, still on top
c7-9 | fixed, run (gone after 1.38 s; was 0.14) | the message and "Copied" have an end time that updateLabels() respects | Presets > Set as Default: "Default saved" is readable
c7-10 | fixed, run ("1.00 x" at 0.5, "0.50 x" after a move; other values are the number; "-6 dB", "25 %", "1.50" change nothing) | our side asks a VST2 only for the value it has; the helper waits 60 ms when the move has not arrived; an answer to a value left meanwhile is dropped; a text that is no plain number 0..1 leaves the value | an Intel VST2: Generic Controls, type "-6 dB": the value stays
c7-11 | fixed, run (20 of 20 repaints with room -60 dB; was 0) | whole numbers instead of one float | Max Breath learnt, automate Under the voice
c7-12 | fixed, but the cause was another one; run (one Undo 0.7 -> 0.5, Redo 0.7) | JUCE does call onDragStart for the wheel and typed values (the harness had gone round it): each wheel event was a step of its own, now a run is one. The real fault: an outside plug-in's own parameters were in no undo step at all from this window; now they are (PluginWindow.h, Row::Change) | Generic Controls of an outside plug-in: move a slider, Cmd+Z
c7-13 | fixed for new Samplers, run in the engine class (0.0026 with Loop on; was 0.5) | Settings::sliceFade, on from maxVersion 3; new instances get 3 now (PluginManager). Samplers of saved projects and old presets sound as they did | a new Sampler, Slice, Loop on, Fade Out 40 ms: no click
c7-14 | left | done by the c6 fixer (c6-6) | -
c7-15 | fixed, run (power 1, out 0) | Empty rack and a removed module take Power and OUT GAIN away; a module put into an EMPTY slot starts at the defaults too (slots emptied before this fix). One module changed for another keeps them | rack: power off, OUT -12, Empty rack, a new module: on, 0 dB
c7-16 | fixed, not run | both also clear the bridge's own list | Quick FX > Manage > Find Missing VST3
c7-17 | fixed, not run | resetKeys(): two properties, one step | Max Voice > Space: move the echo filter, double-click it, one Cmd+Z

Not changed: a wheel turn within 0.6 s after an Undo becomes an undo step without a name (MaxWheel, all plug-ins; seen in the harness).
