# Instinct — Plugin Lab run 2 (2026-11-13)

Material: Vocal 1 (trimmed), first 15 s (`voice.wav`), and Vocal 1–5 for `default`, `driven` and `driven_hard`.
Mode: "as the plugin has it". Every setting listens to the file once in a new instance (`learn/`), then renders.
Latency reported 10454 samples; measured lag by cross-correlation is 10480–10541 samples.

## Intensity is a macro (read from the plug-in's own parameters after each run)

| Intensity | Compress Amount | Saturate Drive | Excite Air | Width Mix | Delay Mix | Reverb Mix | Match Amount |
|---|---|---|---|---|---|---|---|
| 0 %   | 19 | 4  | 38 | 4  | 2  | 2  | 41  |
| 25 %  | 34 | 12 | 54 | 7  | 3  | 3  | 56  |
| 50 %  | 50 | 20 | 70 | 10 | 5  | 5  | 70  |
| 100 % | 77 | 38 | 90 | 17 | 8  | 8  | 94  |
| 150 % | 100| 59 | 90 | 25 | 10 | 10 | 100 |

The listening pass sets (Vocal 1): EQ Low Cut 136 Hz, Low Shelf 221 Hz, Bell 1 561 Hz, Bell 2 6842 Hz Q 3.0
(dynamic, range −3 dB), High Shelf 9410 Hz, Compress Release 116 ms, De-ess 23, Input −3.2 dB.
`default` and `default_again` learnt exactly the same values and rendered the same audio (deterministic).

## Measured on the renders (output vs input, method: `gen/py/lab2.py`)

Input: RMS −22.0 dBFS, peak −6.1, crest 15.9 dB, LRA (400 ms, p95−p10) 6.4 dB, mono.
Band change = Welch PSD of output minus input in octave bands (dB).

| run | RMS | peak | crest | LRA | S/M dB | 63 | 125 | 250 | 500 | 1k | 2k | 4k | 8k | 12k | 16k |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Intensity 0 %   | −18.3 | −3.9 | 14.4 | 6.4 | −31.3 | −28.6 | 6.1 | 3.3 | 1.6 | 2.7 | 4.0 | 4.8 | 4.6 | 5.8 | 6.1 |
| Intensity 25 %  | −16.8 | −2.2 | 14.7 | 6.6 | −24.7 | −25.9 | 7.6 | 4.7 | 2.8 | 4.3 | 5.9 | 7.2 | 7.3 | 8.6 | 9.0 |
| Intensity 50 %  | −16.2 | −1.3 | 15.0 | 6.3 | −21.1 | −23.9 | 8.3 | 5.3 | 3.2 | 5.0 | 7.0 | 8.8 | 9.1 | 10.6 | 11.0 |
| Intensity 100 % | −16.2 | −1.2 | 14.9 | 6.2 | −17.6 | −21.5 | 8.3 | 5.2 | 2.8 | 5.2 | 7.8 | 10.5 | 10.8 | 12.7 | 13.2 |
| Intensity 150 % | −16.1 | −1.0 | 15.1 | 5.9 | −15.2 | −19.3 | 8.4 | 5.2 | 2.6 | 4.9 | 8.0 | 11.6 | 11.9 | 14.2 | 14.9 |
| Match 0         | −16.0 | −1.4 | 14.5 | 6.4 | −20.9 | −24.0 | 8.7 | 5.9 | 4.1 | 3.3 | 4.2 | 6.1 | 6.5 | 8.0 | 8.6 |
| Match 25        | −16.0 | −1.5 | 14.5 | 6.4 | −21.0 | −23.9 | 8.6 | 5.7 | 3.8 | 3.9 | 5.2 | 7.1 | 7.5 | 9.0 | 9.5 |
| Match 50        | −16.1 | −1.6 | 14.5 | 6.5 | −21.0 | −23.9 | 8.4 | 5.5 | 3.5 | 4.5 | 6.3 | 8.1 | 8.5 | 10.0 | 10.4 |
| Match 75        | −16.2 | −1.2 | 15.1 | 6.3 | −21.1 | −23.9 | 8.2 | 5.2 | 3.1 | 5.1 | 7.2 | 9.0 | 9.3 | 10.7 | 11.2 |
| Match 100       | −16.3 | −1.2 | 15.1 | 6.2 | −21.2 | −23.8 | 8.0 | 4.9 | 2.7 | 5.7 | 8.1 | 9.8 | 10.0 | 11.4 | 11.8 |
| default (50/70) | −16.2 | −1.3 | 15.0 | 6.3 | −21.1 | −23.9 | 8.3 | 5.3 | 3.2 | 5.0 | 7.0 | 8.8 | 9.1 | 10.6 | 11.0 |
| driven          | −16.3 | −2.0 | 14.4 | 5.4 | −21.1 | −21.1 | 8.3 | 5.3 | 2.8 | 4.8 | 6.9 | 8.8 | 9.9 | 11.5 | 12.1 |
| driven hard     | −23.0 | −8.6 | 14.4 | 4.5 | −19.8 | −26.0 | 1.6 | −1.4 | −4.0 | −1.8 | 0.3 | 2.3 | 3.4 | 5.2 | 5.8 |

## What this tells us for Max Voice
- Output is about 6 dB louder than the input at every Intensity ≥ 25 %, while crest factor stays 14.4–15.1 dB:
  the level gain is mostly static gain, the compression is gentle (crest drops ≤ 1.5 dB, LRA ≤ 0.5 dB, except `driven`).
- Match Amount 0 → 100 moves energy from 250–500 Hz (−1.0/−1.4 dB) to 1–16 kHz (+2.4…+3.9 dB); lows almost unchanged.
- Intensity mainly raises the top (8–16 kHz +7…+9 dB from 0 % to 150 %) and the width (side −31 → −15 dB under mid).
- The low cut is steep: 63 Hz band −19…−29 dB.
- Next: per-module renders (run 1, `learnModules` / `learnSignals`) to separate EQ, compressor curve, saturation harmonics,
  de-ess and air; then our modules are fitted and null-tested against them.
