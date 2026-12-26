# done-app4: mixing (branch fix-app4, from 0.1.181)

Measured with the tester's programs and one of my own (/tmp/fa4: a, b, d, e; 48 kHz, 512 samples, render and live through a hosted device; e_old = the same program with the 0.1.181 engine) and in the app
(own build of this branch, Xvfb, mouse and keys). "Touch return" 150 ms. "engine/" = tracktion_engine/modules/tracktion_engine/.

number | state | what was changed | how to try by hand
---|---|---|---
app4-1 HIGH | fixed | tracktion_TestNodes.h: where a bus receives its aux sends, each send (and the bus's own input) with one channel goes to two. The send's track is not touched: an insert behind a dry send keeps its channel count | mono vocal, send Pre-fader to a reverb bus: both sides are there
app4-2 HIGH | fixed | AutomatableParameter: what was heard until now plays on when writing begins (press, Write at Play). Read mode begins nothing | automated fader, Touch, Play, press and hold still: no jump
app4-3 HIGH | fixed | AutomationRecordManager, writing rewritten: a value stays until the next move (a gap over 50 ms), moves closer together are joined by a line | Latch: -6, wait 3 s, 0: the line is flat, then a step
app4-4 HIGH | fixed | Session.h makeFolderBus: the VCA is set by its parameter | plain folder at -10, first insert: the level stays
app4-5 HIGH | fixed | the same rewriting: a copy of the line is kept; at the release (or Stop) the last value ends and the old line is back after "Touch return time" (at least 1 ms); an empty line goes back to the value before the pass; the old value stands right before a cycle's start and at its end | Touch over a flat line, let go: the line returns within the set time
app4-6 MED | fixed | Main.cpp rippleAfter: with "all tracks" a folder's lines close the gap by the smallest shift of its tracks (none when one stayed) | Option+P twice, delete a clip before a step on a folder line
app4-7 MED | fixed | header fader of folders, FolderStrip (fader, pan), FaderPort on a plain folder: begin and end of the hold are told | folder in Touch, move, hold 3 s, let go: written until the release
app4-8 MED | fixed | a pass is one undoable action in the step in which it begins ("Fader", "Write automation" for Write at Play). Undo while the pass still runs ends it | rename a track, Write, Play, Stop, Undo: only the line comes back
app4-9 MED | fixed as decided | only the law's centre gain in front of the inserts (VolumeAndPan, CombiningNode); addMonoClipGains removed | mono + stereo clip on a track with a pre-fader send: the pan does not change the send
app4-10 MED | fixed | Project.h SoloSends: the folders above a bus are not made solo-safe any more | reverb bus in a folder, solo a vocal outside: the folder's other tracks are silent
app4-11 MED | fixed | makeFolderBus moves the VCA's points and value to the new fader in the same undo step, the VCA goes to 0 dB; the empty VCA is no longer listed on a bus | folder with a volume line, first insert: fader and line stay together
app4-12 LOW | fixed | ChannelStrip setTrack: the peak is reset when another track is shown | play, select another track: the peak box is empty
app4-13 LOW | fixed | Routing.h: the default output shows the nearest bus folder's name (strip, inspector, Track Manager, Routing and the item in their menus) | track in a bus folder: Output says the folder
app4-14 LOW | fixed | "Volume" in the box of a plain folder; "Folder" / "Folder · bus" | look at both headers
app4-15 LOW | fixed | the place of the plug-in is kept beside its ID and used on a copy only; a line chosen in an older version: Volume / Pan only | copy a folder that shows Pan
app4-16 LOW | fixed | the parameter follows an edit of its line while stopped (also Undo and paste). Not when the fader itself is moved | draw a point at the playhead in Stop
GAP: drop under an empty folder | fixed | the lower half of an empty folder's row is inside it; the free space below the last row is not | drag a track there
GAP: plain folder has no strip in the mixer | left | a new kind of strip in a main view: needs a design and his decision | -

Also changed, found on the way:
- the thinning of written points measured only from point to point (errors added up); now every removed point is within 0.3 % of the range of the line that stays (frequencies and times also within 2 % of the value).
- a bent piece of a line that a pass cuts keeps its shape (straight pieces along it), before and behind the pass.
- switching automation writing off (FaderPort "Write", Komplete Kontrol) ends what is being written then, not at Stop.
- what Undo gives back during playback is not written as a move of the fader.

## Measurements (before -> after)
case | 0.1.181 | now
---|---|---
Mono clip, pre-fader and dry send, bus L / R, render = live | -15.05 / -inf | -15.05 / -15.05 (post-fader and stereo clips as before)
... with a reverb on the bus | -16.37 / -39.90 | -16.75 / -15.93
Automated at -10, fader stood at 0, held still in Touch (track, bus, plain; mouse way and FaderPort) | -25.1 -> -15.2 dBFS | -25.1 -> -25.1 (-24.9 .. -25.2)
Write from Play on, line at -10 | heard -15.1 | heard -25.1
Latch -6 at 1 s, 0 at 3.8 s; the line at 1.5 / 2.5 / 3.5 s | -4.8 / -2.7 / -0.8 | -6.0 / -6.0 / -6.0
Touch over a flat -10 line, let go at 2.2 s | -2 at 2.39, slope to 12 s | -2 at 2.24, -10 at 2.39
Cycle 1-4 s, Touch over its end, line at 0.5 s | -5.6 | -10.0
Write over a step (-10, then -4), stopped at 3.5 s, line at 4.0 / 8.5 s | -9.6 / -6.3 | -4.0 / -4.0
Random ride with pauses over a line with bends: heard while writing against played back (9 cases: track, bus, plain x Touch, Latch, Write), mean / worst difference per block | 0.18 - 1.18 dB / 1.2 - 12.9 dB | 0.03 - 0.05 dB / 0.5 - 1.0 dB (the worst are single blocks at a step)
Undo of a pass: steps for the pass alone, nothing else touched | Write: with "Rename" together | 1, all 15 cases of the tester and 9 with the FaderPort; Latch with two faders and a mute in between: each its own step, redo gives the same points
Bent line, Touch in the middle: the line outside the pass (6 bends) | not measured | within 0.03 dB; after Undo identical
Frequency 50 -> 200 Hz ridden: the line against the moves | 1.7 % | 1.4 %
Mixed track as a side-chain key, the keyed track goes down by, pan 0 / -1 / +1 | 4.42 / 5.72 / 5.72 dB | 4.42 dB at all three
Compressor before the fader of a mixed track, near side, pan 0 / -1 / +1 | -24.08 / -22.65 / -22.65 | -24.08 at all three
Pre-fader send of a mixed track, pan 0 / -1 / +1 | -18.06 / -18.06, -15.05 / -17.15, -17.15 / -15.05 | -18.06 / -18.06 at all three
Post-fader, mono clip on a mixed track, pan -1 / -0.5 / 0 (alone: -15.05 / -15.74 / -18.06) | as alone | -18.06 / -18.06 / -18.06 (the price of app4-9: up to 3 dB lower when panned)
Plain folder at -10, first insert (program) | -20.0 | -10.0, one Undo gives all back; with a line: heard, fader and line at -10.0
Solo x, its reverb bus inside F (bus and plain folder, render and live) | a, b at 0.0 dB | silent; x as before; every other solo case prints the same as in 0.1.181
Ripple all tracks in the app, step at 6 s, 2 s clip deleted: track / bus / plain / folder with a clip that stays | 4 / 6 / 6 / 6 | 4 / 4 / 4 / 6; one Undo
Plain folder in Touch in the app, header fader held 3 s | (tester: ended 2 s after the last move) | written until the release; the left strip's fader too
Read of folder lines, ranges, Insert Silence, Cut, tempo (tester's fold, range, time) | - | output identical to 0.1.181
Save and reopen with folder lines | -338 dB residual | -338 dB

The app's checks: folderlevel failed=0, busstrip failed=0; solosend, sendlevel, busorder, mastertest ran without a failure line. Syntax check main and engine: only SYN_END.

## Not tested
A real FaderPort (messages were sent to its driver) and its motor; macOS; writing automation of third-party plug-ins' knobs from their windows; writing while audio is recorded; the master's fader in Touch; the changed names in the Track Manager's and the Routing window's menus;
44.1 / 96 kHz for the programs (the app ran at 44.1).

## Seen, not changed
- A plain folder's fader is not in dB for tracks that are not at 0: folder 0 -> -10 changes a track at 0 dB by -10.00 dB, but a track at -10 dB by -20.92 dB (the engine adds fader positions, VolumeAndPanPlugin::getVCAPosDelta). So the first insert on such a folder still
  changes the level of tracks that are not at 0 (as a bus it is -10.00). Changing the law would change his songs: his decision.
