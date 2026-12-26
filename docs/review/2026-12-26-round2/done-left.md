# Leftovers - done (2026-12-26)

Measured on the Linux server (2 cores, others at work on it), real `Project` + engine through the hosted device, 48 kHz / 512, one audio thread (time in the block = processor time of that thread). Programs in /tmp/left: `edit`, `align`, `freeze`, `midi`; `_merged` = 0.1.178, `_new` = this branch before main was merged in. After the merge (main da6fe05) only the syntax was checked, main and engine: clean. Nothing was run on a Mac, and the app was not built: items 4, 5, 7 - 12 are read and syntax-checked, not tried.

| item | state | what was changed | by hand |
|---|---|---|---|
| 1 | fixed | A known file's reader does not wait for the cache's two threads any more. A clip cut, trimmed or faded under the playhead takes over the stretcher that sounds; one changed otherwise lets the old one sound until its own is filled on the filler threads. While playing, nothing is filled on the window's thread | cut, move and re-pitch stretched clips while the song plays |
| 2 | fixed | A jump into a stretched clip (also one with stretch markers): filled on the filler threads, run after the playhead, 5 ms fade. All clips of a jump begin at the same place, so stems and doubles keep their phases. In the block only when it takes under a fifth of it, or for a cycle too short to be filled otherwise | click into the middle of the song while it plays |
| 3 | not a fault any more | With the app's hook the frozen file has the ducking. Nothing changed | freeze a bass keyed by the kick |
| 4 | fixed | Tempo Detect, What Is on This Track, a clip on the Signature lane, Tempo Match: the file is read in the background. Left: a clip on the Tempo lane (Grid to Audio) still reads on the window's thread | the four on a long file |
| 5 | fixed | Paste / Duplicate Time: MIDI and clips that follow the tempo keep their beats (also 4/4 into 6/8), recordings their seconds; the room is the range's beats, with a recording in it the longer of the two. A self-test was added, not run | copy 4 bars at 120, paste them where the song is at 60 |
| 6 | fixed | Reversed clips are read as they play (main's c3-1 kept in the merge). The last value of each controller before the start, not the first | pedal down and up, cut after it, play |
| 7 | fixed | The bar's icon pairs give way before Snap: playhead, then automation / Word Stretch, then global tracks | 1280 px, browser open |
| 8 | fixed | Routing: click = type the level, double-click = 0 dB, remove in the right-click menu | Routing window |
| 9 | fixed | "Straight Gate" is not offered (both pictures of the panel read Mix 0; no other measurement). It keeps its number for saved projects | Max A-Type's list |
| 10 | fixed | "(n sysex messages left out)" in the status line | export a clip with sysex |
| 11 | fixed | The first test makes words.wav itself. Self-test not run | self-test with an empty HOME |
| 12 | done, to be seen on the Mac | The start-up window says "Waiting for the audio system (macOS may ask for the microphone)" at a build's first start; on macOS the engine is made 0.1 s later, from the message loop, so that window can come up first. Same order. With the start-up window switched off: as before | first start of the new build |

## Numbers (before -> after)
- 3000 readers of known files while the disk cache is emptied: 814 -> 4.6 ms together, worst 82.5 -> 0.8 ms.
- 8 tracks x 12 clips that follow the tempo, Polyphonic, the block after an edit. Cut 7 - 15 -> 1.2 - 2.9 ms, re-pitch 9 - 17 -> 2.8 - 3.7, move 9 - 16 -> 1.3 - 2.6.
- Jump: 60 - 108 -> 1.2 - 2.0 ms; the clips are silent 20 - 32 ms (their first sound; before: the whole block late). With stretch markers 235 - 383 -> 6 - 9 ms, silent 30 - 72 ms, in one set (own speed, server busy) up to 276 ms. Cut with markers 32 - 75 -> 6 - 7 ms.
- Now and then a slow block (up to 95 ms) remained in both versions, away from the edits; those looked at were time in the system (page faults).
- 24 tracks on one thread are too much for this server before and after (median 7 - 8 ms); nothing can be said from it.
- After jumps, re-pitch and cuts: stretched against plain 0.1 ms (Polyphonic), up to 1.1 ms (Soloist), as before; four doubles add up as before (3.99 of 4).
- Play against render: still sample for sample the same (speed 0.5 - 2.5, pitch, tempo, markers). Under heavy load one run differed (clips came in late); repeated: the same.
- Freeze, kick sounds / between: Compressor live -40.25 / -17.00 dB, frozen -40.25 / -17.00; Max Compressor -20.71 / -18.95, frozen the same. Without the hook -16.99 / -17.00.
- 90 s of random edits while playing, address sanitizer on the playback and file units, Polyphonic 1183 and Soloist 1323 edits: no fault. No thread sanitizer run.
