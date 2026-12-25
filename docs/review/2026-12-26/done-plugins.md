# plugins - what was done (2026-12-26, branch fix-plugins)

Sound of old projects: new instances get `maxVersion = 1` in their state; absent = the old sound. Checked: 30 rack modules x 4 settings,
EQ, Verb, Comp, Breath, Glow, Tape, A-Type, G-Bus, Transient rendered without `maxVersion` by the old and the new code: the same samples.
Max Voice differs only in its first moments (8) and is under -76 dB in the second half. Not run: the app itself, a Mac build, any hosted or Intel plug-in.

number | result | what was changed | test by hand
1 | fixed | undo / redo of a parameter updates the parameter and the sound (engine) | turn a Max Comp knob, Cmd+Z: knob and sound go back
2 | fixed | the dry part of MIX waits for the plug-in's latency (new instances; old projects and old presets with MIX as before) | a linear-phase plug-in, MIX 50 %: no comb
3 | fixed | rack responses made for the project's sample rate (new instances) | the same module at 44.1 and 96 kHz: same level
4 | fixed | Clip guard rounds the peaks without tearing | Transient on loud drums, Attack up
5 | fixed | factory preset from the menu and Randomize are one undo step with the sound | choose a factory preset, Cmd+Z
6 | fixed | all moved knobs of a colour module are heard (new instances). Two or more together = the measured ratios multiplied, no joint measurement exists; one alone = the measured setting | VCC: move two knobs, both are heard
7 | fixed | MATCH back to automatic gives the automatic sound too | move MATCH, double-click it
8 | fixed | Max Voice starts without a thump | start in the middle of a word
9 | fixed | LISTEN is not in a render (Breath, Voice) | LISTEN on, export: the normal sound
10 | fixed | removing a soloed module ends its solo | solo B, remove B: A is heard
11 | fixed | FG-S, FG-N, CS-EQ report their true latency (sound the same) | null of a doubled track with FG-S at zero
12 | fixed | the window arrows act only on this very plug-in's steps (all windows, Sampler and Remix too) | two EQs, change one: the other's arrow stays dim
13 | fixed | Generic controls is an ordinary window, closed with the plug-in's window | open it, press Space
14 | fixed | a typed value is read as it is shown | type -12 at a dB value
15 | fixed | MIX follows Undo and automation | move MIX, Cmd+Z
16 | fixed | MIX by the wheel goes by the wheel's way, Shift = fine, one undo step | trackpad over MIX
17 | fixed (the slot after Undo: fixer "session") | A/B keeps MIX per slot, the right side of mono plug-ins, and stays after the window closes and in the project | A/B, close, open: B is still there
18 | fixed | a click only selects a switched-off EQ point | click a dim point
19 | fixed | LINK off: each side its own gain (new instances) | A-Type LINK off, loud left only
20 | fixed | COLOR, AIR, SPACE work with TONE and DYNAMICS off (new instances) | both off, turn COLOR
21 | fixed | presets set every setting (Verb, EQ, Tape, Glow, Breath, Comp) | Freeze on, choose a preset: Freeze off. EQ presets now also switch Linear off
22 | fixed | SPACE crossfades | turn SPACE while it plays
23 | fixed | the learnt voice stays with Auto-learn off, in the project too | learn, off, stop, play
24 | fixed | Duck leaves Duck release alone | release 1000 ms, move Duck
25 | fixed | rack knobs and the EQ's spectral bands: worked out off the audio thread; 0 allocations there (test) | -
26 | fixed, not run | after a crash the audio stays in time; a status line; the text says Reload | kill the helper while playing
27 | fixed, not run | the fault is real in the code (recovery copy > getState > pauseAudio). VST3 / AU: the audio goes on while the state is read; VST2 still pauses | play an Intel plug-in over 4 minutes
28 | fixed, not run | the right side of a mono plug-in gets presets, A/B, paste, undo | mono plug-in on a stereo track, load a preset
29 | fixed | Paste settings only from the same plug-in (text copied before this fix is refused) | copy in one, paste in another
30 | fixed | an existing preset of the name goes to the Trash (or the new one is "name (2)"); a failed write is said | save twice under one name
31 | fixed | knob moves are undo steps after Reload too | Reload plug-in, turn a knob, Cmd+Z
32 | fixed | starred factory presets in the favourites; side-chain light; the given name in the title; the size comes back; the melodic editor's title follows a rename | resize a plug-in, close, open
33 | fixed | EQ: Side / Right on mono alike in Linear; Q off at 6 dB/oct; GAIN NOW; points without a jump, Shift = fine; graph up to +-30 dB | drag a point with Shift
34 | fixed | Tape HISS is On / Off | -
35 | fixed | G-Bus needle at 0 with IN off; RATE numbers at their true places | IN off
36 | fixed | A-Type GR shown with its sign; wheel; IN reading cleared in bypass | wheel over AMOUNT
37 | fixed | Listen again listens; "every knob back" takes all of them; SMOOTH its own step; wheel | wheel over a knob
38 | fixed | VCC faces: the dead GROUP knob painted out of the pictures; FG-116: press the lit ratio key again = compression off; one step per control; a slot switched on starts clean; double-click on faders | -
39 | fixed | output and level knobs glide; the settled level is the same | turn Output during a sine
40 | fixed | Save preset... in all of ours, rack chains and Max Voice too; A/B on G-Bus and A-Type; a dot when changed | save a chain in the rack, load it in another project
41 | fixed | Cmd-click types a value; the value in a bubble during a drag | Cmd-click a G-Bus knob
42 | fixed | rack controls, Voice (Intensity, Input, Output, Mix, card switches), G-Bus AUTO FADE and IN can be automated; Max Comp has an external side-chain. During playback rack and Voice follow at 60 Hz, a render exactly per block. TUNE's switch is left out: it changes the latency | automate Trimmer: Trim
43 | fixed, not run | Intel plug-ins: their own text for values; Esc, Cmd+Z, Cmd+Shift+Z, Cmd+S reach Max Studio. The helper must be built with the app (protocol 7) | Cmd+Z in an Intel window
44 | left | the tester: no change needed (Linear is there for exact work); a change would alter every project's EQ | -

Left out of 6: Intensity on a mic other than the measured one changes the harmonics only; its response was never measured.
Changed besides the code: two tests in maxdsp/tests/test_maxvoice.cpp now ask for the old coupling (they described the fault of 20).
