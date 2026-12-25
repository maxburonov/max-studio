# design - what was done (branch fix-design)

Checked: `syn_wt.sh` (clang syntax) prints only SYN_END. The app was not built or run here, so nothing below was seen on screen, except the two rack pictures of 36.
Texts under 32 were changed with replace scripts that stop when a string is not found, not with the Edit tool; the 68 names of the Action List's own actions are unchanged (compared with the base).

number | result | what was changed | how to test by hand
---|---|---|---
1 | fixed | Clip Properties: section titles take their place from resized(); window 640 x 306 | right-click an audio clip > Clip Properties: both titles stand over their own rows
2 | fixed | zoom sliders hidden when the arrange bar is under 620 px | window 1280 x 760, open the browser: nothing lies over the bar's buttons
3 | fixed, with a limit | snap and grid are laid out right after follow / scroll; the word "Snap:" only with room | 1600 px with the browser open: snap and grid are there. At 1280 px with the browser open (bar 440 px) there is still no place for them
4 | fixed | "on" grey per theme (6e6e6e dark, d0d0d0 Studio Grey) with matching ink | Studio Grey: Mix / Reference and the piano roll's switches show which is on
5 | fixed | Max AI button: fill and ink as Quick FX | Studio Grey: "Max AI" can be read
6 | fixed | ink of a chosen button follows its fill | Batch Fades: "Centred" can be read
7 | fixed | the warning sign is built as a String | Tempo Match with an unsure clip: a sign, no broken letters
8 | fixed | Grid to Audio uses TrackHelpers::clipColour | a clip without its own colour is not red
9 | fixed | UI::whole / UI::tempoText at every place that meant to round; `$bpm` gives 127.5 or 128. Max Comp's ratios left: exact whole numbers there | Window > Performance: whole per cent; render with $bpm at 127.5
10 | fixed | the strip's lists use our own look | click "No input" in a strip
11 | fixed | the open progress card takes the engine's progress and Cancel; no second window | freeze a track: one card, Cancel works
12 | fixed | number centred in the track's own part; automation row starts after the number column | show automation on a track
13 | fixed | Auto FX rows: title and help fit the card | open Auto FX: second lines are whole
14 | fixed | Customize Toolbar: four equal buttons | "Separator" can be read
15 | fixed | accent2 where blue is ink; heads of the shortcut sheet in text colour | Help > Keyboard Shortcuts
16 | fixed; one part waits for the user | default "on" is grey; Cycle / Click violet and Snap blue in the toolbar. Main buttons of dialogs and tick boxes stay blue until the user answers | open Render, Step Rack, Chord Pads: chosen = grey
17 | fixed | the old glaring blue replaced by accent / accent2 | Batch Fades: one blue
18 | fixed | Track Manager uses the palette's mute, solo, rec | solo a track there: orange
19 | fixed | Quick FX: fixed colour per type, two letters on a tile | Ctrl+F: types differ
20 | fixed | Intro / Bridge, chords (blue-grey, the key's root brighter), Touch / Latch (orange) | show the global tracks
21 | fixed | UI::styleField on the listed one-line fields | Start window search: text in the middle
22 | fixed | a comma can be the key itself; the shortcut sheet gives the keys what the name leaves | Navigate menu: "Alt+,"; sheet: "Slip Contents Left" shows both keys
23 | fixed | wider chips, square removed | Max AI suggestions are whole
24 | fixed | window 376 high; square tick boxes | Stem Splitter: the note ends above the buttons
25 | fixed | tenths on short files, no label over the edge, the minus-infinity sign | render 3 s
26 | fixed; colour waits (16) | Cancel left, main button right, 96 x 30, radius 5, in Grid to Audio, Import, Fades, Quantize, New Tracks, Macro, Tempo Match, Render; Stream's "Copy Analyzer link" is wide enough. Create / Apply / Add that were grey stay grey | open those windows
27 | fixed | text at 8 px and 12.5 px in every box, frame on tick boxes, window 900 wide, two-line help, "Choose an input", "-" | Settings > Audio
28 | fixed | text3 8f8f8f / bdbdbd; red words ff5a4f | "No audio device" can be read
29 | fixed | nothing under 9.5 in the listed places; Max Hardware captions raised; the Remix hint is two short lines in readable grey | Max Comp, Max Remix
30 | fixed | "n plug-ins installed", singular right | status bar
31 | fixed | counts the listed tracks | Track Manager
32 | fixed | "plug-in" and the ellipsis on screen, title case in the menus looked through, clip / cycle instead of item / loop in command names, category "Clip", "Edit Shortcuts", shortcuts written one way; "plugin" and "plug-in" both find in Settings and the Action List. Names inside (settings, Action List actions, key-map import) kept; old macros still find the renamed commands. A few lines that other fixers changed keep the old spelling | open the menus; type "plugin" in Settings; run a macro saved with "Mute Item"
33 | fixed | the copied separator is skipped | Window menu
34 | fixed | right card to the edge, both big knobs level, SPACE pills | Max Voice > TAME, SPACE
35 | fixed | envelope title out of the line's way, START pill, lower row full width | Max Sampler
36 | fixed | FG-2A.png and Gate_Classic.png: the words moved clear. The source design/max_rack_char.html was not changed: a new export would undo it. Also found: Max A-Type drew its front stretched over the bar, so its title was cut and the plates sat off the knobs; now it is drawn below the bar | rack: FG-2A, Gate Classic; A-Type: title whole, knobs centred in their arcs
37 | fixed | no second power / undo in the header for Max Verb; lamps of Glow, Tape, Comp, Breath top right in the accent colour. Hardware-modelled plug-ins keep the red lamp | open Max Verb, Max Glow
38 | fixed | all points of the list: quick controls, display edge and locators, master panel, output rows, 8 px gap, cut inspector row, "1 phrase", folder field, start window, browser signs, neutral menu grounds | go through the list in design.md
39 | fixed | one quiet line in an empty arrange, Render Queue, Import and MIDI mappings; their buttons off | new empty project
40 | left: new layout of a main view, needs a picture approved by the user | see below | -
41 | fixed | short top list and submenus Stretch & Tempo, Pitch & Gain, Takes, Move, AI & Convert, Melodyne, More; doubles in the same menu removed, no command lost; head "CLIP" | right-click a clip; arrange bar > Functions
42 | fixed | a thin accent2 frame on buttons and tick boxes, only when the focus came by Tab | press Tab in a dialog

## 40: what I would draw
The full mixer at 1600 x 1000 and 1280 x 760, before and after. Insert rows = the largest number of used slots in the project + 2, at least 6, the same for all strips so that rows line up.
The height won goes to fader and meter, up to about 330 px (180 today); what is over stays empty above the name plates. An empty slot gets a visible edge (about 1.5 : 1 to the panel, 1.07 today); used slots keep their green / blue.
More slots than fit: the insert part scrolls by itself, the faders never move.

## For the user
May the one main button of a dialog (Render, Create, Save) and the tick boxes stay blue? If yes, Create (New Tracks), Apply (Tempo Match) and Add (Import) should become blue too.

## Only to be seen on the Mac
Text widths in SF Pro, glass, Retina drawing, the system menu bar.
