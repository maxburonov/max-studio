# What the Virus sound designers actually use - and what Max Synth lacks (study, 2026-11-24)

Source: all 41 SYX banks of the user's Osirus/OsTIrus install folder + 5 Virus TI banks = 5640 patches (pages A + B of each single dump).
Parameter map: the public emulator project's parameter table. Statistics only - no patch is copied. Method: `virus_features.py`.
Not measured: the sound itself (no render here). "punch" and "analog boost" shares may include patches left at a non-zero default.

## Gap list (Virus feature -> share of patches using it -> Max Synth today)

| Virus feature | used in | Max Synth 0.1.91 |
|---|---|---|
| 2nd oscillator, detuned | 90 % / 79 % | yes |
| sub oscillator | 48 % | yes |
| unison + full pan spread | 50 % / 46 % | yes (up to 8) |
| filter env amount, key follow | 79 % / 56 % | yes |
| velocity -> filter env / amp | 42 % / 40 % | by matrix only (not set in most presets) |
| delay / reverb, chorus | 77 % / 47 % | yes |
| **two filters with routing (serial 4 / serial 6 / parallel / split)** | 43 % not plain serial-4; 32 % use a different 2nd filter mode | **no - one filter** |
| **saturation stage between the filters (curves)** | 42 % | **partly - one tanh drive, no curves** |
| **punch (attack transient shaper)** | up to 53 % | **no** |
| **analog boost (low-end shelf with tuning)** | up to 52 % | **no** (only a tilt) |
| **FM osc1 -> osc2, sync, ring mod** | 31 % / 29 % / 14 % | **no** |
| **3rd oscillator** | 28 % | **no** |
| pulse width + PWM by LFO | 24 % / 28 % | **no** (wavetable morph only) |
| noise colour | noise in 22 % | **no** (white only) |
| 3rd LFO | 24 % | **no** (two) |
| phaser, distortion types, 3-band EQ | 19 % / 18 % / 11-15 % | **no** (one drive, tilt) |
| band-stop filter mode | 4-8 % | **no** |

## Raw output

```
patches 5640 from 46 banks

-- oscillators
osc2 audible (balance > -60)        90.0%
osc2 detuned (>0)                   78.5%   when used: median 47 [32..70]
osc3 on                             27.9%   when used: median 64 [55..65]
sub osc                             47.8%   when used: median 84 [61..127]
noise                               21.6%   when used: median 51 [30..90]
ring mod                            13.8%   when used: median 103 [63..127]
FM amount                           30.5%   when used: median 63 [32..105]
osc sync                            28.7%
osc1 = spectral wave (shape<10)     28.3%
osc1 = saw (shape 54..74)           35.1%
osc1 = pulse (shape>117)            23.9%   when used: median 31 [0..66]
unison on                           49.8%   when used: median 53 [48..74]
unison pan spread                   45.7%   when used: median 127 [93..127]
punch                               52.6%   when used: median 64 [64..82]

-- filters
filter saturation / curve on        42.3%
   curve values {0: 3253, 1: 389, 2: 372, 4: 297, 3: 296, 5: 203, 6: 197, 13: 161}
   routing (0 ser4 1 ser6 2 par4 3 split) {0: 3192, 1: 1154, 3: 458, 2: 831, 43: 1, 58: 1, 127: 1, 5: 1, 8: 1}
   filter1 mode (0 LP 1 HP 2 BP 3 BS ..) {0: 4484, 6: 42, 7: 62, 4: 80, 5: 43, 2: 405, 1: 276, 3: 246, 127: 1, 111: 1}
   filter2 mode {2: 514, 0: 4138, 1: 548, 3: 430, 26: 1, 127: 1, 111: 1, 17: 1, 8: 1, 12: 1, 13: 1, 27: 3}
filter2 differs from filter1 mode   32.3%
filter balance not centre           35.8%   when used: median 28 [0..78]
resonance > 64                      16.5%
key follow on (!=64)                55.7%   when used: median 91 [76..103]
filter env amount > 0               78.9%   when used: median 72 [50..99]

-- modulation
LFO1 -> osc pitch                   37.5%
LFO1 -> pulse width                 27.6%
LFO2 -> cutoff                      30.1%
LFO2 -> pan                         19.3%
LFO3 used                           23.7%   when used: median 44 [30..67]
matrix slot 1                       53.8%
matrix slot 2                       46.6%
matrix slot 3                       29.8%
matrix slot 4                       11.5%
matrix slot 5                       16.3%
matrix slot 6                        9.0%
   matrix sources {3: 4274, 2: 754, 24: 685, 22: 276, 23: 211, 21: 207, 26: 191, 20: 177}
   matrix dests   {24: 1975, 58: 779, 45: 331, 25: 253, 14: 215, 38: 175, 26: 171, 22: 169, 9: 157, 34: 156}
velocity -> amp                     39.7%   when used: median 88 [78..98]
velocity -> filter env              42.3%   when used: median 106 [94..116]

-- output / effects
analog boost (bass intensity)       51.7%   when used: median 40 [40..79]
distortion                          17.8%   when used: median 35 [0..66]
   distortion curves {0: 4634, 1: 185, 7: 135, 2: 112, 5: 108, 4: 90, 3: 72, 9: 62}
chorus                              46.8%   when used: median 55 [33..68]
phaser                              18.6%   when used: median 48 [20..68]
delay / reverb send                 76.5%   when used: median 51 [37..67]
   delay/reverb mode {1: 3515, 2: 786, 5: 240, 3: 196, 0: 149, 10: 80, 18: 74, 4: 74}
EQ low gain moved                   11.3%   when used: median 71 [49..83]
EQ mid gain moved                   15.2%   when used: median 83 [70..94]
EQ high gain moved                  13.1%   when used: median 88 [74..108]
mono / legato key mode              14.8%
portamento                          19.9%   when used: median 21 [8..32]
```
