# Second big test (after every fix of the first is merged and built) - brief
User, 2026-12-26 01:23: ten more independent testers, stronger than the first; everything checked again from the start; and testers who bring ideas.
Read first: CLAUDE.md, ../2026-12-26/BRIEF.md (the app and its user). Start from the code and the RUNNING app, not from the old reports: read those (and done-*.md) only at the end, to see what the first round missed.

## Why this round is stronger
The first round mostly read code. Here a finding counts as CONFIRMED only with proof:
1. Run it: the Linux build with DISPLAY and a HOME of your own (hooks MAXSTUDIO_SHOT, mouse and keys by xdotool), or a small program that links the real code. Measure sound (null test, level, timing in samples), count undo steps, compare project files before and after.
2. Work through whole jobs, not single buttons: each tester does his jobs from an empty project to the finished file.
3. Try to break it: quick double actions, Undo in the middle, two windows, empty / huge / odd values, 44.1 / 48 / 96 kHz, 3/4 and 6/8, tempo changes, loops, 100 tracks, missing files, a full disk.
4. Every fix of round one is tried again in your area: does it hold, and did it break something next to it?
5. What only a Mac or a device can show is listed apart, as a short hand test, never as a finding.
A finding: number, level, file:line, steps, what happens, what should happen, proof (picture, number, output), fix. No finding without a cause. Also an inventory of the elements tried: worked / failed / not reached.

## The ten testers
1. Vocal recording day: input, monitoring, count-in, punch, cycle takes, comping, crash in the middle, disk trouble
2. Vocal editing: cut, fades, crossfades, clip gain, stretch, Melodyne link, Match to Reference, Auto FX
3. Beat making: MIDI, piano roll, samplers, drum kit, step rack, quantize, chords, odd time signatures
4. Mixing: faders, buses, folders, sends, side-chain, groups, automation, meters, master
5. Delivery: every kind of render, stems, bounce, freeze, queue; each file nulled against live playback
6. Our plug-ins: every knob over its range at three sample rates, automation, presets, undo, old projects sound as before
7. Long project life: 100 tracks, two hours of edits by script, save / reopen / versions / backups / templates / import; memory, speed, crashes
8. The hand and the keyboard: every shortcut, menu, mouse gesture and cursor, focus, both themes, three window sizes
9. The code itself: threads, lifetimes, sanitizers (address, undefined, thread) on the hooks and DSP tests, macOS-only compile traps
10. The devil's advocate: reviews the whole difference 0.1.177 -> new version line by line, looking only for what the fixes broke

## Three more (user, 2026-12-26 01:28 and 01:30)
11. The code from zero: every source file of ours read to its end by someone who read no report before (started 02:0x, before the build)
12. Handling: transport, keyboard, mouse, trackpad, wheel, zoom, scroll, selection, focus - finds AND fixes (started 02:0x)
13. Standards (after the build): does the app keep the recognised standards - audio (sample accuracy, latency compensation, BWF / WAV / AIFF / MP3 tags, BS.1770 / EBU R128, true peak, dither, SMF, MPE / MIDI clock / MMC, ARA, VST3 / AU rules), macOS (Human Interface Guidelines, menus, shortcuts, full screen, file safety, sleep, permissions, signing), accessibility (WCAG contrast, VoiceOver names, keyboard alone), code (C++ Core Guidelines, real-time rules). Output: a table kept / partly / not kept, with the clause and proof. What is not kept is told to the user in plain Uzbek.

## The idea testers (3, after the ten) - they change nothing
A. The vocal producer: walks through a real day of the user (record, tune, tidy, mix, send) and counts clicks and waits
B. The beat maker / arranger: the same for a song from nothing, or from a reference
C. The critic of our own ideas: every open idea in TODO.md, DAW_TZ.md and docs: keep / change / drop, with the reason
Rules: the direction is "make his work easier, not harder" (CLAUDE.md): no own engine, no scripting, no big side-projects. No copying of other makers' look or code.
Each idea: what it saves him (clicks, minutes, mistakes), how it works in 3 lines, how large, what it could harm, what already does part of it here. At most 10 ideas each, ranked; a list of what to REMOVE or simplify too.
Ideas are only proposed. The user chooses; then a picture, then code.
