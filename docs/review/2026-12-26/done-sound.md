# Sound - done (2026-12-26)

Measured on the Linux server (2 slow cores), real `Project` class + real engine through the hosted device, 48 kHz / 512; programs in /tmp/sound-build (`bin_0base` = before, `bin_1merged` = this branch with main 0fd0223).
Nothing was run on a Mac. After the last merge of main (1543676; no change to the playback engine) only the syntax was checked, main and engine: clean.

| number | state | what was changed | by hand |
|---|---|---|---|
| 1, 12 | fixed | A clip that nothing stretches is read as it is (session's rate) or only rate-converted; never through a stretcher. Also when stretch markers are on but not moved | drop stems, cut them together, play |
| 2 | fixed | A stretcher that was filled while the file could not be read is filled again | open a project with stretched clips, press Play at once |
| 3 | fixed | Filled at the speed it plays with; the stretch marker at 0 counts | first marker at 5 s dragged to 6.25 s, listen to the start |
| 4 | fixed | Soloist: the right number of samples thrown away at the start of a file | vocal from the start of its file, speed 0.8 |
| 5 | fixed | Speed without the stretcher: the converter runs on over the blocks (both converters) | Tempo Match with Resample |
| 6 | fixed | Instruments: stereo before the first clip, all projects. Buses and tracks fed by tracks: 0 dB only in new projects (Settings > Mixing > "Buses at full level", kept in the project; absent = old level) | new project: stereo track into an empty track |
| 7 | fixed | A muted track sends nothing, still keys a side-chain, still feeds a soloed bus | mute a kick that keys the bass and has a reverb send |
| 8 | fixed | Plug-ins that Low Latency switches off leave the graph, their delay too | linear EQ on a track, Low Latency |
| 9 | fixed | Every render switches them on and off again after | the same, then render |
| 10 | fixed | No stem of its own for a track that plays into another track; the destination gets one; lines at the end of the render say so | Kick > Drum track, stems |
| 11 | fixed | The new freeze file is announced to the cache | freeze, press Play at once |
| 13 | fixed as far as known ahead | The next clip start, cycle start and loop start are filled on the filler threads; a second stretcher changes places at the jump. Not known ahead (a click into the middle of a clip while it plays): in the block, as before | cycle over stretched clips |
| 14 | fixed | Line at the end: "Solo was on: only ... is in the file" | Solo on, render the mix |
| new | fixed | Tape stop / Tape start: the render never came to an end with a stretch mode (it asked for more than the queue holds), and a full-level chirp of up to 10 ms sounded at the clip's edge | Tape stop on a clip, play and render |

## 24 stems cut together at every bar of 127 BPM, 4 audio threads: worst block of two passes (limit 10.67 ms)
| | before | after |
|---|---|---|
| plain, 48 kHz | 181 ms, 14 blocks over | 3.4 ms, 0 over |
| plain, 44.1 kHz | 184 ms, 25 over | 8.8 ms, 0 over |
| speed 1.1, Polyphonic | 179 ms, 23 over | 66 ms (not at a cut), 4 over; at the cuts 8.2 ms |
| speed 1.1, Soloist | 68 ms, 9 over | 13.3 ms, 1 over; at the cuts 6.3 ms |
| follows the tempo, Polyphonic | 182 ms, 13 over | 15.5 ms, 9 over |
| follows the tempo, Soloist | 76 ms, 9 over | 12.2 ms, 1 over |
| pitch +2, Soloist | 150 ms, 27 over | 10.0 ms, 0 over |

The blocks still over come from 24 stretchers at once on two cores (the median block alone is 2.6 - 3.9 ms). Memory asked for inside the block, on the calling audio thread: before up to 45 times in one block (first pass), after 0.

## Right and in time (before -> after)
- Plain clip at the session's rate: the file bit for bit, playback and render, all 12 start / offset pairs; 23 kHz -26 dB -> 0 dB.
- Speed from the start of the file, time error: Polyphonic x0.7 -40.7 -> -0.1 ms, x1.5 31.8 -> 0.2, x2 47.4 -> 0.0; Soloist x0.7 -18.7 .. -29.6 -> 1.9 .. 3.4, x1.5 12.5 .. 15.7 -> -1.3 .. -2.7. Follows the tempo 8.0 / 9.8 (render / play) -> 0.1.
- Playback against render, sample for sample the same after: plain, 44.1 kHz, reversed, looped, pitch, speed 0.5 - 2, following the tempo, stretch markers, tape start / stop.
- Speed 1.1 without the stretcher, distortion + noise: -28.6 -> -120 dB.
- Low Latency: 96 -> 0 ms; a render with it on is the same as without it, bit for bit.
- Stems against the mix (Kick, Snare > Drums > Group, a send to a reverb bus): no match -> bit for bit.
- First sound after a freeze: up to 3.2 s -> at once. Muted key track's send: -18 dB -> silence.
- Cut while playing: a break of 0.44 -> none (biggest step 0.00864, as the pure sine).
- Tape start / stop, zero crossings of a 1 kHz sine in the 8 ms at the edges: 315 / 114 -> 1 - 3 / 0 (full speed is 16).

## Left
- Polyphonic slower than x0.5: the method uses random phases there, so playback and render are never the same samples (time error 1.5 - 5 ms, before 29 - 49).
- A cycle that starts in the middle of a stretched clip: every pass is the same, but not sample for sample the render (that one starts its stretcher earlier).
- Not in the 14: Freeze does not hear a side-chain key (bass -17.28 dB live, -15.05 dB frozen).
- Not measured: Melodyne (ARA) clips - their way through the engine was not changed; real plug-ins, the T9 drive.
- Projects made from a template saved before this: old bus level, until "Buses at full level" is ticked.
