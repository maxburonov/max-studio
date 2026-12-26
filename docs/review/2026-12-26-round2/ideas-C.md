# ideas-C: the critic of our own ideas (2026-12-26, sources of 0.1.184)

**Method.** Read: TODO.md (211 lines still marked open, 42 marked half), DAW_TZ.md, SETTINGS.md "Not yet", docs/ (studies, fxideas, maxvoice, maxai, match_reference, pitch, sale list), LEFT.md, and the open / "his decision" lines of today's reports. Doubles are joined, so one row can stand for many lines.
Each row was compared with src/, maxdsp/ and the engine by search and reading. The app was not run and nothing was compiled. "Done" means the code is there or a later log entry says so, NOT that he has heard or approved it.
**Whether he uses something** is judged from his own words in TODO / WORKLOG. The app keeps no count of used commands, and his Mac's logs were not read. "Not mentioned" is a weak sign, and it is written as such.
**Size:** S = one place, no picture. M = several places, or a picture first. L = weeks or a new subsystem.

The numbers in brackets are TODO.md line numbers (L) or the item's own number (#).

## 1. Stability and speed
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 1 | Leftovers of testers 7, 8, 9 (L1374-1376) | KEEP | Already planned for 0.1.185. app9-3 can damage memory when a knob gets its first automation point; each save stops a big song's screen about 0.28 s (measured on Linux). | S-M | a possible crash, a stop at every save |
| 2 | Window stands 0.4-1.2 s after an edit while stopped (L1364) | KEEP | In his own log. `fillNow` still runs on the window's thread (tracktion_WaveNode.cpp). Editing while stopped is his normal way of working. | M | a wait after such edits |
| 3 | 18 s in an onnx model at the first start (L1365) | CHANGE | First find out whether it was his start at all. build_mac.sh runs the self-test after a build, and that test runs the note model on the window's thread (Main.cpp:11767). PLAUSIBLE, not proven: check the time in the log before any work. | S | perhaps nothing |
| 4 | Left by app-2: short fades also at "Hear Only This Clip", deleted sections, stretched edges; tools that read a loop or a warped clip as if it ran on (L1363, part; L1304-1305) | KEEP | Hard edges can click, and a tool that reads the wrong part of a loop gives a wrong result. | S-M | clicks to hunt, wrong cuts |
| 5 | A loop not starting at 0 plays from the wrong place at another speed (L1363, first part) | KEEP | A real fault, but the fix changes old songs. Only with a mark for new clips. | M | wrong sound in new songs |
| 6 | Grid to Audio still reads the file on the window's thread (L1357) | KEEP | True, but rare. Do it when that file is open anyway. | S | a short stop, seldom |
| 7 | Tracks computed ahead (L701, L1297, backlog 34) | DROP | A new player inside the engine, against "no deep side-projects". The need has shrunk: 1 lost buffer in a real session with 60 plug-ins on 0.1.180. | L | little now |
| 8 | Fewer helper plug-ins per track (#301-3) | DROP | Same reason; no complaint is left that it would answer. | L | nothing he feels |
| 9 | Third-party plug-ins in their own process (backlog 35, DAW_TZ 4) | DROP | He said "not for now" on 2026-11-14. Safe mode and recovery copies exist; Intel plug-ins and the scan are already apart. | L | a rare crash |
| 10 | GPU drawing (#292) | DROP | It crashed and was taken out. The window now draws only what changed. | L | - |
| 11 | "Feels heavy / not free", zoom drawn late, selection slow, first perf.log rounds (#74, #81, #288, #291, #294, L1249, L1252, L1260, L1293, L1297) | DONE | One panel clock (UiPulse), side-by-side loading of Intel plug-ins, stretchers filled on their own threads. What is left is row 2. | - | - |
| 12 | Lost buffers while playing (#317, L1299, L1352) | DONE | Edits and jumps while playing are filled on their own threads (done-left 1, 2). Reopen only on a new log. | - | - |
| 13 | 944 ms stop when the graph is made (L1290) | DONE | 0.1.174. | - | - |
| 14 | ~MidiClip crashes, NaN tempo, monkey crashes, structural review (L1251-1258) | DONE | Causes found and fixed: REVIEW_1 part 1 closed, LoopInfo guard in the engine. | - | - |
| 15 | Draw only the name strip of a changed selection (L1285) | DROP | Drawing work with no measured need left. | M | not felt |
| 16 | Analyzer self-test failed once (#338) | DROP | Once, in 0.1.66. | S | - |
| 17 | Split Main.cpp by area (L1279) | CHANGE | He gains nothing from a full split, and it risks new faults. Move only the test code out: `runSelfTest` alone starts at line 8995 and runs for about 3000 lines. | M | nothing direct |
| 18 | screencheck: more actions (L1289) | CHANGE | Only for a part that is being changed, not as a project. | S | fewer drawing faults |

## 2. Recording, editing, vocals
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 19 | Match to Reference: v14 rounds, crackles, melismas, robot steps (#244-#276, #355-#365) | CHANGE | On 2026-12-02 he said he had not tested it yet. Stop improving by numbers: one song, his ear, then only what he names. | S | his time, and mine |
| 20 | Own-voice resynthesis, RVC route, reference in the singer's timbre (#252-#254, #273, #274) | DROP | A research project. He said himself this version is not needed yet (2026-11-10 18:05). | L | - |
| 21 | Notes moved by hand in Match (#255, #256) | DROP | He ended that exception on 2026-11-23; CLAUDE.md forbids it. | - | - |
| 22 | Melisma bank (#366) | DROP | "Not needed for now", his words. | M | - |
| 23 | Max Pitch in the DAW: stages, designs, Reference Singer (#143-#151) | DROP | Taken out on 2026-11-08; a separate program if ever. The lines still stand open in TODO.md. | L | - |
| 24 | Max Breath: 150-200 more ear marks, a slider in the inspector (#153, #167, #168) | DROP | It costs him a lot of marking by ear. The plug-in works, and he said it holds up well. | M | - |
| 25 | Vocal Rider (#51) | DROP | Max Voice already levels the voice, and clip gain and automation do the rest. | M | little |
| 26 | Max Voice: AIR, COLOR, SPACE, TUNE, Tame modes, boomy lows (#323d-h) | DONE | All in MaxVoicePlugin.h and maxdsp. No new modules before he has used it on a song. | - | - |
| 27 | Max Voice TUNE "Formant" (#323u) | CHANGE | Do not build it, remove the chip. The code says it has no effect: `keepFormant` is stored in VoiceTune.h and read nowhere. | S | a control that lies |
| 28 | Post-roll, late punch, relative grid, take ratings (#17, #303-PT) | DROP | He turned these down on 2026-11-12. He comps by muting clips with W. | M | - |
| 29 | AudioSuite: a plug-in printed onto a clip (DAW_TZ, #48) | DROP | Clip FX and Bounce in Place give the same result. | M | little |
| 30 | Spot window; markers that remember the view (DAW_TZ, #48) | DROP | Film work. Layouts 1-5 exist for the view. | M | - |
| 31 | Beat Detective over many tracks (DAW_TZ) | DROP | His stems come on a grid; Audio Quantize covers single clips. | L | seldom |
| 32 | Noise and room reduction (DAW_TZ) | DROP | He never asked for it, and good results need a model. | L | - |
| 33 | Hits stay sharp in stretched drums (audio_quantize.md) | KEEP | Attacks came out about half as sharp in the 11 fills measured, and he cares about punch. Later, and only if he hears it. | M-L | re-cutting drums by hand |
| 34 | Grid to Audio: 7/8, 9/8 groupings (#337, #348) | DROP | No song of his in the notes needs it. | M | - |
| 35 | Grid to Audio window: play, zoom, 6/8 (#337-#348) | DONE | Coded in 0.1.66-0.1.72. His check is row 72. | - | - |
| 36 | Loops that fit themselves to the chords note by note (#183) | DROP | The tempo, key and chord-root way is there. Note by note is Melodyne's job. | L | little |
| 37 | Several clips dragged together (L1254) | DONE | Moved as one group since 0.1.147, trimmed as one since 0.1.154. | - | - |
| 38 | Paste Time at another tempo (LEFT.md), Freeze with a side-chain key (L1350), words.wav in the self-test (L1353) | DONE | done-left 5, 3 and 11. | - | - |

## 3. Mixing and plug-ins
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 39 | Bounce the AUTO FX folder to one track (L1247), and any bus folder | KEEP | He said yes on 2026-12-22. "All effects on one track" only MOVES the clips; nothing is printed. `bounceInPlace` takes only tracks with clips, so a folder ends in "Select clips ..." (app-8-7). One fix serves both. | M | a render, an import and the muting, per song |
| 40 | Several automation lanes per track (arrange-38, L1349) | KEEP | He mixes himself, and one lane at a time hides volume while he draws a send. A picture first. | M-L | switching the lane back and forth |
| 41 | More fader height in the mixer (design-40, L1348) | DROP | It takes away the empty plug-in slots he asked for on 2026-12-22 23:38 ("only the plug-in slots have to be there"). Not again unless he asks. | M | - |
| 42 | Plain folder: fader in dB (L1370) | CHANGE | Only for folders made in new projects, old songs keep their level. A folder at -10 dB now lowers a track at -10 dB by 20.9 dB. | S-M | a wrong level, a surprise |
| 43 | A mixer strip for plain folders (L1370) | DROP | The first insert already makes the folder a bus with a full strip. | M | - |
| 44 | Rack settings that are fitted badly (L1355) | KEEP | FG-Stress is up to 69 dB off at single settings, and his rule is 1 to 1. Needs the renders on T9. | M | a wrong sound in a mix |
| 45 | More Plug-in Lab runs for A-Type 75-100 % and G-Bus 10:1 (#234b, #281, #239) | CHANGE | The default is good (about -27 dB null). Only the A-Type at 100 %, because its presets use it; the rest dropped. | M | small |
| 46 | New faces for A-Type, G-Bus and the rack (#282, #283, #306, #238) | DROP | Many mockups, no choice made, and the hardware faces are in the app and work. | L | - |
| 47 | Our own names for the rack's modules (#305) | CHANGE | Not now. The day the app leaves his studio, not before. | S | - |
| 48 | Smart EQ / Compressor / Limiter, chain assistant, other AI plug-ins (#52, #304) | DROP | He cancelled AI plug-ins on 2026-11-07. Max Voice is the chain. | L | - |
| 49 | Mastering Assistant (DAW_TZ, #48) | DROP | He masters himself. | L | - |
| 50 | A new plug-in from a VST he will send; measuring more units through the Apollo (#57, #77, #82, #191) | DROP | Nothing was sent, and he has not yet worked through our own set. | L | - |
| 51 | Early plug-in list: reverb, delay, compressor, Glow, G-Bus, A-Type, presets, tape, bypass all (#47-#49, #58, #63, #71, #75, #176, #234-#236, #298, #299) | DONE | All in src/. | - | - |
| 52 | Our plug-ins as VST3 / AU (#303) | DROP | "Not needed now, I was only curious." | L | - |
| 53 | Binaural pan (#312, #313) | DROP | Not in the code. A curiosity for headphones, useless in a club or pop mix. | M | - |
| 54 | Pre-fader send on the left only, solo silences the bus (#351 a, d); mono plug-ins to stereo (#67) | DONE | app4-1, mixer-23; `dualMonoR` in the engine. | - | - |
| 55 | Automation about 15 ms late, bus pan law (#351 b, c) | CHANGE | Measured once offline by the old engine's yardstick. Measure (b) once in today's app, then close both. | S | certainty |
| 56 | Pan law -3 dB for new projects (#302) | DONE | `new.panLaw`; old songs keep theirs. | - | - |
| 57 | "Double" sound on the vocal (#66), Auto FX delay (#200), Verb crackle (#84) | DROP | Old and without a new complaint. A new one gets a new line. | - | - |
| 58 | Auto FX marks and recipes, ducking, new design (#260-#267, L1246) | DONE | In AutoFxDialog.h. | - | - |
| 59 | Auto FX "Together" level and duck setting (L1272) | CHANGE | A recipe's effects already have a level each. Add a duck setting only if he misses it. | S | little |

## 4. Making songs, Max AI
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 60 | Rebuild Song v2, automatic rebuild, song sets, style tests, 3 / 6 / 12-bar loops, instruments cut from stems (L1311-1335) | DROP | His verdict, 2026-12-25 07:59: made in the chat 40-50 % of a finished song, by Max AI not even 10 %. | L | - |
| 61 | Direct link chat -> Max Studio through commands on T9 (L1337) | CHANGE | No command channel. One step instead: drop the delivered FOLDER on the arrange. Stems and MIDI land on own named tracks at one start point, one Undo. Today a dropped folder is skipped as "not audio or MIDI", several files ask how to lie, and MIDI goes its own way. | S-M | the sorting by hand at every delivered song |
| 62 | A set of his favourite sounds and 3-5 finished songs as taste references (L1336) | KEEP | No code. It improves every song made in the chat. He only has to name them. | S | rounds of "not this sound" |
| 63 | Learn my sounds for Nexus through CC 97 (L1320) | DROP | He said himself his Nexus is too big to measure, and it served the stopped rebuild. | M | - |
| 64 | Max AI: token use shown, read_song from a reference, desktop extension, better chord reading tool (L1328-1334) | DROP | Follows from row 60: no more building on Max AI. | M | - |
| 65 | "Claude is not signed in" shown for other errors (L1330) | KEEP | One text match ("authenticat") is too wide. The true reason is already printed behind it, so this is small. | S | a wrong hunt |
| 66 | Accuracy of chord reading, track naming, Audio to MIDI on real songs (#18, #48, #72, #212, #39) | CHANGE | No collecting of test tracks by him. The chord reader was measured on three of his songs; take new cases only from songs that go wrong. | S | collecting tracks |
| 67 | Song parts in the background (#87) | CHANGE | Used rarely. Only if it is ever reported as a stop. | S | little |
| 68 | Stem Splitter: speed, 6 stems, better models, new window (#40, #95, #100, #369) | DROP | "I usually do not use it." | L | - |
| 69 | Suno zip -> project (#224) | DROP | Replaced by row 61. | L | - |
| 70 | MIDI strum / ornament, chord pads tied to the chord track, Session View, Splice (DAW_TZ) | DROP | Never asked for, and another way of working. | L | - |
| 71 | 4-stem split, Max AI bridge and MCP tools, song-reading tools (#96, L1325-1326) | DONE | 0.1.175-0.1.177. | - | - |

## 5. The user's time, design, settings
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 72 | "To try on the Mac / to be heard" in some 25 places (#20, #332-#348, L1267, L1280 ...) | CHANGE | He will never work through them. One list of 5 steps for the next build; whatever is older and not reported counts as accepted. | S | most of the checking |
| 73 | TODO.md itself | CHANGE | 211 open marks, most of them done, dead or doubled. Close them by this list and keep one page of what is truly open. | S | wrong answers to "what is left?" |
| 74 | Glass for all windows (#370) | DROP | He took Settings out of it himself. The look has since changed to flat grey. | L | - |
| 75 | "What sets us apart", small animations as in the reference (L1281, L1283) | DROP | He rejected the mockups made for it (2026-12-22 23:34); the animations would need a recording from him. | M | - |
| 76 | Render window, plug-in settings page, Logic-like design, icons, MIDI editor (#68, #95, #97, #182, #214, L1261-1275) | DONE | In the app since 0.1.151-0.1.160. New faults come as pictures from him. | - | - |
| 77 | Contrast of red / blue words in Studio Grey and of names on bright clips (L1372) | CHANGE | Only the clip names: 10 of 96 colours are under 3 : 1. He works in one theme; ask nothing, send one picture. | S | reading names |
| 78 | Cmd+M / Cmd+F as on the Mac (L1372) | DROP | His hands know Melodyne and Word Stretch on these keys. | S | - |
| 79 | MPE, MIDI clock / MMC, VoiceOver, small targets, tags in AIFF / FLAC, 0.45 LU momentary (L1372) | DROP | The standards tester himself says "no for him". Reopen when he buys such a device. | L | - |
| 80 | SETTINGS.md "Not yet" list; Settings, stage 2 (#28, #32) | DONE | Pre-roll, dual pan, waveform style, overlaps, mouse table, MIDI takes and others exist. The list is out of date; the rest has no user. | - | - |
| 81 | Action registry, editing keys held as modifiers, key on any control (#302, #307, ableton.md) | DROP | Action List, own shortcuts and Mouse Actions are enough. | L | - |
| 82 | Any controller recognised, profiles for other makers (#21, #25) | CHANGE | Only the devices he owns. MIDI Learn covers the rest. | S | - |
| 83 | Studies of other programs (#300, #308) | DROP | They have given their results; the trial never started. | L | - |

## 6. Business and big systems
| No | Idea | Verdict | Reason | Size | Saves him |
|---|---|---|---|---|---|
| 84 | Max Engine lines (#341, #344, #349-#354, #362) | DROP | Removed on 2026-12-01, and forbidden by CLAUDE.md. The open marks are leftovers. | L | - |
| 85 | Selling, Windows version (#345, #346, #371) | DROP | "Selling is not the plan any more." SALE_READINESS.md stays as a paper. | L | - |
| 86 | Review rounds: Logic study, plug-in test, 4-layer checks, tester teams (#177, #182, L1248-1250, L1340-1369) | DONE | Carried out. After 0.1.185 no third round without a new version of the app to test. | - | - |

## The 7 worth doing first
1. **Row 1 - finish 0.1.185** (S-M). A possible crash and the stop at every save, before he starts songs.
2. **Row 2 - no more standing window after an edit** (M). It is in his own log, and he meets it in normal work.
3. **Row 4 - the last hard edges and the tools that misread loops** (S-M). Clicks and wrong cuts in vocals.
4. **Row 39 - bounce a bus folder to one track** (M). He agreed to it; it serves Auto FX and drum folders alike.
5. **Row 61 - drop a song folder, everything lands right** (S-M). It fits the way of making songs he approved.
6. **Rows 72 + 73 - one check list of 5 steps, TODO.md tidied** (S). It costs him a few steps instead of some 25 checks.
7. **Row 44 - fit the bad rack settings again** (M). They sound wrong today, and his rule is 1 to 1. Needs T9.

Next after these: rows 5, 42, 40. Row 62 costs no code and can start any day.

## To simplify or take out
Nothing here needs his files changed. Old projects must open as before: menu entries go, the code that plays old songs stays.

| What | Why, and how judged | How |
|---|---|---|
| Max Voice TUNE: the "Formant" chip | It does nothing. CONFIRMED by reading: the value is set in VoiceTune.h and never used. | Remove the chip, keep the saved value readable. |
| Track > AI: "Rebuild Song..." and "Learn my sounds" | He stopped this way himself (2026-12-25 07:59) and judged the result under 10 %. | Out of the menu, still in the Action List. Delete the windows later if he does not miss them. |
| Track > AI: Drum Beat, Chord Progression, Bass Line, Melody, Lay Out a Song Form | Style rules, not a model. I found no request or use by him in the log (weak sign), and he now gets songs from the chat. | One submenu "Ideas" at the end; the code stays. Ask him once. |
| Stem Splitter in the clip functions | "I usually do not use it." Chord reading and Max AI need its model. | Keep it in "AI & Convert" only, no more work on it. |
| "Stream" button on the master strip | It holds a place on the strip he looks at most, and I found no use of it in the log (weak sign). | Move it to the Window menu. Ask him once: does he listen on the phone? |
| Max AI: three brains, "Simple - offline" among them | Three choices for one panel. The offline one exists mostly for the Rebuild path. | Show only Claude (signed in / key) once Rebuild is out of the menu. |
| Test code in Main.cpp, StemBench.h, the in-app Plug-in Lab | Not in his way, he never sees it. It makes the largest file harder to change safely; a separate Plug-in Lab app exists. | Tests into a file of their own. StemBench out. The Lab only after checking that the Mac no longer uses its request file. |

**Left alone on purpose:** Big Clock, Chord Pads, Performance, Track Manager, Layouts, Mix Snapshots, Batch Fades, Quick Actions. No sign that they disturb him, and taking them out would save nothing he feels.
