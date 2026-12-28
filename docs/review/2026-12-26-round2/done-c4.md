# done-c4 - findings of code10-4.md (branch fix-c4)
Fixed 20, not a fault 0, left 0 (c4-11 solved in another way than proposed). Checked: clang syntax check of Main.cpp. The app was not run. Small programs: the shipped FaderGang + GroupLinker lines (c4-3) and the shipped AutoRange::pin (c4-19) over stand-ins for the engine's classes.

number | state | what was changed | how to test by hand
---|---|---|---
c4-1 | fixed | Inspector.h Transpose and Velocity: the clip moves as one, as far as its end notes can; the row shows what was really done | velocities 60 / 100 / 120: Velocity to +64 and back in one drag: 60 / 100 / 120 again (the row stops at +7)
c4-2 | fixed | Main.cpp mixer.onTrackClick: a plain click selects only that strip at the press; Cmd / Shift, faders, M S R as before | Cmd-click three strips, plain click on one: only it is lit
c4-3 | fixed | Routing.h FaderGang::begin: one member per other group is moved (the quietest that is not off and not automated), GroupLinker moves the rest; without such a member the selected ones move by themselves. Measured (program): one track, a member, free + 1 or 2 members, members only, two groups, an automated member, past +6 and back: all equal | group B1 B2 B3; select B1, B2 and a free track, drag the free fader 6 dB down: all four -6
c4-4 | fixed | ChannelStrip.h FX button: TrackHelpers::nextSlot | low window, 7 plug-ins on the master, FX: the new one goes before the last (the limiter) or into a gap
c4-5 | fixed | Dash.h (and the phone's page in Stream.h): time nobody watched is empty, the 60 s line starts again after it | play 1 minute, then open the big meters: only what follows is drawn
c4-6 | fixed | Dash.h: follow() acts only when Play / Stop changes; Follow play off ends the pause, on takes the state there is | playing, Pause in the big meters: it stays paused until Start or the next Play
c4-7 | fixed | TrackManager.h deciding(): the first row that has the cell decides; also for a click on a cell of a selected folder row | folder first in the list, head R twice: armed, then off
c4-8 | fixed | Session.h makeFolderBus in insertAtSlot: the first insert of a plain folder adds Volume & Pan (with the VCA's level, the VCA to 0 dB; an automated VCA is left alone) and the meter in the same undo step; meterOf only for a folder with a fader; the inspector changes its strip within 0.5 s, Undo too; the VCA is no insert any more (Bypass all switched it off). Older folders that already have inserts and no fader are not converted (their sound): the inspector shows their small strip, in the mixer their fader is off | older project, plain folder at -6 dB: insert an EQ: full strip at -6 dB; Undo: small strip at -6 dB
c4-9 | fixed | TrackHelpers::forgetMuteLevel from the strip's fader, the typed level, the inspector and the FaderPort | M at -3, fader up to -10, later to -inf, M: not -3
c4-10 | fixed | Loudness.h: paused atomic, the song's true peak stands still while held (the bars go on) | Stop, play loud notes: True peak does not change
c4-11 | fixed, in another way | "Add a plug-in..." in a plug-in's right-click menu, "Add another send..." in a send's. Not the proposed fold: in a low window it would hide the last plug-in / the only send with its knob behind "+1 more" | low window, all rows full, right-click a send
c4-12 | fixed | ChannelStrip onRowsChanged (set per strip by MixerView, not a static hook): the left column is drawn again | add a send that needs a new row: the names on the left move too
c4-13 | fixed | showAddSendMenu: its own bus is greyed | a bus's strip, empty send row
c4-14 | fixed | consoleRows counts folder buses | folder bus with 6 plug-ins, the tracks with 2: all are shown, one row free
c4-15 | fixed | right-click changes no cell and no column head (Input / Output open their menus) | right-click on M
c4-16 | fixed | "FOLDER", tooltips and undo names of a plain folder | plain folder from an older project
c4-17 | fixed | a copy loses maxBypassAll and is on. maxLLBypassed stays on purpose: Low Latency is a mode of the whole project, it switches the copy on again when it ends | Bypass all, Cmd-drag a plug-in to another strip
c4-18 | fixed | Inspector.h begin: "Clip: " only with clips | track Volume in the inspector, Undo History
c4-19 | fixed | Automation.h straighten(): a bent segment that is cut is first drawn with straight pieces that follow it (more where it bends more, not a fixed 1/16; 10 - 40 points). Measured with a stand-in bend: within 0.4 % on normal bends; at a jump of an extreme bend the difference stays within about 4 ms | a Fast start segment, move a range in its middle: the rest keeps its shape
c4-20 | fixed | a device that is gone: message, nothing changed | unplug an interface while the Input menu is open
