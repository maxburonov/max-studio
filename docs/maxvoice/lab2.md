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

# Run 1 (test signals, same default chain) — `gen/py/lab1.py`

Test signals are not learnt (only the vocals are), so they show the default, un-learnt chain.
Output shifted by 10480 samples (measured lag). Raw numbers: `scratchpad/lab2/lab1.txt` (copied below in short).

## Frequency response (sweep, 1/6 oct, dB re 1 kHz)
| level | 30 | 50 | 80 | 100 | 150 | 200 | 500 | 1k | 2k | 3k | 5k | 7k | 10k | 12k | 15k | 18k | gain @1k |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| −18 dBFS | −82 | −51 | −19.3 | −6.8 | −0.2 | −0.9 | −0.1 | 0 | −1.0 | −1.4 | −1.4 | −2.9 | −4.1 | −1.6 | +1.2 | +2.3 | +11.8 |
| −6 dBFS  | −75 | −40 | −8.6 | +1.7 | +1.5 | +0.2 | 0 | 0 | −0.4 | −0.5 | −0.7 | −2.2 | −2.3 | −0.4 | +1.8 | +2.5 | +1.1 |
- Low cut: very steep (≈ −32 dB between 80 and 50 Hz at −18 dBFS), corner near 100 Hz.
- 7–10 kHz dip (−2…−4 dB) that gets smaller at higher level, then a lift above 15 kHz (+2.3…+2.5 dB).
- The response depends on level (dynamic bands + the leveller), so −30 dBFS (gated/expanded lows) and −18 differ.
- `sweep.wav` (−12 dBFS) came back identical to the input (0.0 dB everywhere): suspect that pass ran before the
  plug-in had settled; to be re-run before it is used.

## Static curve (steady tone, fundamental)
| in dBFS | −48 | −42 | −36 | −30 | −24 | −18 | −12 | −6 | 0 |
|---|---|---|---|---|---|---|---|---|---|
| 1 kHz out | −27.8 | −20.6 | −18.3 | −12.1 | −8.1 | −5.9 | −5.2 | −4.8 | −4.3 |
| 100 Hz out | −39.3 | −33.3 | −27.4 | −25.3 | −19.2 | −13.2 | −7.3 | −3.7 | −2.3 |
- On a steady 1 kHz tone the chain acts as a leveller: +20 dB at −48, about 0.1 dB out per 1 dB in above −18 dBFS.
  On vocals the crest factor barely moves (run 2), so this leveller is slow; it is not a fast peak compressor.
- 100 Hz gets about 11 dB less make-up than 1 kHz at low level (low shelf / cut region).
- `driven` / `driven_hard` (thresholds pulled down) move the knee down by ≈ 12 / 24 dB.

## Harmonics (1 kHz tone, dB re fundamental)
| in dBFS | −48 | −30 | −18 | −6 | 0 |
|---|---|---|---|---|---|
| H2 | −50.5 | −43.9 | −36.6 | −35.0 | −34.2 |
| H3 | −76.7 | −70.2 | −59.2 | −54.6 | −53.8 |
- The saturation is mostly 2nd harmonic (even, asymmetric curve), H3 about 20 dB under H2.
- `driven_hard` at 100 Hz turns it odd (H3 −42.5 > H2 −48.1): a different (symmetric) stage clips when pushed.

## Time constants (1 kHz, 2 ms RMS)
- `attrel_10db`: after the +10 dB step the gain stays at +13.9 (no visible attack within the step); when the level
  drops back, the gain recovers from +15.1 to +22.8 dB with a 63 % time of ≈ 142 ms. (`driven`: ≈ 96 ms.)
- `attrel` (+20 dB): the gain falls within the first 2 ms window (fast peak stage) and recovers in two parts.

## Max Voice DSP plan from these numbers
1. Input trim + **slow leveller** (gain riding, release ≈ 100–150 ms, wide range, about +20 dB up at −48 dBFS) followed by a
   gentle **compressor** (Amount macro 19–100) and a **fast peak stage**.
2. **Low cut**: steep high-pass (8th order class) with the corner learnt from the voice (136 Hz on Vocal 1).
3. **Match EQ**: low shelf / 2 bells / high shelf + 4 dynamic bands, corners learnt, Match Amount scales the curve
   (0 → 100 moves −1 dB at 250–500 Hz and +2.4…+3.9 dB at 1–16 kHz on Vocal 1).
