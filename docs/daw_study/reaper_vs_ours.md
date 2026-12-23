# How the reference DAW works, beside Max Studio (2026-12-23, user 05:52 - 06:04)

Sources, all open: its window layer WDL / SWELL / LICE (github.com/justinfrankel/wdl, zlib licence), the official extension SDK
(github.com/justinfrankel/reaper-sdk), whatsnew.txt in his copy (7.48), its published settings help, and our own measurements of 2026-11-11
(`reaper.md`, `reaper_structure.md`). The program itself was NOT opened: its licence forbids it (EULA 3.1). So the engine is known from what its makers
publish and from measured output, not from its code. No code was copied.

| | It | Ours | Verdict |
|---|---|---|---|
| Drawing | A changed place is only marked (`InvalidateRect`); one timer then draws every marked window in one pass and shows them together; hidden windows are skipped | One window, marked places (since 0.1.164) | same idea now |
| Who tells the panels | The change itself, all in one round; scripts can hold the drawing back until a batch is done (`PreventUIRefresh`) | 14 kinds of panels each looked on its own clock, 6 - 60 times a second | **difference found, fixed in 0.1.167** (UiPulse) |
| One changed item | One item or one envelope is refreshed (`UpdateItemInProject`) | A track lane is rebuilt when a clip is added / removed; a moved clip alone | partly |
| Mouse | One owner of the drag; told when it loses it; the owner may be deleted during the click (`WDL_DestroyCheck`) | JUCE does the first two; held pointers since 0.1.160 | same |
| An edit while playing | Not published | The playback graph is made again: 7 - 20 ms on the test machine with 607 clips (split, move, fade, delete) | not the cause of "not free"; watched on his Mac now |
| Effects | Tracks are computed about 200 ms ahead on other threads ("anticipative FX"); the audio thread only mixes finished blocks. Live tracks in real time | Everything is computed in the audio callback (4 threads) | **big difference, open** |
| Stopped | No effects computed: 2.5 % CPU | 1.9 - 3.2 % (silence gate) | same |
| Audio files | Read ahead 1200 ms | read-ahead cache | same idea |
| Waveforms | Small files, about 300 points a second, several at once, longest first; built in steps | our peak files in the background | same idea |
| Plug-ins at open | Not measured with the same project | One after another on the window's thread: MIX.maxs 53 s for 73, three of them 37 s | open |
| Settings, keys, menus | One list of numbered actions; keys, menus, toolbars, mouse all refer to it | Action List, key settings; mouse only in part | partly |

## Measured (Linux test machine, tools/screencheck/lag.py, scene of 607 clips; ms from the key press; the key itself takes 16 - 20)
| Action | 0.1.166: first / last part | 0.1.167 |
|---|---|---|
| Mute by key | 27 - 28 / 61 - 95 | 28 - 31 / 28 - 31 |
| Mute off | 39 - 44 / 86 - 93 | 29 / 29 |
| Zoom in: clips / ruler | 67 - 73 / 94 - 97 | 48 - 58 / 48 - 58 |
| Zoom out | 47 - 136 / 83 - 136 | 49 - 62 / 49 - 62 |
| Opening / closing the mixer | 54 - 97 / 61 - 103 | 52 - 86 / 52 - 147 (no gain) |
| Select all | 47 - 65 / 79 - 83 | 45 - 93 / 93 - 111 (no gain) |

The inspector's late change after Undo (0.8 - 1.3 s) is the loudness measured in the background, not a delay.

## Our own log was blind
It counted only frames over 60 ms late. "FEEL last minute" (0.1.167) counts holds from 8 ms and the cost of the playback graph.

## Next, by what he would feel
1. His FEEL lines after an hour of work: they decide the order below.
2. Opening the mixer and select all: what takes the time.
3. Plug-ins at open: which ones may load side by side (those in the bridge first).
4. Tracks computed ahead: the largest step, in the engine; needs its own plan and his yes.
