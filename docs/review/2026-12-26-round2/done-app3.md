# done-app3 - beat making (report app-3.md), branch fix-app3, from 0.1.181
27 of 27 fixed (2 HIGH, 13 MEDIUM, 10 LOW, 2 GAP), the open 6/8 item of TODO.md, and 3 faults found on the way. Nothing left.
Measured with the tester's own cases (his a.cpp compiled against this worktree, engine's sampler unit compiled anew) and new ones, on Linux, 48 kHz unless said. The app itself was not built: menus and status
lines were not seen in the window (only a picture of the Step Rack alone, 3/4).

| Number | State | What changed | By hand |
|---|---|---|---|
| app3-1 | fixed | New channels, and a new sample on an old channel, play the whole sample. Channels of saved projects stay as they were. Right-click on a channel > How Long a Hit Plays > Whole Sample / Only the Step, or All Channels; one undo step. Who chose "Only the Step" keeps it for the next samples. A chopped slice rings to its end with a 3 ms fade. The preview plays the whole hit (at most 3 s) | Old song: right-click the kick, All Channels: Whole Sample |
| app3-2 | fixed | A pattern's clip changed by hand is his from then on (it leaves the pattern in the same undo step, the status line says so). In the piano roll, Quantize, transpose, clip velocity, slip, stretch, Max AI. "Make Unique" has Undo. Redo finds the moved notes too | Starter, Kick clip, F7, draw, F6, click a step: the notes stay |
| app3-3 | fixed | The song carries its own copy of the swing (written when a swing is chosen, and at the next save of an old song). MPC and 6/8 are made again from their name. Nowhere to be found: said in the status line | Open a swinging song on another Mac |
| app3-4 | fixed | Another file: the slice's start and length are cleared | Chop, Replace sample on a slice |
| app3-5 | fixed | Clips with the swing in their notes never get it a second time; one that had it twice is put right when a swing is chosen | - |
| app3-6 | fixed | The first sample makes "Pattern 1" in the same undo step | Empty project, F6, + Sample |
| app3-7 | fixed | Where a bar is not 16 steps the list also has 1, 2, 4 bars of the signature at the playhead; a new pattern is two bars long | 3/4, + New pattern: 24 steps |
| app3-8 | fixed | A new channel gets an (empty) clip wherever the others have a pattern | Send to Arrange, + Sample, click a step, play |
| app3-9 | fixed | The pattern's clips that had exactly its length get the new one, up to the next clip; said when one cannot | 16 -> 32 steps with a clip in the arrange |
| app3-10 | fixed | Patterns begin on each bar where they do not fit into it. 4/4 as before | 3/4, chords, Add a Player: Whole notes |
| app3-11 | fixed | The bar line is one of the places, nothing goes past it | 7/8, 1/8, Swing 66, Q |
| app3-12 | fixed | The voice taken over fades in 3 ms beside the new one. Only samplers made from now on ("softSteal"), old ones as they were | New Max Sampler, 808, Voices 1 |
| app3-13 | fixed | Every note is placed by quarter notes through all signatures; the clip has whole bars of the place | - |
| app3-14 | fixed | Draw, move, duplicate, paste, nudge, numbers: when a note begins after the clip's end the clip grows to the end of its bar, up to the next clip (else said), same undo step. A note that only rings over the end changes nothing | F7, one bar, Cmd+A, Cmd+D |
| app3-15 | fixed | Steps "Next / Previous / Replace sample"; sample name, sound and channel name come back together. The channel's name follows the sample while it is the sample's name | Arrow, Cmd+Z |
| app3-16 | fixed | The same pattern at the same bar: "it is there already". Over other clips: placed, and said | Send to Arrange twice |
| app3-17 | fixed | While the song plays a preview stops nothing. A channel with "Only the Step" has no preview while playing | - |
| app3-18 | fixed | The light follows offset and loop, on the first channel that has a clip there | Looped pattern clip |
| app3-19 | fixed | Every pass of a loop, no muted notes | - |
| app3-20 | fixed | Said: "No chords any more: 1 player keeps its notes ..." | Clear Chord Track |
| app3-21 | fixed | The drawn length is kept in quarter notes; grid, snap, lines and Q use the signature of the place | 6/8, draw a note |
| app3-22 | fixed | Every step between two mouse places | Quick drag over the steps |
| app3-23 | fixed | The copies are made when the drag begins | Option + click |
| app3-24 | fixed | No note, a line in the status bar | - |
| app3-25 | fixed | Drums folder and Synth of the Beat starter at -6 dB both (balance as before) | New Beat starter, render |
| app3-26 | fixed | The row's difference to the usual level stays with < > / Browse / drop / Pick all again. A closed hat (42, 44) stops the open one (46) in kits made from now on | Drum Kit: gain, then > |
| app3-27 | fixed | Right-click on a pattern: Rename, Delete Pattern. Its clips keep their notes as ordinary MIDI clips; one undo step | - |
| TODO 6/8 | fixed | A new pattern / chord player in x/8 counts sixteenths and quarters as they are written; a pattern sent into a part with another signature too. Old ones as they were | 6/8, new pattern |

