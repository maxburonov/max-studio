# Max A-Type

A four-band dynamic enhancer, fitted to the Plugin Lab measurements of a classic noise-reduction-style enhancer
(UAD A-Type Multiband Enhancer 11.8.0, VST3, latency 576 samples at 48 kHz). The data is on T9 in
`Plugin Lab/UAD_A-Type_Multiband_Enhancer`. It covers 81 settings: the default, and each parameter stepped through
its range with the others at default. Each setting has four renders: `levels` (1 kHz, -48..0 dBFS in 3 dB steps),
`sweep` (log 20 Hz-20 kHz at -12 dBFS), `attrel` (1 kHz, -30 -> -10 -> -30 dBFS) and `voice` (8 s of vocal).
The DSP is `maxdsp/AType.h`, the plug-in `src/MaxAType.h`, the tools `maxdsp/tools/atypefit` (+ `/tmp/claude-0/at/tools`
during the fit). Our own code; no other maker's code, names or artwork.

## What the measurements showed

- **Mix 0 nulls completely** (-inf dB on the voice): the dry path is the input, latency-compensated.
- **The output is the sum of four bands, nothing else.** The default's sweep equals the sum of the four band parts
  (each part = default minus the setting with that band's Gain at -Inf) within 0.006 linear at every frequency.
- **The band filters**, identified from each band part's phase (rms phase error after the fit):

| Band | Filter | rms phase error |
|---|---|---|
| Lo | 2nd-order low-pass at Xover Lo, Q 0.711 | 0.4 deg |
| Lo-Mid | 1st-order high-pass (~Xover Lo) x 1st-order low-pass (~Xover Mid) | 7.4 deg |
| Hi-Mid | 2nd-order high-pass at Xover Mid, Q 0.707 | 0.0 deg |
| Hi | 2nd-order high-pass near Xover Hi | 0.0 deg |

  Hi-Mid and Hi overlap, so at Amount 0 the highs sum to about +6 dB: measured +5.7 dB at 18 kHz.
- **Band Gain is a plain gain after the dynamics.** The -15 / -30 dB steps scale each band's part by 0.82 / 0.97 at
  every frequency, exactly 1 - 10^(g/20). So the detector comes before the gain.
- **Each band's dynamics come from its own level.** At low levels there is a boost of about 17.2 dB x Amount
  (measured +4.3 / +4.96 / +8.6 / +13.0 dB at Amount 25 / 29 / 50 / 75 %). Above a level that falls as Amount rises,
  the boost drops. With Ratio "Limit" it drops by more than 1 dB per dB at the top, so the output level falls:
  at the default and 1 kHz the output is -15.3 dBFS for -12 dBFS in, and -20.0 dBFS for 0 dBFS in.
- **Headroom moves only the detector level**, by 12 dB per 12 dBu step; the low-level gain is unchanged.
- **Time constants.** Attack is a few ms, release about 70 ms (from `attrel`). Atk Knee and Release scale them
  (fitted below).

## The model

wet = sum over the bands b of gain_b x G(level_b, Amount, mode) x F_b(x). The output is
((1 - Mix) x dry + Mix x wet) x Output. Here level_b is a rectifier followed by one capacitor (attack / release) on the
band signal (or on the SC-filtered band signal), in dB, plus Headroom - 16. G is a table: 5 Amount rows (0, 25, 50,
75, 100 %) x 31 band levels (-72..+18 dB, 3 dB apart), linear between the entries. A dB-domain pole on the gain
models the overshoot.

## Fit and null tests

Method: each of the 81 settings' 8 s vocal (the Lab's `voice.wav`) through our model at the same settings, against the
reference's render (latency 576 removed); residual energy under the reference render, and under the reference's own
effect (reference minus the dry vocal). All values: `docs/atype_null.csv` (also levels and sweep nulls). Tools:
`maxdsp/tools/atypefit/fit/` (feat -> bandid -> fit2 static tables -> opt_dyn time constants -> opt_modes -> report).

Over all 81 settings: voice null median -27.6 dB (worst -12.9 dB); the residual is a median -17.1 dB under the reference's
own effect. Mix 0 nulls completely (-inf).

| Parameter (settings) | voice null, median (worst) |
|---|---|
| Amount (5) | -20.8 dB (-12.9) |
| Atk_Knee (5) | -26.7 dB (-23.9) |
| Gain_Hi (5) | -27.6 dB (-27.6) |
| Gain_Hi_Mid (5) | -28.0 dB (-27.6) |
| Gain_Lo (5) | -28.5 dB (-27.6) |
| Gain_Lo_Mid (5) | -33.9 dB (-27.6) |
| Headroom (7) | -27.6 dB (-18.3) |
| Mix (5) | -34.0 dB (-27.6) |
| Mode (5) | -29.8 dB (-26.0) |
| Output (5) | -27.6 dB (-27.6) |
| Ratio (2) | -27.9 dB (-27.6) |
| Release (5) | -27.6 dB (-23.5) |
| SC_Filt (3) | -20.5 dB (-17.6) |
| SC_Link (2) | -27.6 dB (-27.6) |
| Xover_Hi (5) | -27.2 dB (-26.4) |
| Xover_Lo (5) | -27.2 dB (-26.1) |
| Xover_Mid (5) | -27.2 dB (-26.5) |
| default (1) | -27.6 dB (-27.6) |
| default_again (1) | -27.6 dB (-27.6) |

The fitted detector: attack 2.0 ms x e^(0.019 x Atk Knee), release 80 ms x e^(-0.082 x Release), a dB-domain pole on
the gain (5.4 ms down / 1.4 ms up). SC Filt Cut: a 2nd-order high-pass at 216 Hz in the detector; Tilt: 2.7 dB per
octave around 513 Hz. Crush and Gated work on the whole signal (their sweep is flat, +0.2 dB at every frequency):
one detector and one gain. Air: Lo and Lo-Mid off (measured -67 dB at 30 Hz), Hi-Mid and Hi +12 dB.

**Not measured (to measure next in Plugin Lab):** Expand, Air, Crush and Gated only at the default Amount (29 %) -
their other Amounts are scaled from it; SC Link Off only with a stereo-identical signal; Mix and Amount not crossed
with the other parameters; the harmonics (the Lab build used had no harmonic signals). The 105 presets use mostly
Amount ~100 % at a low Mix - the worst-measured Amount (see the table), diluted by the Mix there.
