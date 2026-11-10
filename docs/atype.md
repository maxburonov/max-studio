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

Over all 81 settings (look-ahead 4.405 ms, fitted; 2026-11-11): voice null median -26.9 dB (worst -14.4 dB, Amount
100 %); the residual is a median -16.3 dB under the reference's own effect. Mix 0 nulls completely (-inf).
Before the look-ahead: median -27.6 dB, worst -12.9 dB. The look-ahead takes the overs on loud onsets away (287) and
lifts the hard settings (Amount 100 %: -12.9 -> -14.4 dB, 75 %: -15.4 -> -17.1 dB) for 0.7 dB at the default.

| Parameter (settings) | voice null, median (worst) |
|---|---|
| Amount (5) | -22.1 dB (-14.4) |
| Atk_Knee (5) | -25.3 dB (-24.7) |
| Gain_Hi (5) | -26.9 dB (-26.9) |
| Gain_Hi_Mid (5) | -27.3 dB (-26.9) |
| Gain_Lo (5) | -27.7 dB (-26.9) |
| Gain_Lo_Mid (5) | -32.3 dB (-26.9) |
| Headroom (7) | -26.9 dB (-19.7) |
| Mix (5) | -33.2 dB (-26.9) |
| Mode (5) | -28.9 dB (-26.3) |
| Output (5) | -26.9 dB (-26.9) |
| Ratio (2) | -27.1 dB (-26.9) |
| Release (5) | -26.9 dB (-22.9) |
| SC_Filt (3) | -21.4 dB (-18.0) |
| SC_Link (2) | -26.9 dB (-26.9) |
| Xover_Hi (5) | -26.5 dB (-25.8) |
| Xover_Lo (5) | -26.4 dB (-25.7) |
| Xover_Mid (5) | -26.4 dB (-25.6) |
| default (1) | -26.9 dB (-26.9) |
| default_again (1) | -26.9 dB (-26.9) |

**Safe tables (287, 2026-11-11).** The fit left the table cells no Lab signal reached free, and some came out absurd:
Air at band levels -6..+3 dB +98..+391 dB, Gated / Crush below -45 dB down to -16468 dB. A hot vocal, or SC Filt Tilt
(+8 dB on the detector's highs), took the detector there and the output blew up - "Vocal Air" (Air, Amount 74 %, Tilt)
gave +265 dBFS on the Lab vocal: the clipping, harsh burst in the user's clip. Now (`tools/atypefit/safe/sanitize.py`):
a cell is kept where the Lab signals reached it (> 40 ms, in a band the mode uses; `visited.py`) and it is not an
outlier against its neighbours; the others are filled - linear between kept cells, the lowest kept gain held below,
above the highest the last slope held within -1..0 dB per dB. For the modes measured at the default Amount only
(Expand, Air, Crush, Gated) the boost from -12 dB band level up is held at the measured one at higher Amounts. Every
cell -90..+24 dB, and the plug-in clamps the gain to that range and restarts silently if its state ever goes
non-finite. The nulls did not change (each setting within 0.1 dB; Gated's levels null +101.8 -> -26.1 dB). All 105
presets with the Lab vocal at +0 / +6 / +12 dB (`presets.py`): the largest rise over the input was +321 dB, now +30 dB
("Rarified Air BGV": Amount 0, Air, Output +14 dB - its own settings); "Vocal Air" -7.8 dBFS in -> -4.4 dBFS out.

The fitted detector: attack 2.0 ms x e^(0.019 x Atk Knee), release 80 ms x e^(-0.082 x Release), a dB-domain pole on
the gain (5.4 ms down / 1.4 ms up). SC Filt Cut: a 2nd-order high-pass at 216 Hz in the detector; Tilt: 2.7 dB per
octave around 513 Hz. Crush and Gated work on the whole signal (their sweep is flat, +0.2 dB at every frequency):
one detector and one gain. Air: Lo and Lo-Mid off (measured -67 dB at 30 Hz), Hi-Mid and Hi +12 dB.

**Not measured (to measure next in Plugin Lab):** Expand, Air, Crush and Gated only at the default Amount (29 %) -
their other Amounts are scaled from it; SC Link Off only with a stereo-identical signal; Mix and Amount not crossed
with the other parameters; the harmonics (the Lab build used had no harmonic signals). The 105 presets use mostly
Amount ~100 % at a low Mix - the worst-measured Amount (see the table), diluted by the Mix there.
