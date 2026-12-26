# The code to ten testers, from the start (user, 2026-12-26 02:07) - after every fix is merged and the build passes
You read the snapshot /home/claude/wt/read (0.1.178, read-only). Rules as in READ.md (every line read, proof where it is cheap), the report is /home/claude/max-studio/docs/review/2026-12-26-round2/code10-<n>.md, findings named c<n>-1 ..., with two more demands:
- each tester also looks at the seams: who calls the code of his part, and with which assumptions
- each HIGH / MEDIUM is reproduced by a program or in the running app before it is written as CONFIRMED
Parts (none over about 11 000 lines):
1. Main.cpp, first half (without test code)            2. Main.cpp, second half
3. Arrange.h, Comping, Warp, Groove, AudioQuantize     4. Mixer: ChannelStrip, Panels, Routing, Session, Dash, Automation, SmartInspector, Inspector, TrackManager
5. Project, Clipboard, Import, Render*, Settings*, Startup, Stream, Backup, MissingAudio, UnusedAudio
6. Notes: PianoRoll, ChannelRack, Chord*, Arranger, MaxSampler, DrumKit, ChordPad, AudioToMidi, TempoTrack
7. Plug-in shells: ChannelEQ, Max* (not AI), PluginWindow, QuickFX, Bridge and bridge/*
8. maxdsp                                               9. Our changes in the engine, whole files where we changed them; sanitizer runs
10. Browser, AI, Match, Auto FX, stems, control surfaces, key monitor, every *.mm
After them fixers by area, then build, then the ten of BRIEF.md in the running app. Rounds go on until a round finds no HIGH and no MEDIUM.

What counts in this round: 0.1.178 merged about 590 findings' fixes made by many hands in one night. So look above all for (a) what those fixes broke or left half done (`git diff 6f9c423 HEAD -- <file>` shows them all), (b) two fixes that do the same thing twice or against each other, (c) faults nobody found because they need two files read together. Known findings that are marked done are not repeated unless the fix is wrong. No taste, no wishes: only faults, with cause and exact fix. LOW only when it is really wrong.
The server is small (2 cores): no app builds, small programs only, one compile at a time with nice.
