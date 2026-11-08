# breathfit - Max Breath against the user's own ears

- `events.json`: 479 stretches from 7 of the user's vocals ("test for breath" on the T9 drive): 354 the plug-in cut
  (kind `cut`) and 125 quiet stretches right before a sung phrase it left alone (kind `left`), times in seconds.
- `labels_v1.txt`: the user's marks from the Breath Review page (2026-11-08, 157 of them): `id label [b0 b1]` -
  label breath / not / mixed (breath + part of a word) / unsure; b0 b1 = the real breath, dragged on the wave.
- `score.py <breathrun binary>`: runs the core on each vocal (scratchpad harness `breathrun in.wav - under reduce sens gains.txt`)
  and counts: breaths cut by 6 dB or more, breath starts cut (first 60 ms of the marked breath), non-breaths left
  alone, words spared (the part of a `mixed` stretch outside the marked breath).

Measured 2026-11-08 (default settings, 30 / 12 / 0.5):

| core | breaths cut | starts cut | non-breaths left | words spared |
|---|---|---|---|---|
| before | 93/106 | 39/63 | 20/36 | 5/6 |
| dull runs rejected + 80 ms pre-roll | 87/106 | 46/63 | 30/36 | 6/6 |

The 6 breaths given up are all 40-56 dB under the singing (dull, humming: the same as the after-note tails that were
the false cuts).
| + pre-roll stops at any pitched frame within 30 dB of the singing (a note's tail), pre-roll ~35 ms (look-ahead bound) | 83/106 | 42/63 | 31/36 | 6/6 |

Independent test (2026-11-08, own harness and scoring): the brightness rule fixed 12 of the 16 cut non-breaths and
gave up 8 quiet dull breaths (43-48 dB under the singing, mostly GULZOR VC TOZA) - brightness alone does not tell
those from after-note hum; no new cuts near the singing; the pre-roll is ~35 ms, not 80 (the look-ahead bounds it)
and touched the last 10-20 ms of the note before - now stopped at pitched frames.

