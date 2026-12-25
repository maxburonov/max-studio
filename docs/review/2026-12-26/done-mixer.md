# Fixed: mixer / routing / master / inspector (branch fix-mixer)

Checked with the syntax check only (main and engine); nothing was run, nothing was heard. Every "by hand" line is still to be done on the Mac.

number | state | what was changed | by hand
---|---|---|---
mixer-1 | fixed | wheel off on fader and pan: ChannelStrip, FolderStrip | scroll sideways over a fader: the mixer moves
mixer-2 | fixed | SmartInspector: a slider moves only from its bar, relative to its value (at most half a step a pixel, Shift = fine); word and right-click do nothing; Volume up to +6 | click "Gain" and its number: no jump
mixer-3 | fixed | IdleTracks: buses that a folder bus sends to stay awake | reverb only on a folder bus: stop 2 s, play, render
mixer-4 | fixed | engine EditNodeBuilder: MaxMonitor is taken out of the master list and put after the master fader | master -10 dB: LUFS falls by 10.0; mono, dim, reference, phones
mixer-5 | fixed | `Buses::freeBus` (Routing.h) in strip, New tracks, Max AI; Max AI names its bus; all 32 taken is said | Max AI send, then "New delay bus": two letters
mixer-6 | fixed | SoloSends collects the folders' sends (also of kept folders) | solo a track in a folder bus with a reverb send
mixer-7 | left | `setTarget (.., true, ..)` in the four toggleArm functions is the same code as midi-1 / arrange-4, given to another fixer; if that fix leaves `true` for audio tracks, change it to `false` | R on two tracks without input
mixer-8 | fixed | record safe checked in FaderPortDriver::toggleArm and in the inspector's R | Cmd-click R, then Arm on the FaderPort
mixer-9 | fixed | comment and meter mode mark the project changed; a group is an undo step | write a comment, quit: it asks
mixer-10 | fixed | the master's level before mute is in the project (`maxPreMuteDb`), one undo step; M follows the fader | -4 dB, M, save, reopen, M: -4 dB
mixer-11 | fixed | GroupLinker: an automated fader does not count; level, mute, solo counted apart | automation on A plays, move B
mixer-12 | fixed | Exclusive solo leaves the soloed track's own group alone | exclusive solo + a group
mixer-13 | fixed | GroupLinker goes through folder buses too | folder bus and track in group A
mixer-14 | fixed | RoutingWindow: rows scroll both ways, head row and help line stay | 60 tracks, 12 buses
mixer-15 | fixed | insertAtSlot goes before the plug-in in that slot | C onto slot 1: C, A, B
mixer-16 | fixed | `Inputs::set`: an armed track stays armed; refused while recording with a status line, box goes back | change the input while armed / recording
mixer-17 | fixed | Unmute All, Unsolo All and the M / S columns write through the undo manager; a soloed column works with Exclusive solo | Unmute All, Cmd+Z
mixer-18 | fixed | send menu and Routing list the buses in use under their track's name, "(no return)" when nothing receives | delete / rename a bus track
mixer-19 | fixed | the chosen tap is kept on the send (`maxTap`); a new insert goes after dry sends; dry on an instrument track is after the instrument | dry send on an empty track, add a compressor
mixer-20 | fixed | reference: Dim, Mono and phase as on the mix | Dim, then Reference
mixer-21 | fixed | the measurement follows Play from the master strip too; right-click the LUFS numbers = reset; level match keeps its last sure value for the first 3 s after Play | play verse, stop, play chorus
mixer-22 | fixed | Step Rack: rows clipped and scrolled by the wheel, "+ Sample" stays at the foot | 14 channels
mixer-23 | fixed | engine: `Track::soloFeed`, set by SoloSends - what feeds a soloed return keeps running for its sends (also through folders and buses in between); muted tracks stay silent | solo the reverb bus
mixer-24 | fixed | a click on a number in the inspector opens the box to type it (double-click = default, as before) | click the Fade in value, type 350
mixer-25 | fixed | pan value under the knob, click = type; "Type the pan..." in its menu | click the value, type L30
mixer-26 | fixed | M, S, R and the fader on one of several selected tracks act on all (strip, header, inspector; M / S keys); Cmd / Shift-click on a strip selects | select six, M; drag one fader
mixer-27 | fixed | the mixer comes to a track selected elsewhere; double-click the name = rename, right-click = the header's menu | select a track in the arrange, open F3
mixer-28 | fixed | send menu: On, Type the level, Send to, Show the bus | right-click a send
mixer-29 | fixed | folder buses and the master in Performance; "waits for" worked out where signals meet | plug-ins on a bus and the master
mixer-30 | fixed | L and R peaks each their own | pan hard left
mixer-31 | fixed | "-inf" is really off (strip, Routing, typed, inspector's Volume) | drag a send down: silent
mixer-32 | fixed | double-click on the send knob opens the box | double-click a send knob
mixer-33 | fixed | Routing: right-click = the send menu; new sends use Settings > Mixing > Sends; named undo steps | right-click a send cell
mixer-34 | fixed | slot number through the undo manager; nextSlot changes nothing any more | A to slot 5, Undo
mixer-35 | fixed | Output for every selected row; Input can be chosen (every selected row); an old error is cleared | select 3 rows, click Output / Input
mixer-36 | fixed | samples can be dropped (Finder, Browser); "+ Sample"; chips scroll, buttons keep their place; new, cloned, renamed pattern have undo | drop two samples on the rack
mixer-37 | fixed | the tap does not look at bypass; pasted sends keep their order | bypass all, Copy / Paste routing
mixer-38 | fixed | a selected folder bus shows the full strip under the inspector; the small strip stays for plain folders | folder bus with 8 plug-ins and a send
mixer-39 | fixed | rows that do not fit are behind "+3 more" on the last row (strip and master); not by a wheel scroll, the wheel belongs to the mixer | 18 plug-ins, or a low window
mixer-40 | fixed | Quick Controls follows the plug-in list; folder buses and the master too | remove a plug-in while it is open
mixer-41 | fixed | one loudness target (dash.preset); strip box, Settings and big meters move together; "Club -8" added; joined once at the first start | -9 on the strip, open the big meters
mixer-42 | fixed | "Cannot read / Not found" on the reference button; a chosen reference is saved with the song | choose a broken file; two songs, two references
mixer-43 | fixed | an empty toolbar stays empty | remove the last button, restart
mixer-44 | fixed | level and pan tooltips from the strip; the unseen delay work removed | hover the level box
