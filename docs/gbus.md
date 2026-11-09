# Max G-Bus — the model and its measurements

Reference: a console-style bus compressor plug-in, measured in Plugin Lab (T9 `Plugin Lab/UAD_SSL_G_Bus_Compressor_Legacy`,
57 settings: every knob across its range - Thresh, Make Up, Attack (6 steps), Release (4 steps + AUTO), Ratio (3), FadeRate, Fade;
plus the threshold sweep at ratio 4). Signals: `_signals/` levels (1 kHz, 0.4 s steps -51..-3 dBFS rms), attrel (+20 dB step for 1 s),
sweep, voice (8 s vocal). Latency of the reference: 576 samples (removed before every comparison).

Code: `maxdsp/include/maxdsp/GBus.h`, `maxdsp/src/GBus.cpp`; fit tools `maxdsp/tools/gbusfit/` (gbusraw.cpp runs the model on raw
float stereo; `opt.py` / `pipeline*.py` the staged Nelder-Mead fits; `voicenull.py` the null test; `fit_final.npy` the result).
Tests: `maxdsp/tests/test_gbus.cpp` (Catch2).

## What the measurements showed (and the model therefore does)
- No colour of its own: below the threshold the output equals the input times the make-up (harmonics at -145 dB, the test tone's floor).
- Make Up is exactly its dB value. The threshold knob moves the curve 1:1.
- Each ratio has its own curve, and the curves pivot: at the threshold knob 0, 2:1 starts about 15 dB lower than 10:1, all three
  meet near the top. The slope keeps rising with the reduction (2:1 reaches ~0.8 dB/dB at 30 dB over). The model keeps a slope
  table per ratio (nodes every 6 dB from -6 to 36 dB over).
- The detector smooths the level in dB (a log rectifier): this is why a slower attack lowers the steady reduction on a tone
  (0.1 ms: 11.2 dB, 30 ms: 4.6 dB at threshold -15, ratio 2) and why the release is close to linear in dB.
  The fitted attack times come out close to the knob labels: 0.22 / 0.44 / 1.12 / 2.88 / 8.94 / 22.8 ms.
  Fixed releases (time constants in dB): 36 / 50 / 85 / 134 ms for 0.1 / 0.3 / 0.6 / 1.2 s.
- AUTO: a fast capacitor (39 ms) and a slow one (7 s) that follows it (26 ms charge), the larger of the two (the slow one
  2.1 dB lower) sets the level - the reduction keeps growing a little on a held tone and recovers fast first, then slowly.
- Harmonics come only from the gain following the detector ripple; a 1 % rectifier asymmetry gives the measured H2.
- Auto fade: linear in dB from 0 to -80 dB over FadeRate (measured 3.25 dB/s at 24.8 s; model 3.23 dB/s).

## Null test (the same vocal through both, ours subtracted from the reference's render)
Method: residual = level(reference - ours) - level(reference), left channel, whole 8 s vocal, latency removed, fitted
constants as in `GBus::fitted()`. Median -27.7 dB; worst -6.4 dB (Fade Out, see the notes), worst real setting -19.8 dB.

| Setting | Voice null (dB under the reference render) | Average GR on the vocal (dB) |
|---|---|---|
| `Attack_-_10.00_ms` | -22.5 | 1.4 |
| `Attack_-_30.00_ms` | -22.5 | 0.9 |
| `Attack_-__0.10_ms` | -32.3 | 2.8 |
| `Attack_-__0.30_ms` | -31.2 | 2.6 |
| `Attack_-__1.00_ms` | -27.7 | 2.3 |
| `Attack_-__3.00_ms` | -24.5 | 1.9 |
| `FadeRate_-_1.0_s` | -27.7 | 2.3 |
| `FadeRate_-_10.0_s` | -27.7 | 2.3 |
| `FadeRate_-_3.7_s` | -27.7 | 2.3 |
| `FadeRate_-_31.7_s` | -27.7 | 2.3 |
| `FadeRate_-_60.0_s` | -27.7 | 2.3 |
| `Fade_-_In` | -27.7 | 2.3 |
| `Fade_-_Out` | -6.4 | 14.5 |
| `Make_Up_-_0.0_dB` | -28.3 | 2.3 |
| `Make_Up_-__11.2_dB` | -29.3 | 2.2 |
| `Make_Up_-__15.0_dB` | -28.3 | 2.3 |
| `Make_Up_-___3.8_dB` | -27.3 | 2.3 |
| `Make_Up_-___7.5_dB` | -28.3 | 2.3 |
| `Ratio_-_101` | -37.0 | 0.0 |
| `Ratio_-_21` | -27.7 | 2.3 |
| `Ratio_-_41` | -29.8 | 0.3 |
| `Release_-_AUTO` | -27.7 | 2.3 |
| `Release_-__0.10_s` | -28.8 | 2.1 |
| `Release_-__0.30_s` | -28.8 | 2.2 |
| `Release_-__0.60_s` | -28.1 | 2.4 |
| `Release_-__1.20_s` | -27.3 | 2.5 |
| `Thresh_-_-15.0_dB` | -26.4 | 9.0 |
| `Thresh_-_0.0_dB` | -27.7 | 2.3 |
| `Thresh_-__-7.5_dB` | -28.1 | 5.3 |
| `Thresh_-__15.0_dB` | -37.0 | 0.0 |
| `Thresh_-___7.5_dB` | -32.1 | 0.4 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-_-12.9_dB` | -25.9 | 7.9 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-_-14.3_dB` | -25.2 | 8.9 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-_-14.6_dB` | -25.0 | 9.1 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-_-14.9_dB` | -24.9 | 9.3 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-_-15.0_dB` | -24.7 | 9.3 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-__-3.9_dB` | -26.9 | 2.2 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-__-6.9_dB` | -29.0 | 3.9 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_Thresh_-__-9.9_dB` | -27.7 | 5.9 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_default` | -31.7 | 0.4 |
| `[ratio=4_attack=1_release=Auto_makeup=0]_default_again` | -31.7 | 0.4 |
| `[threshold=-15_makeup=0]_Attack_-_10.00_ms` | -23.5 | 6.7 |
| `[threshold=-15_makeup=0]_Attack_-_30.00_ms` | -21.8 | 5.1 |
| `[threshold=-15_makeup=0]_Attack_-__0.10_ms` | -25.7 | 10.0 |
| `[threshold=-15_makeup=0]_Attack_-__0.30_ms` | -26.4 | 9.6 |
| `[threshold=-15_makeup=0]_Attack_-__1.00_ms` | -26.3 | 9.0 |
| `[threshold=-15_makeup=0]_Attack_-__3.00_ms` | -25.1 | 8.1 |
| `[threshold=-15_makeup=0]_Ratio_-_101` | -19.9 | 7.8 |
| `[threshold=-15_makeup=0]_Ratio_-_21` | -26.3 | 9.0 |
| `[threshold=-15_makeup=0]_Ratio_-_41` | -22.9 | 8.6 |
| `[threshold=-15_makeup=0]_Release_-_AUTO` | -26.3 | 9.0 |
| `[threshold=-15_makeup=0]_Release_-__0.10_s` | -28.7 | 8.4 |
| `[threshold=-15_makeup=0]_Release_-__0.30_s` | -29.5 | 8.7 |
| `[threshold=-15_makeup=0]_Release_-__0.60_s` | -29.3 | 9.1 |
| `[threshold=-15_makeup=0]_Release_-__1.20_s` | -28.3 | 9.4 |
| `[threshold=-15_makeup=0]_default` | -26.3 | 9.0 |
| `[threshold=-15_makeup=0]_default_again` | -26.3 | 9.0 |
| `default` | -27.7 | 2.3 |
| `default_again` | -27.7 | 2.3 |

Notes:
- `Fade_-_Out`: Plugin Lab's render started about 1 s after the fade had begun (its first level step is already 3.9 dB down),
  so this null measures that offset, not the fade; the fade's rate itself matches (above).
- Weakest settings: 10:1 at threshold -15 (-19.8 dB) and the 30 ms attack (-21.8 dB).
- FadeRate settings with Fade = In have no effect on the sound (as measured: identical renders).

## Harmonics, reference vs ours (levels.wav steps)
```
H2 H3 H4 H5 (dB re fundamental), 1 kHz at -21 / -12 / -3 dBFS rms, threshold -15, make-up 0
Attack_-__0.10_ms  ref   -59  -62  -68  -69 |  -57  -59  -66  -66 |  -55  -57  -64  -64
                   ours  -60  -62  -68  -70 |  -58  -60  -66  -68 |  -57  -59  -65  -67
Attack_-__1.00_ms  ref   -72  -63  -84  -72 |  -71  -60  -83  -70 |  -69  -58  -82  -68
                   ours  -69  -62  -78  -72 |  -68  -61  -77  -70 |  -66  -59  -75  -69
Attack_-__3.00_ms  ref   -80  -65  -96  -78 |  -77  -62  -97  -76 |  -76  -60  -96  -75
                   ours  -84  -68 -103  -88 |  -83  -66 -101  -86 |  -82  -65 -100  -85
Attack_-_10.00_ms  ref   -88  -69 -113  -91 |  -86  -66 -129  -94 |  -85  -64 -135 -106
                   ours  -85  -66  -94  -77 |  -83  -64  -92  -75 |  -82  -63  -92  -74
Attack_-_30.00_ms  ref   -95  -74 -139 -106 |  -94  -71 -124  -95 |  -93  -69 -121  -91
                   ours  -93  -70 -103  -80 |  -91  -68 -101  -78 |  -89  -66 -100  -76
Ratio_-_41         ref   -66  -62  -76  -70 |  -65  -59  -75  -67 |  -63  -57  -74  -65
                   ours  -67  -60  -76  -69 |  -66  -59  -75  -68 |  -65  -58  -74  -68
Ratio_-_101        ref   -61  -64  -69  -71 |  -58  -58  -67  -65 |  -57  -55  -66  -63
                   ours  -64  -57  -73  -67 |  -64  -57  -73  -67 |  -64  -57  -73  -66
Release_-__0.10_s  ref   -72  -61  -84  -70 |  -68  -56  -86  -67 |  -68  -53  -83  -66
                   ours  -69  -62  -78  -71 |  -68  -60  -77  -70 |  -66  -59  -75  -68
```
H2 and H3 agree within about 1-4 dB; at the slow attacks (10 / 30 ms) our H4 / H5 are higher than the reference's
(about -75..-100 dB against -91..-135 dB).

## Open
- 10:1 above 36 dB over the threshold was not measured (nominal 0.9 used).
- A Plugin Lab run with more threshold steps at 2:1 and 10:1, and a fade-out render that starts with the render, would let the
  weakest settings be fitted closer.