4. **Tame**: dynamic bell around 6.8 kHz (Q 3, range −3 dB) and de-ess; this is the 7–10 kHz dip that shrinks with level.
5. **Color**: asymmetric (H2-first) saturator, H2 −50 → −34 dB re fundamental across level; a second, symmetric clip
   stage only when driven hard.
6. **Air & Width**: shelf lift above ~12–15 kHz (+2.5 dB at default), width by side gain (S/M −31 → −15 dB over Intensity).
7. **Intensity** macro: the measured table above, interpolated.
Every block will be null-tested against the renders here (same signals, matching settings).

## Engines (user, 2026-11-13 14:07: "DSP qurishda VMR dan o'rganganlaringni qo'llashing mumkin")
Max Voice builds its blocks on the Max Virtual Mix Rack engines already in `maxdsp/` (our own code, fitted and null-tested):
- Low cut / EQ / dynamic bands: `RackFilters`, `RackEq` (parallel sections + measured gain-control bands), `RackCut`.
- Color: `RackCurve` (static curve + measured FIR per setting, blend between measured settings, 25 ms crossfade).
- Leveller / compressor / peak stage / gate: `CompModel`, `GateModel` with `rackdyn::params`.
- The fit tools in `maxdsp/tools` and the Catch2 null-test pattern of `test_rackmodule.cpp`.
Each block is fitted to the Instinct measurements above, not copied from it; Max Comp / Glow / Breath / EQ stay outside.

# Max Voice DSP, stage 1 (2026-11-13) — `maxdsp/include/maxdsp/MaxVoice.h`
input → tone FIR (measured, 4096 taps) → dynamics (`CompModel`, null-test fitted after the FIR) → output; Intensity macro table.
Null under the reference render (default chain, Lab run 1): levels **−20.0 dB**, sweep −18 dBFS **−16.1 dB**, attrel **−8.1 dB**;
level steps rms error **0.85 dB**. Vocal (the reference learns per voice; Match EQ / Color / Air / Width / FX not built yet):
**−5.6 dB** (−7.6 dB level-matched); with nothing of ours +2.3 dB. Tests: `tests/test_maxvoice.cpp` (4 cases, 21 checks, pass).
Not measured yet: Compress Amount steps (Intensity scales the slope above threshold for now); the −12 dBFS sweep (re-run).

# Max Voice DSP, stage 2 (2026-11-13) — Match EQ (`VoiceMatchEq`)
- What the reference does, measured: on Vocal 1, Match 0 → 100 is −2…−4 dB at 100–800 Hz and +0.6…+1.1 dB at 1.6–12 kHz.
  Its learnt band frequencies differ per voice (low shelf 221–316 Hz, bell 1 320–1362 Hz, high shelf 7–9.7 kHz); the band
  gains are not exposed (all read 0.0 dB), so the curve was derived from the renders: implied full match per voice =
  (render change − Vocal 1's Match-0 change) / 0.7, target = voice + implied match (`tools/maxvoice/matchan.py`).
- The implied targets of the 5 vocals agree only partly (spread 4.2 dB vs 4.9 dB of the voices): one fixed target explains
  part of it. Three bands at the reference's own learnt frequencies fit each voice's implied curve to 0.75–2.7 dB rms.
- Ours: learn the voice's long-term spectrum (frames above −50 dBFS), target = the mean implied target (1/3-octave
  smoothed, `kTarget`), low shelf 300 Hz, bell at the strongest excess in 250–1600 Hz (Q 0.9), high shelf 9.4 kHz,
  gain = scale × mean(target − voice) over ±½ octave (scales 0.58 / 0.48 / 1.07 fitted), ±9 dB, × Match Amount.
- Result on the 5 vocals (in-sample): our curve vs the reference's implied curve **2.66 dB rms** (doing nothing 3.08 dB).
  Leave-one-out with the same idea was 2.83 dB. This is a start, not a 1:1 copy: 5 voices are too few to learn the rule.
- Needed: a Lab run with many more vocals (10–20 different voices), learns on, default settings — each voice adds one
  implied curve. Tests: 3 new cases (learning finds and cuts a resonance; 0 % / unlearnt is exact; needs voice).