Found on the way, fixed:
- Crash (0.1.181 too): + Sample, rack closed, Cmd+Z: the engine deleted the channel's Transient plug-in while the rack's knobs held its parameters (valgrind: read of freed memory). ChannelRack.h letGo() / bound.
- The arrows in the Step Rack and in the Drum Kit window silenced the sound they had just started (the new file was loaded after the note): the file is loaded first now (the fault: by reading; after: the rack's sound still plays 0.5 s after the arrow, the Drum Kit's not tried).
- A slice that ends inside a sound clicked as soon as it rang to its end (app3-1): 3 ms fade.

## Measurements (before -> after)
- `cut`: Kick 98.4 -> 450 ms, Clap 98 -> 350, Open hat 98 -> 500, Snare 98 -> 300; difference to the whole sample -4.3 / -10.7 / -6.0 / -15.9 dB -> below -310 dB.
- Old project (starter with a swing, a third pattern clip, a Max Sampler with Voices 1, a chord player; made by the 0.1.181 code) rendered by the old and the new code, 7 tracks (the six drums and the sampler; not the synths, their phases are random): largest difference 0.
- Slice of a sine, step at its end: 0.555 with the old engine unit (open ended) -> 0.0089 (inside the sine 0.0080).
- `chop`: peak 0.0025 -> 0.40. `steal`: 0.4723 -> 0.0070 (8 voices 0.0062). `bake`: 177.8 -> 155.0 ms. `previewcut` at 1.5 s: silence -> -13.7 dB.
- Swing 62 % opened with other settings: 125 -> 155 ms; a groove read from a file: all 16 places as on the first computer.
- `roll`, swing 66: places that passed a nearer bar line: 18 of 280 (7/8), 18 of 120 (3/4), 18 of 200 (5/4), 38 of 240 (6/8) -> 0 in all. First note drawn in 6/8 and 7/8: 1/32 -> 1/16.
- `midsig`: six quarters at 120 BPM at beat 10: every 0.25 s -> 0.5 s; over the change: 0.5 s all the way.
- `players` 3/4: Whole notes on 0 in every bar, Pop 8th stabs the same in every bar; 4/4 the same places as before.
- 6/8, new pattern: sixteenths 125 ms apart at 120 BPM; new Whole notes: one a bar.
- `n1` 16 -> 32 steps: heard 0, 0.5, 1.0, 1.5 -> also 2.5 and 3.5 s. Channel added later: silent -> heard at 0.5 s. Sent twice: 3 clips, +9.5 dB -> 1 clip, 0 dB.
- `outside`: Cmd+D 4 of 8 heard -> 8 of 8. `place`: quick drag 2 of 9 steps -> 9 of 9.
- `kit`: after the arrow +6.6 -> -6.0 dB (as he set it). Open hat 0.6 s after its hit with a closed one between: -30.1 dB -> silent.
- Beat starter, 5 renders each (the synth's phases differ every time): 2.3 ... 4.2 dBFS -> -2.6 ... -0.8 dBFS, no sample at full scale.
- Still as before: `undo` 22 of 22, `tim` none missing, worst 3.5 samples, `loop`, `rackswing`, `glueswing`.
- Undo / Redo of an added channel, 6 times: crash in 2 of 2 runs of the 0.1.181 code -> none in 5 runs.

## To know
- Whole samples lie over each other: a kick 450 ms long with hits 214 ms apart (starter) is 2.9 dB higher at its peak than the cut one. The Drum Kit does the same.
- The engine's sampler plays at most 32 sounds at once: a sample longer than 32 steps on every step (over 3.4 s at 140 BPM) loses hits when it plays whole. Not changed.
- Players in 3/4, 5/4, 6/8 of a saved song keep their notes until the chords change; then they are written by the bars.
- Not tried: the app's window (menus, status lines), a real Mac, a MIDI keyboard, two computers (two settings folders instead).
