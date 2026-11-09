# Audio to MIDI: what changed and how it was measured (2026-11-09)

Test material (made by `tools/a2m/synth.py`, 48 kHz, known notes): a piano-like part (chords on half notes +
a melody, 104 notes), a bass line (32), a sung-like line with vibrato and formants (16), a drum loop (kick / snare /
hi-hat, 100 hits, kick and hat often at the same moment). The app writes what it finds (`MAXSTUDIO_SHOT=atomeval`),
`tools/a2m/a2m_eval.py` scores it: a note counts when its pitch is exact and its start is within 50 ms; velocity = Pearson r with
the real velocities. These are synthetic sounds: real recordings will score lower; the numbers compare the old and the
new way on the same files.

| | before | after |
|---|---|---|
| Piano F1 (precision / recall) | 0.924 (0.866 / 0.990) | 0.972 (0.954 / 0.990) |
| Piano velocity r | 0.17 | 0.86 |
| Bass F1 / velocity r | 1.000 / 0.16 | 1.000 / 0.99 |
| Sung line F1 / velocity r | 1.000 / 0.52 | 1.000 / 0.49 |
| Drums F1 kick / snare / hat | 0.606 / 0.688 / 0.359 | 0.974 / 1.000 / 0.992 |

What changed:
- Drums: each instrument found in its own band (kick 30-120 Hz, snare body 150-400 + noise 1.5-5 kHz, hat > 7 kHz):
  a kick and a hat at the same moment are both kept (before: one note per hit, so most hats were lost).
- Velocity: from the level of the note's fundamental in the audio just after it starts (before: the model's
  activation, which follows the playing poorly).
- Piano / chords: a held note "struck again" by a louder note an octave, a twelfth or two octaves above is dropped
  (most of the extra notes were these).
- The windows and messages do not name the models.
