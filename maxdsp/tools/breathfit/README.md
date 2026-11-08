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
