# Fixed - part "dsp" (code-dsp.md), branch fix-dsp
Checked: all maxdsp tests pass (new ones for 21, 26, 27, 28, 34); the compiler's syntax check of the app. The app was not built or run; nothing here was heard or clicked.

Sound of old projects: `maxVersion` is 2 for new instances; 1 or none = as before. Rendered by the old code (main ce49d47) and the new: every rack module,
sounds 0 and 1, 4 settings each, and Max Voice with 4 settings: 252 renders, all the same samples.
Max EQ, Linear with Mid / Side bands: the one folded filter against the old two behind each other (numpy, a 24 dB low cut at 30 Hz with a +12 dB, Q 6 Mid band at 40 Hz
and a Side band): residual -90.9 dB, N/2 samples earlier.

number | state | what was changed | how to test by hand
---|---|---|---
1 | fixed (old projects too) | Mid / Side curves are folded into the left / right filter: one delay, the one that is reported | Linear on, a Mid band on and off: the track stays in time
2 | fixed | the eight slots are made only at the start and on loading; a move builds the modules once; empty twins are thrown out, also from saved chains and projects | drag A onto B, save the chain, load it
3 | fixed | A / B makes no undo step | A / B in Max EQ, Cmd+Z
4 | fixed | Remix FX counts quarters (new instances; old ones keep the engine's beat). Sampler was fixed on main (code-9), for old projects too | a 6/8 song, Gate on
5 | fixed | Remix FX reads a value as it is shown; Verb and Comp were fixed (plugins-14) | type "1.2 kHz" in the Cutoff lane
6, 7 | were fixed (plugins-21, 40), checked | - | -
8 | fixed | Max EQ's arrow keys: one named step per run; Remix was fixed (plugins-12) | arrow keys on a band, Cmd+Z
9 | fixed | Option-click = solo, Option-drag = Q; the click on a dim band was fixed (plugins-18) | Option-drag a point
10 | fixed | the spectral stage runs as long as its delay is reported; On with an automation curve counts | automate a Spectral band's On
11 | was fixed (plugins-25), checked | - | -
12 | fixed | Solo in Linear is made behind the filter from the dry sound in time | Linear, solo a band
13 | fixed | Max EQ, Max Voice, the master's tuner, Match to reference follow "Middle C is called"; Chord Pad and Sampler were fixed | set C4, look at Max EQ
14 | fixed | a click on the lit character does nothing | change High Cut, click the lit character
15 | fixed | Auto key takes the own scale into its undo step | own scale, Auto key, Cmd+Z
16 | fixed | A-Type and G-Bus are drawn again when a parameter moves | automate Threshold
17, 18 | were fixed (plugins-33, midi-8), checked | - | -
19 | fixed | Sampler: Presets key, A / B, wheel, Cmd-click types. Remix FX: own presets in the menu, A / B, wheel (Option = resonance), Cmd-click types; a factory preset sets Mix to 100 % too | wheel over a Sampler knob
20 | fixed | the rows hold their parameters (plugins) and are made again when the plug-in's list changes; the strip's menu opens the same window | Generic controls of a rack, change a module
21 | fixed (new instances) | the compressors' Mix is a dry / wet blend. Not nulled against the measured 12 / 25 / 50 / 75 steps | new rack, FG-116, Input up, Mix 0 = the dry sound
22, 23, 25 | were fixed (plugins-15, 16, 5, 30), checked | - | -
24 | fixed | a bare number in a name is a tempo only for a loop (called loop, or a whole number of bars long), never for a voice / take or over 45 s | drop "Lead Vox 102.wav"
26 | fixed | SPACE, the doubler and the listen line start clean | SPACE off, stop, on
27 | fixed | the learnt cuts are drawn with TAME | TAME off
28 | fixed | notes put on one pitch by the key or the grid are joined | -
29, 30 | were fixed (plugins-26, 31), checked | - | -
31, 32 | were fixed (midi-40, 30, 37), checked | - | -
33 | fixed | "Volume (keyboard)", "Pan (keyboard)": one step per run of turns | turn a knob on the keyboard, Cmd+Z
34 | fixed | levels are kept per stem; all drum stems are read | -
35 | fixed but one | the spectrum window is freed before JUCE ends; Max Voice's menus close with the window; the bypass delay is long enough at 192 kHz. Left: the preset "Straight Gate" (Mix 0): both captures of the panel read 0, it needs a look at the reference's panel | quit with the spectrum open
36 | partly | the unused thread, the unused EQ button and the dead include path are gone. Left: the functions named are used by maxdsp's tests and tools; the double small FFTs and knob pictures work, joining them gains nothing he hears or sees | -
37 | was fixed (plugins-43), checked | - | -
