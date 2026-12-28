# design - the running app looked at window by window (0.1.177 sources; the Linux binary says 0.1.176)

Method: about 100 pictures in `/tmp/design/` (Xvfb 1700x1060, window 1600x1000 and 1280x760, dark; Studio Grey for 10 main views). Positions were read from the pictures, contrast is the WCAG ratio
worked out from pixel or token colours (4.5 = normal for small text, 3.0 = the least for large text and signs). Linux font instead of SF Pro: text widths on the Mac can differ by some per cent, so truncation
that depends on the font is marked [PLAUSIBLE]. Glass, round window corners, the native menu bar and Retina drawing could not be seen here.
Refuted / left out: the olive notes in the piano roll (velocity colours, asked for on 2026-12-22 "as in Logic"), the yellow VU faces of the rack (allowed), the teal "freeze" box in `fn_menu.png` and the
"stem_Kick" render box in the first `w_rqueue` picture (not from this app's own run: another process drew on the display).

## Part 1 - findings

### design-1 [MEDIUM] [CONFIRMED] Dialogs.h:198-199 - Item Properties (F1): the two section titles stand in the wrong places, one on top of "Pitch"
- Steps: right-click an audio clip > Item Properties. "TIME STRETCH / PITCH SHIFT" lies on the lower half of the word Pitch; "EXTERNAL EDITOR" stands alone under its buttons, over 100 px of nothing. Picture `d_props.png`.
- Why: paint() uses fixed y 196 and 318 from an older layout; resized() now puts Mode at y 140, the tick boxes at 207-231, the editor buttons at 257-285.
- Fix: draw them at y **122** and **239** (`20, 122, 300, 14` / `20, 239, 300, 14`); `setSize (640, 306)` instead of 420. Better: keep the two Rectangles from resized() (the 22 px and 26 px gaps) and draw into them.

### design-2 [MEDIUM] [CONFIRMED] Arrange.h:4964-4970, 5229-5265 - with the browser open in a small window the zoom sliders are drawn on top of the arrange bar's buttons
- Steps: window 1280x760, open the browser. Two sliders lie over "tall tracks", automation, Word Stretch and Follow; neither can be read or clicked safely. Picture `s_browser.png`.
- Why: the bar is 440 px wide; the first four groups need 429 px and are laid out without looking at `end`; `zoomSliders` always takes the right 184 px.
- Fix: in resized(): `const bool z = barR.getWidth() >= 620; zoomSliders.setVisible (z); bar.right = z ? barR.getWidth() - 184 : barR.getWidth();`.

### design-3 [MEDIUM] [CONFIRMED] Arrange.h:5259-5265 - Snap and the grid value vanish from the bar at 1280 px, and at 1600 px as soon as the browser opens
- Steps: compare `main.png` with `browser.png` and `s_main.png`: "Snap: [on] 1/4" and the two Fit buttons are gone, the Pointer menu (two entries) stays.
- Why: snap is laid out last, and only when over 200 px are left. A mixing engineer needs snap far more often than Pointer.
- Fix: lay snap + grid out right after "follow / scroll", before "tool"; drop the word "Snap:" (54 px) when `gx - x < 260`; drop in this order: more, cmdtool, tool, fit, snap.

### design-4 [MEDIUM] [CONFIRMED] Common.h:106, ChannelStrip.h:409, PianoRoll.h:79 - Studio Grey: a chosen button looks like one that is off
- Steps: theme Studio Grey. Master panel: Mix / Reference / Level match are all the same grey. Piano roll: Snap, Scale, Ghost, Velocity (on) look like Arp (off). Pictures `l_main.png`, `l_piano.png`.
- Why: `neutralOn` is 0xff5c5c5c in both themes; the off colour is bg3 = 0xff5e5e5e in Studio Grey. Contrast 1.03 (dark theme: 1.97). He cannot see whether he hears the mix or the reference.
- Fix: in `Themes::logic()` add `p.neutralOn = Colour (0xffd0d0d0); p.neutralFill = Colour (0xffdadada);` - FlatButton already takes dark text on a fill brighter than 0.6. PianoRoll.h:79 has its own fixed 0xff5a5a5a: use `P().neutralOn` and set it again on a theme change.
  Dark theme: 0xff6e6e6e instead of 5c5c5c (2.6).

### design-5 [MEDIUM] [CONFIRMED] TopBar.h:1394 - Studio Grey: "Max AI" is black on dark grey and cannot be read
- Why: the text is `p.topText` (0xff1e1e1e there), the button's fill a fixed 0xff3a3a3a: contrast 1.47. "Quick FX" next to it is white. Picture `l_main.png`.
- Fix: `g.setColour (Colours::white.withAlpha (0.92f));`, and use the same fill as Quick FX (it is lighter, 0xff5e5e5e, in this theme). When lit, the fill is `neutralOn`: with the light value of design-4 the text there must be 0xff141414.

### design-6 [MEDIUM] [CONFIRMED] Common.h:537 - Dark theme: the text of a chosen button is black on deep blue
- Steps: Batch Fades ("Centred"), Audio Quantize ("Stretch (markers)", "1/8"). Pictures `d_batch.png`, `d_aquant.png`.
- Why: `textColourOnId` = 0xff111111 in the dark theme, from the time of the orange accent. On 0xff0b63b5 that is 3.12; white gives 6.06. The most important word in the row is the hardest to read.
- Fix: `setColour (TextButton::textColourOnId, Colours::white);` in both themes.

### design-7 [MEDIUM] [CONFIRMED] Dialogs.h:425 - Tempo Match shows broken characters "â.. audio" where the warning sign should be
- Steps: Item > Tempo Match with a clip whose tempo is not sure. Picture `d_tempom.png`.
- Why: `(r.sure ? "" : juce::CharPointer_UTF8 (...)) + r.from`: the two branches meet as `const char*`, so the UTF-8 mark is lost and each byte becomes a letter. It is the only place of this kind in src.
- Fix: `(r.sure ? String() : String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0 "))) + r.from`.

### design-8 [MEDIUM] [CONFIRMED] GridToAudio.h:547-548 - Grid to Audio draws a grey clip in pure red
- Steps: a clip without a colour of its own on a grey track > Grid to Audio. The clip fills the window with 0xffff0000. Picture `d_g2a.png`.
- Why: `w->getColour()` gives the engine's default colour, never a transparent one, so the fallback to the track's colour does not happen. The arrange uses `TrackHelpers::clipColour` (Arrange.h:2200).
- Fix: `auto col = TrackHelpers::clipColour (*w);` and delete the next line.

### design-9 [MEDIUM] [CONFIRMED] PerformanceView.h:106, StemSplitUI.h:122, AudioEditor.h:251, ChannelEQ.h:1402, MediaBrowser.h:891, RenderDialog.h:1068 - `String (x, 0)` does not round: "6.56203 % of ...", "304.418 MB"
- Steps: Window > Performance: "of 2 cores · 6.56203 % of ..." (cut off, and it flickers); Stem Splitter: "304.418 MB". Pictures `perfwin.png`, `d_stem.png`. The same call makes the "$bpm" part of a render's file name.
- Why: JUCE takes 0 decimals as "as many as there are".
- Fix: a helper in Common.h `inline String whole (double v) { return String (roundToInt (v)); }` and use it at those lines and at Dash.h:207, Loudness.h:541, MaxAI.h:1280, MaxComp.h:405 / 477 / 775 / 800, AutoFxDialog.h:820 / 949, BatchFades.h:255 / 264.

### design-10 [MEDIUM] [CONFIRMED] ChannelStrip.h:216, 359 - the Input, Automation and Group lists of a strip open in JUCE's old blue-grey look
- Steps: click "No input" in the strip. A blue-grey box with a white frame, an old tick and 10 px text; every other menu is ours. Picture `in_menu.png` (enlarged: `q1.png`).
- Why: `ConsoleFaderLook` derives from `LookAndFeel_V4`, and a ComboBox's popup takes the box's look.
- Fix: `struct ConsoleFaderLook : public MaxLookAndFeel` (it overrides only the fader and the box); it then also follows a theme change.

### design-11 [MEDIUM] [CONFIRMED] Main.cpp:11944 - Freeze shows two progress windows, one half over the other
- Steps: freeze a track. "Creating track freeze for "Synth"..." covers our own "Freezing Synth" card. Picture `frz.png`. Two bars with different numbers; which Cancel is right?
- Why: `Jobs::Scoped` opens the card, then `runTaskWithProgressBar` (PluginWindow.h:1311) opens a ThreadWithProgressWindow.
- Fix: in `runTaskWithProgressBar` feed the running Jobs card when there is one (progress and Cancel) and open the window only when there is none.

### design-12 [MEDIUM] [CONFIRMED] Arrange.h:1069-1074, 1184-1185 - the track number runs under the "Read" button when automation is shown
- Steps: show automation on a track of normal height. The lower half of "7" is behind the green button. Picture `auto.png`.
- Why: the number is centred in the whole header (track + automation), and the mode button begins at indent + 12, inside the 26 px number column.
- Fix: number: height `getHeight() - 1 - ArrangeView::automationHeight (*track)`; row: `withTrimmedLeft (indent + numberW + 10)`, so button and list stand on the same left edge as the name.

### design-13 [MEDIUM] [CONFIRMED] AutoFxDialog.h:1002, 1181-1185 - Auto FX: the second line of every effect is cut off at the bottom
- Steps: open Auto FX; "The last syllable into the gap" ... all 17 lines lose their lower 2-3 px. Picture `d_autofx.png`.
- Why: a row is 29 high and its card ends at y + 27; the help line starts at y + 17 with a 13 px box.
- Fix: title at `y + 1`, height 15, font 12.5; help at `y + 14`, height 12, font 10. The rows can stay at 29 (the column is full).

### design-14 [MEDIUM] [CONFIRMED] ViewPanels.h:276 - Customize Toolbar: "Separator" reads "Sepa..." in 6.5 px letters; Up is twice as wide as Remove
- Why: the width is a quarter of what is LEFT at each step (`lb.getWidth() / 4 + 1` inside the loop): 86, 65, 49, 36 px. Picture `tbtest.png`.
- Fix: `const int w = lb.getWidth() / 4; for (...) b->setBounds (lb.removeFromLeft (w).reduced (2, 0));`.

### design-15 [MEDIUM] [CONFIRMED] Common.h:169 (p.accent), ShortcutSheet.h:88, StartupWindow.h:266, Common.h:893 - the deep blue as TEXT is too dark
- Where: the group names on the Keyboard Shortcuts sheet (contrast 2.69), "Change..." in the start window (2.9), the tick in menus (2.78), the "?" in alerts.
- Why: 0xff0b63b5 was made as a fill behind white; as ink on 0xff202020 it sinks.
- Fix: `c.accent2` (0xff3d93e6, 5.05) wherever blue is ink. On the shortcut sheet `c.text` bold is better still (blue has no meaning there).

### design-16 [MEDIUM] [CONFIRMED] CLAUDE.md rule against FlatButton's default (Common.h, `paintButton`: `onColour.isTransparent() ? P().accent`) - blue is spread far beyond the arrange bar
- The rule: violet = a transport mode that is on, blue = a chosen switch of the arrange bar / snap, everything else neutral grey. Blue is used for:
  Browser "All" and "Auto-play" with its slider; Step Rack "Clip guard", the pattern tab, the knob rings, the swing value; Render: Song / WAV / 24 / Stereo / "As it is"; New Tracks "Audio"; Spectrum window "All", "Follow play", "Hold";
  Import "All"; Track Manager "All"; Chord Pads "5" and velocity; piano roll Strength and Velocity sliders; every tick box; the A button of the track header; the settings page icon; Stream; Volume in Quick Controls.
- Also: the toolbar's "Cycle" is blue while the Cycle button above it and the cycle bar are violet (ViewPanels.h:193) - two colours for one state, one of them wrong. Picture `tbtest.png`.
- Fix: FlatButton default `P().neutralOn`; the arrange bar and Snap paint their own blue already. In ToolbarRow set `b->onColour = P().mode` for toggleLoop / toggleClick / count-in. Linear sliders: default track colour `P().neutralFill`
  (Common.h, drawLinearSlider). Segments of Render and New Tracks: neutralOn. **One question for the user:** may the one main button of a dialog (Render, Create, Save) and the tick boxes stay blue? Everything else needs no question.

### design-17 [MEDIUM] [CONFIRMED] TrackManager.h:78, BatchFades.h:134 / 157 / 206, AudioQuantize.h:79 / 254, PerformanceView.h:95 - a second, glaring blue
- "All" in Track Manager and "Apply" in Batch Fades / Audio Quantize are 0xff0055ff; the button beside them is 0xff0b63b5. In `d_batch.png` both stand in one window. The user chose the deep one on 2026-12-22 ("the blue places glow").
- Why: a fixed `UI::vivid (Colour (0xff1f6bff))`, the accent from before that day.
- Fix: `P().accent` at those lines (as a curve or thin line: `P().accent2`).

### design-18 [MEDIUM] [CONFIRMED] TrackManager.h:309 - Solo is green in Track Manager and orange everywhere else
- Why: `solo = UI::vivid (0xff00c878)`, `mute = UI::vivid (0xff508cff)`; the palette has `P().solo` (orange) and `P().mute`. Next to it the "On" light is the same green.
- Fix: `const auto mute = P().mute, solo = P().solo;` and rec `P().rec`.

### design-19 [LOW] [CONFIRMED] QuickFX.h:594-598 - Quick FX: a type's colour is chance; five of nine types share a colour, two are amber
- Compressor = Vocal (teal), Saturation = Reverb (amber), EQ = Modulation = Utility (brown). The dots tell nothing apart, and amber is against the house rule. Pictures `quickfx.png`, `l_quickfx.png`.
- Why: `hashCode % 16` into the track palette, which holds amber (2) and brown (12).
- Fix: a fixed table: EQ wide(15,0), Compressor (11,0), Saturation (1,0), Reverb (17,0), Delay (13,0), Modulation (22,0), Pitch (0,0), Vocal (23,0), Utility 0xff7b8796, Instrument (8,0). Or drop the dots: the heading says the type.
- The same tile: the letter is mixed 35 % with white (line 573), so it turns pastel: use `base` itself. "M" on ten tiles says nothing: draw the type's sign or two letters.

### design-20 [LOW] [CONFIRMED] Arranger.h:23, 27, ChordTrack.h:467, Arrange.h:1774 - violet outside the transport
- Sections Intro and Bridge, the chords of degree 1, 4, 5 and more, and the Touch / Latch button are violet (0xff7c5cff, 9d6be8, 6f6bff, 8f5bff), directly under the violet cycle bar. Picture `globalshot.png`.
- Fix: Intro 0xff00a5a0, Bridge 0xffde00ac; chords in one blue-grey with the root chord brighter; Touch / Latch `P().solo` (orange).

### design-21 [LOW] [CONFIRMED] Common.h:1180 region and the editors listed - text in one-line fields sits 3 to 5 px too high
- Start window "Search projects" (text centre y 200, box centre 203), Render file name (677 / 681), Track Manager filter, Action List and Key Shortcuts search (4 px), Shortcuts filter, New Tracks name, Item Properties name, Batch Fades values. In Settings it is right.
- Why: only SettingsWindow.h:471 and Main.cpp:6084 call `setJustification (centredLeft)`; a TextEditor starts at the top.
- Fix: `setJustification (Justification::centredLeft); setIndents (8, 0);` on: ActionList.h:332, BatchFades.h:246, Dialogs.h:325, MediaBrowser.h:287, QuickActions.h:130 / 239, RenderDialog.h:905, ShortcutSheet.h:149, StartupWindow.h:378, TrackManager.h:227,
  ViewPanels.h:296, Main.cpp:12035 / 16411. Best as one helper `UI::styleField (ed)`.

### design-22 [LOW] [CONFIRMED] Common.h:903-920 - a shortcut that contains a comma is shown wrong in our own menus
- "Go to Previous Marker" shows "Alt" (Alt+,), "Settings..." shows "Ctrl" (Ctrl+,), "Rewind One Bar" shows two small ticks. Pictures `m_navigate.png`, `m_window.png`. On the Mac the menu bar is the system's; right-click menus and the arrange bar's menus are ours.
- Why: `parts.addTokens (keyText, ",", {})` also cuts at the key itself.
- Fix: `keyText = keyText.replace (", ", "\n"); parts.addTokens (keyText, "\n", {});`.

### design-23 [LOW] [CONFIRMED] MaxAI.h:723, 1529-1537 - Max AI's suggestions are cut although there is room, and carry a blue square that means nothing
- "Kick 2 dB lou...", "Pan Kick 20 l...", "Pan Bass 0 (cent..." with 120 px free beside them. Pictures `maxai.png`, `maxairesult.png`.
- Why: the width is the text + 34, but the text box is width - 27 - 8 = text - 1; `getStringWidth` and drawText round differently.
- Fix: `+ 44.0f`. The square: remove it and start the text at x + 12, or draw the sign of the action (fader, plug-in, pan, mute).

### design-24 [LOW] [CONFIRMED] StemSplitUI.h:69, 89, 97 - Stem Splitter: the note's third line touches the buttons
- The note is 262-306, Cancel begins at 300 ("GitHub: 304.418 MB." ends on Cancel's upper edge). Picture `d_stem.png`.
- Fix: `setSize (440, 376);` (buttons at 324). The tick boxes here are round, everywhere else square: use radius 4 in Glass::Check.

### design-25 [LOW] [CONFIRMED] RenderDialog.h:198-208 - the render window's time line repeats itself on short files and leaves its panel at the end
- A 3 s render reads "0:00 0:00 0:01 0:01 0:02 0:02"; the last label ("0:14") is drawn across the panel's right edge into the meter. Pictures `rshot.png`, `w_rqueue.png` (old run).
- Fix: with `step < 1` use `"%d:%04.1f"`; `if (x + 40.0f <= inner.getRight())` before drawText. "-inf" (lines 352-353) should be the "−∞" of the master panel; Dash uses "-inf" too.

### design-26 [LOW] [CONFIRMED] GridToAudio.h:747, ImportProject.h, New Tracks, Tempo Match - dialogs do not agree on their buttons
- Order: Grid to Audio and Import have the main button LEFT of Cancel, all others right. Colour: Render, Create (template), Bounce, Apply (fades) are blue; Create (New Tracks), Apply (Tempo Match) and Add (Import) are the same grey as Cancel.
  Letters: bold in Render / Track windows, regular in Settings / Bounce / Fades. Heights 26 / 28 / 30 / 32 / 34 px, corner radius 4 (FlatButton) and 5 (TextButton) side by side.
- Fix: one rule - Cancel left, main button at the right edge, 96 x 30, radius 5, 13 px semibold, main button filled. GridToAudio: cancelB x = getWidth() - 256, applyB x = getWidth() - 136.

### design-27 [LOW] [CONFIRMED] SettingsWindow (rows) - Settings: three left edges in one column, and an empty tick box can hardly be seen
- Text in a list begins at x 358, in a number box at 361, in a text field at 357; the list's text is 13 px, the number's 12 px. An empty tick box is 0xff3a3a3a on 0xff232323: contrast 1.38, without the thin frame it has in Render and Track Manager.
- Fix: text 8 px inside every box, 12.5 px everywhere; tick box: frame 1 px 0xff707070 (3.2) as in the other windows.
- The same window: "Appearance" fills its tab (60 of 64 px): make the tabs 68 px (13 x 68 = 884, window 900) or font 10.5. "Smaller = less delay when playing live; bigger = more plug-ins before dr..." is cut (Audio > Device): break into two lines.
  An empty Input list shows nothing ("Choose an input", as Output has). Sample rate and Buffer without a device are blank rows: show "-".

### design-28 [LOW] [CONFIRMED] Common.h:143, 157 (text3) - the third grey is too weak for the job it does
- 0xff7a7a7a on 0xff202020 = 3.8; on 0xff303030 = 3.1; on a selected header 0xff3a3a3a = 2.6 ("Rack", "Folder · bus"); Studio Grey 0xff9a9a9a on 0xff5e5e5e = 2.3. In the display the lights Rec / Click / Punch / Count / Swing when off: 2.5.
  It carries real information: the instrument's name, LUFS captions, scale numbers of the meters, hints, "Inst / FX", "Sends" (3.1).
- Fix: dark text3 0xff8f8f8f (5.0 on the panel, 4.1 on bg3), Studio Grey 0xffbdbdbd (4.5 / 3.5). In the header use `sel ? text2 : text3`. Red words: `UI::vivid (P().red)` gives 0xffe00a00 = 3.3 on the panel and 3.0 in the red
  device box: use 0xffff5a4f (5.3) for text, keep the other for lights.

### design-29 [LOW] [CONFIRMED] ChannelStrip.h:109, 710, 984, 1911, 1917; Arrange.h:399, 1142; TopBar.h:465 - texts under 10 px on the Mac
- `UI::fs (7.5)` and `(8.0)` are 8.0 and 8.6 high on a Retina screen (about 7 pt): the LUFS scale and its M / S, send letters, "Cycle, 4 bars" (8.5), the display's L / R (8.5). The help for low screens (Common.h:71) does not act on Retina.
- Fix: nothing below `UI::fs (9.5f)`; the LUFS column has 20 px free beside it.
- In our plug-ins: Max Comp 6 - 7.5 px (lines 401-403, 435-436, 633-635, 688-691, 713), Breath / Tape / Verb 8. "POWER", "MODEL", "VOICE & ROOM", "OUTPUT · dBFS" are 6.5 - 8 px, spaced wide, at about 3:1. Raise to 9.5 and letter spacing to 0.08.

### design-30 [LOW] [CONFIRMED] Main.cpp:7112 - the status bar says "1 plug-ins" and it is not the number of plug-ins in the song
- It is the number of known third-party plug-ins, while the demo song itself has more than ten (Performance window); next to "0 plugins" in the track menu it reads as a fault.
- Fix: `String (n) + (n == 1 ? " plug-in installed" : " plug-ins installed")`.

### design-31 [LOW] [CONFIRMED] TrackManager.h:195 - "18 tracks" over a list of 13
- Why: `te::getAllTracks` also counts tempo, marker, chord, arranger and master.
- Fix: `String (listed.size()) + " tracks"` (it then follows the filter as well).

### design-32 [LOW] [CONFIRMED] all files - words: "plugin" and "plug-in" in one window; three dots and "…"; title case and sentence case in one menu
- Settings > Plugins: tab "New plug-ins", below "Intel plugins", "Blocked plugins"; Browser: "Search sounds, plugins" over "Plug-in presets". 420 strings with "plugin", 112 with "plug-in" (a rough count, some are not shown).
- Clip menu: "Split at playhead", "Item Properties", "Strip silence", "Mute Item"; the thing is a "clip", an "Item", a "Region" (Edit menu) and a "loop". "Set Loop to Marquee Selection" beside "Cycle the Selection". "Open in Safe Mode..." beside "Open…".
- Window > "Key Shortcuts…" and Help > "Keyboard Shortcuts": two windows with nearly one name. Action List and the key editor write "ctrl + shift + S", the sheet "Ctrl+Shift+S".
- Fix: "plug-in", "clip", "cycle", "…", menus in title case; name the editor "Edit Shortcuts…"; `ShortcutSheet::pretty()` in ActionList.h:363 and the key editor.

### design-33 [LOW] [CONFIRMED] Main.cpp:16009-16018 - an empty strip between two lines in the Window menu
- Why: a separator before the copied items, and legacyMenu(7)'s own separator is copied (its commandManager is null). Picture `m_window.png` (y 342 and 351).
- Fix: in the loop `if (it.getItem().isSeparator) continue;`.

### design-34 [LOW] [CONFIRMED] MaxVoicePlugin.h:758, 1566, 1590 - Max Voice: the right column ends 6 px short, and the two big knobs do not stand level
- The second big card ends at x 1124, everything above and below at 1130 (TAME, DYNAMICS, COLOR, SPACE; TONE and AIR are right). Labels and values of the left knob are 12 px lower than those of the right one (509 / 497 and 539 / 527). SPACE's pills end at 1122.
- Why: `.reduced (i == 0 ? 0 : 6, 0)` trims both sides, then the left again.
- Fix: `bigKnobR (i).withTrimmedLeft (i == 0 ? 0 : 12).withTrimmedRight (i == 0 ? 12 : 0)`; both labels at the same y (card bottom - 99). SPACE pills: +8 px.

### design-35 [LOW] [CONFIRMED] MaxSampler.h:627-632 - Max Sampler: the envelope's line runs through its own title
- The decay line crosses "AMP ENVELOPE" (picture `mswin.png`). The "START" pill has 3 px of air beside its text (END has 12). The lowest panel ends at 802 while all above end at 982.
- Fix: draw the title at `(xs + 60, yBot - 20)` right above the lower edge, or in the head line; pill 64 px wide; the lower panel to the full width.

### design-36 [LOW] [CONFIRMED] MaxRack (FG-2A, Gate Classic), MaxRackFacesData.inc - two rack faces hide their own words
- FG-2A: the switch's lever covers "COMPRESS" ("COM  ESS"). Gate Classic: "Input :Peak" is half behind the meter. Pictures `f3.png`, `vmrwin.png`.
- Fix: FG-2A: LIMIT / COMPRESS 6 px further from the switch (the lower word down); Gate: move the word 12 px left or above the meter.

### design-37 [LOW] [CONFIRMED] PluginWindow.h (header) with MaxVerb - Max Verb has two power buttons, two undo pairs; every plug-in has another power switch
- Verb: blue power + undo / redo in our header, green power + undo / redo 50 px lower. EQ, Voice (undo only), Comp ... have none in the header. Power is a blue disc (header), a red lamp (Glow, Comp, Tape, Breath - which have a second POWER button below),
  a green square (EQ), a pill "ON" (Voice), a switch (Rack).
- Fix: the header shows no power / undo for our own plug-ins; inside, one place: top right. The red lamp says "off" or "recording" to everyone: make it the plug-in's accent colour.

### design-38 [LOW] [CONFIRMED] Panels / ViewPanels.h:62, 87; ChannelRack.h:295 - small things that look unfinished
- "SMART CONTROLS" stands alone in the middle of an empty head line (fixed x 230): put it 12 px after the track's name. "Open plugin…" (90 px) and "Replace sample…" (110 px) touch both ends of their buttons: 112 and 128.
- Display: "1. 1. 1. 1" begins 37 px right of "00:00:00.000" below it (TopBar): one left edge. Its locators always end in "1 1" (TopBar.h:462, a fixed text): a cycle set to 1.1.3 is shown as 1 1 1 1.
- Master panel: boxes begin at x 1408 (slots, "1 / 2") and 1405 (FX, cards): one edge. Its output row "1 / 2" has no arrow, the strip's Output is bold and centred, Input / Automation / Group are regular, left, with an arrow: four fields, three styles.
- 1280 px: the panel buttons and the transport group touch (0 px between them): keep 8. Inspector there: the row "Group" is cut in its upper third: hide a row that does not fit whole.
- Clip Gain, Quantize and similar: "Batch Fades" says "Fades for 1 selected clip", Auto FX "1 phrases" (AutoFxDialog.h:512).
- Render: the folder button shows a bare bold path; nothing says a click changes it: "Folder:" in front, the path left-aligned, "Change…" at the right.
- Start window: Open is an arrow glyph, From Template a text glyph (StartupWindow.h:188-189): use the drawn folder and page signs; "New project" stands 1 px over "Tempo": +6. The tempo box has square corners and a frame, the lists beside it neither.
- Browser: eight equal grey dots and four squares instead of signs; the folder's triangle is orange, the colour of Solo and of warnings: use text2.
- Menu highlight 0xff2f6fd8 and menu / alert / tooltip grounds 0xff1c1d22 / 1e1f24 are bluish while every panel is neutral 0xff202020: `P().accent` and 0xff1f1f1f / 0xff242424 (Common.h:634-638, 721, 757, 866).

### design-39 [GAP] [CONFIRMED] Arrange.h (empty project) - an empty song shows only a "+"
- Picture `undo2.png`: no word on what to do. Render Queue, MIDI mappings and Import from Project are the same: an empty box and live buttons (Remove, Render all, Add).
- Fix: centred in the lanes, text2, 13 px: "Drop audio or stems here, or press + for a track"; the same kind of line in the three lists; buttons off while the list is empty.

### design-40 [GAP] [CONFIRMED] ChannelStrip / Panels - the full mixer spends its height on empty slots, not on the faders
- 1600x1000: 15 empty insert rows (270 px), fader 180 px. An empty slot is 0xff1a1a1a on 0xff202020: contrast 1.07, so it is not even seen as a slot. Logic grows the fader and shows used slots + 1.
- Fix: rows = largest number in use + 2 (at least 6), the rest of the height to the fader and meter (to about 330 px). The rows' labels ("Audio FX") exist already.

### design-41 [GAP] [CONFIRMED] Arrange.h Bar menu "Functions" and the clip menu - one list of about 45 entries, taller than the screen
- At 1060 px it covers its own button, begins over the window and still needs scrolling ("Gain staging" lies under the arrow); in an empty selection most entries are grey. The right-click menu becomes two columns, 924 px wide. Pictures `fn_menu.png`, `ctx_audio.png`.
  In it "Open in external editor…", "Audio Quantize", "Match to Reference" and "Auto FX" each stand twice.
- Fix: about 12 entries on top; submenus Stretch & Tempo, Pitch & Gain, Takes, AI, Edit in…; each command once. The section head "ITEM" becomes "CLIP".

### design-42 [GAP] [CONFIRMED] src - keyboard focus is shown on text fields only
- `hasKeyboardFocus` is read in one drawing routine for text fields (Common.h:1180) and in Max AI; buttons, tick boxes, lists and sliders show nothing when reached with Tab. Hover and pressed states exist for buttons, the arrange bar and menus.
- Fix: in drawButtonBackground, FlatButton and drawTickBox: `if (hasKeyboardFocus (false))` a 1.5 px `accent2` frame. (For mouse work this is the least important point here.)

### What the eye finds first
Good: main window - the clips, then the display; the greys are calm and the colour really is the music. Spectrum window, Max EQ, Max Voice, Track Manager, Grid to Audio's layout, start window and tooltips are the best looking parts.
Not good: Mixer - eleven saturated name plates at the bottom edge and the green / blue slots win over the faders; Render - eight blue places compete with the one button "Render"; "No audio device" in the darkest red is the last thing seen.

## Order I would fix it in
One build of small, safe lines: 1, 5, 6, 7, 8, 9, 14, 17, 18, 21, 22, 30, 31, 33. Then 2, 3, 4, 10, 11, 12, 13. Then the colour question of 16. The gaps last.

## Part 2 - inventory
Verdict from the picture; "ok" = nothing found at 1:1 (a design verdict, not a test of the function).

| window (picture) | elements looked at | verdict |
|---|---|---|
| Top bar (main, s_main, l_main) | panel buttons 2, transport 6, display 9 cells, mode lights 6, cycle / click / count-in / low latency 4, browser, Max AI, Quick FX | 5, 28, 38 |
| Arrange bar | Edit, Functions, View, 6 switches, Pointer, Snap, grid, 2 fits, 2 zoom sliders | 2, 3, 41 |
| Ruler, cycle bar, global tracks (globalshot, arranger) | ruler, cycle, playhead, 5 lane heads, +, ..., sections, markers, signature, tempo, chords | 20; rest ok |
| Track headers (main, auto, frz) | colour, number, icon, name, M S Ø R A, volume, pan, sub text, folder triangle, automation row, FROZEN chip | 12, 28; rest ok |
| Clips (main, fadewave, stretch, flex) | body, name, notes, waveform, fades, stretch lines and factors | ok |
| Empty project (undo2) | +, lanes | 39 |
| Inspector track / clip (main, sel_audio) | name, kind, 5 buttons, volume, pan, group, instrument, output; clip: mute, loop, reverse, gain, transpose, fine, channels, quantize, velocity, delay | 38; M S R Ø, volume and pan stand twice (again in the strip below) |
| Channel strip (main, inspsends) | slots, sends, send knob, input, output, automation, group, pan, value, peak, fader, scale, meter, ● I Ø M S, name | 10, 28, 38 |
| Mixer, own window (mixer, w_mixown, busstrip) | 13 strips x 20 elements, row labels, scroll bar | 40, 38 |
| Master panel (main, specdemo) | slots, output, FX, power, pan, Mono, Ø, Dim, Stream, target, 7 read-outs, spectrum, phase, Mix / Reference, Level match, meters, fader, M, AB | 4, 28, 29, 38 |
| Piano roll (piano, l_piano, s_piano) | Snap, chord, Scale, Ghost, Arp, Velocity, close, quantize, Q x2, strength, swing, scale, velocity, legend, keys, ruler, notes, ghosts, velocity lane | 4, 16; at 1280 px one track row is left above it |
| Step Rack (rack, l_rack) | pattern tab, New, Clone, steps, Send, swing, 6 rows, 192 steps, + Sample, detail panel | 16, 38 |
| Quick Controls (smart) | name, caption, plug-in list, open, volume, pan | 38 |
| Browser right / bottom (browser, bsearch, bdock) | 8 library rows, 4 places, add, back, up, path, search, 4 filters, list, preview, Play, Loop, Auto-play, level | 16, 21, 38 |
| Audio editor (dbl_audio) | 13 buttons, list, ruler, wave, hint | ok (small "Melodyne" beside 13 px buttons) |
| Settings, 13 pages, 27 tabs (prefs/) | about 140 rows, tabs, search, reset | 27, 32 |
| Render (renderwin, l_render), render window (rshot) | 30 controls; 6 tiles, wave, meter, buttons | 16, 21, 25, 26, 38 |
| Bounce in Place | name, 3 lists, 2 ticks, 2 buttons | ok |
| New Tracks, New from Template | 4 kinds, number, name, input, 2 ticks; 2 cards | 16, 21, 26; the 25 px empty foot of New Tracks |
| Start window (startup2), About, Save alert, Find Track | all controls | 15, 21, 38; About ok |
| Max AI, 4 states | head, segments, context chips, chat, steps, result, side panel, input | 23; rest ok |
| Shortcuts sheet, Key Shortcuts, Action List | 141 rows; search; tree; 7 buttons | 15, 21, 32; "Slip Contents" keys end in "..." |
| Track Manager, Routing, Performance, Big Clock, Undo History, Render Queue, Import, MIDI mappings, Colour, Toolbar editor | all controls | 9, 14, 17, 18, 21, 26, 31, 39; Routing, Clock, Colour ok |
| Item Properties, Batch Fades, Audio Quantize, Tempo Match, Grid to Audio, Stem Splitter, Auto FX | all controls | 1, 6, 7, 8, 9, 13, 17, 21, 24, 26 |
| Quick FX, Quick Instrument, plug-in list of a slot | tabs, types, search, tiles, footer | 16, 19 |
| Chord Pads, Stream (QR), Spectrum window | all controls | 16; "Copy Analyzer link" touches its edges |
| Menus: File, Edit, Track, Navigate, Record, Mix, View, Window, Help, rate, track, clip, arrange bar x5 | every entry read | 15, 22, 32, 33, 41 |
| Tooltips (tip, tip2) | title, text, key | ok |
| Our plug-ins: EQ, Sampler, Remix, Glow, Tape, Voice (7 pages), Comp, Breath, Verb (2), G-Bus, A-Type (2), Rack (15 modules) and the header | all visible elements | 29, 34, 35, 36, 37; A-Type: the title plate is cut by the tool bar at its upper edge; Remix: the hint is squeezed and at 2.8:1 |

Not seen: Max Guide's window (needs a file), Match to Reference with content, Rebuild Song, Comp Takes, Grid to Audio zoomed, Mouse Actions, Plugin Lab, plug-in crash and scan windows, recording state, glass, Mac fonts and
native windows, the Studio Grey look of the small dialogs, the other 40 or so rack modules. Hover and pressed states were read in the code, not photographed. `aurora` is the same as Studio Grey (Common.h, refresh()).
