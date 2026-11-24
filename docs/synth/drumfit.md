# Drum kits against the user's own one-shots (0.1.97, 2026-11-25)

Reference: the user's "MAX TOP" drum one-shots (kicks, hats, claps, snares, an Enigma kit) - measured with `maxdsp/tools/synth/drumfit.py`, not stored.
Ours: the first hit of a `synthdemo` render at C3, same tool. Columns: time to the level peak, time from the peak to -10 / -20 / -40 dB, strongest low
partial, spectral centroid, body pitch by zero crossings in 0-8 / 8-20 / 20-50 / 50-100 / 100-200 ms, band energy (20-60, 60-120, 120-300, 300-1k, 1-4k, 4-8k, 8-12k, 12k+).
Open: claps are one burst (the references have several), the slap kick's gated tail, the 0-8 ms beater is softer than the references'.

## References
```
bands: 20-60 | 60-120 | 120-300 | 300-1k | 1-4k | 4-8k | 8-12k | 12k+   (dB re total, first 0.4 s)
BD SLAP MAX.wav                    len   524 ms  peak@59.9 ms  -10/-20/-40 dB after  126/ 149/ 176 ms  f0    49 Hz  centroid     49  side/mid -120.0
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 562 167 67 50 50   bands: -0 -22 -22 -44 -62 -81 -92 -103
BD.wav                             len   472 ms  peak@112.2 ms  -10/-20/-40 dB after   18/  42/  56 ms  f0    43 Hz  centroid     44  side/mid -48.1
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 1125 208 117 50 35   bands: -0 -14 -25 -51 -76 -81 -88 -88
CLAP MAX.wav                       len  1091 ms  peak@30.4 ms  -10/-20/-40 dB after   47/  60/ 137 ms  f0   138 Hz  centroid   3017  side/mid  -8.7
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 1188 1292 1267 920 680   bands: -75 -20 -17 -8 -3 -7 -13 -20
KDHEV1 Clap - 032.wav              len   500 ms  peak@ 3.0 ms  -10/-20/-40 dB after   48/  63/ 222 ms  f0   208 Hz  centroid   2289  side/mid  -1.8
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 875 1333 1183 1140 1610   bands: -47 -45 -40 -9 -1 -11 -16 -24
KDHEV1 Hat - 016.wav               len   500 ms  peak@ 3.7 ms  -10/-20/-40 dB after   23/  45/ 141 ms  f0   281 Hz  centroid   5988  side/mid  -3.5
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 4312 5208 4417 1860 1165   bands: -48 -49 -31 -16 -10 -2 -8 -16
MAX DEEP KICK.wav                  len   469 ms  peak@66.2 ms  -10/-20/-40 dB after   84/ 115/ 151 ms  f0    50 Hz  centroid     50  side/mid -120.0
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 812 125 83 60 45   bands: -0 -16 -41 -62 -69 -60 -65 -72
MAX KICK DEEP.wav                  len   588 ms  peak@57.6 ms  -10/-20/-40 dB after   73/ 103/ 132 ms  f0    50 Hz  centroid     50  side/mid -120.0
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 1000 125 100 50 40   bands: -0 -14 -33 -55 -61 -57 -62 -71
MAX KICK PUNCH.wav                 len   588 ms  peak@ 2.5 ms  -10/-20/-40 dB after   10/  58/  85 ms  f0   223 Hz  centroid   7696  side/mid -120.0
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 438 625 1617 1400 45   bands: -29 -26 -19 -21 -17 -2 -6 -12
SNARE.wav                          len  1449 ms  peak@49.8 ms  -10/-20/-40 dB after   46/ 114/ 187 ms  f0   168 Hz  centroid   4483  side/mid  -5.9
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 2125 1417 517 320 225   bands: -9 -15 -6 -22 -10 -6 -8 -11
ref Hihat len   119 ms  peak@25.8 ms  -10/-20/-40 dB after   21/  47/  76 ms  f0   290 Hz  centroid   9448  side/mid  -1.6
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 4875 6167 6817 6290 523   bands: -100 -104 -81 -30 -13 -5 -4 -6
ref Kick  len   469 ms  peak@18.0 ms  -10/-20/-40 dB after   96/ 217/ 283 ms  f0    45 Hz  centroid     46  side/mid -33.8
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 250 42 50 50 45   bands: -0 -29 -41 -69 -76 -80 -82 -81
Hht.aif                            len   139 ms  peak@ 3.7 ms  -10/-20/-40 dB after   23/  45/ nan ms  f0   237 Hz  centroid   6963  side/mid  -3.5
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 4312 5208 4417 1860 2416   bands: -47 -48 -33 -19 -12 -2 -6 -13
MAX ENIGMA BD.wav                  len  2526 ms  peak@12.9 ms  -10/-20/-40 dB after   69/ 159/ 269 ms  f0    34 Hz  centroid     39  side/mid -120.0
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 312 125 83 50 35   bands: -0 -16 -37 -56 -86 -111 -118 -118
MAX ENIGMA HH.wav                  len  2525 ms  peak@1266.2 ms  -10/-20/-40 dB after   39/  89/ 140 ms  f0    53 Hz  centroid   9814  side/mid -10.9
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 7188 8458 8283 7930 2265   bands: -40 -46 -43 -32 -19 -7 -2 -8
MAX ENIGMA SD.wav                  len  1893 ms  peak@1266.0 ms  -10/-20/-40 dB after   16/ 106/ 301 ms  f0   223 Hz  centroid   4697  side/mid -11.9
      body pitch (zero crossings) 0-8/8-20/20-50/50-100/100-200 ms: 625 250 533 370 1240   bands: -35 -16 -14 -16 -4 -4 -8 -19
```

## Ours
```
Deep_Clap      peak@ 2.7 ms  -10/-20/-40   33/  60/ 124 ms  f0  286  centroid   3381  pitch 1500 1833 1450 1520 1260  bands -76 -56 -31 -12 -2 -7 -13 -17
Deep_Hat       peak@ 2.5 ms  -10/-20/-40   23/  43/  89 ms  f0  240  centroid   7958  pitch 5625 6667 6083 6360 5375  bands -81 -79 -72 -46 -12 -3 -5 -10
Deep_Kick      peak@21.0 ms  -10/-20/-40   40/  88/ 186 ms  f0   52  centroid     54  pitch 250 125 67 60 55  bands -0 -10 -32 -70 -81 -80 -80 -75
Enigma_Hat     peak@ 2.7 ms  -10/-20/-40   42/  86/ 181 ms  f0  290  centroid  10570  pitch 7625 8875 7750 8000 7795  bands -92 -88 -82 -48 -15 -6 -4 -5
Enigma_Kick    peak@ 5.1 ms  -10/-20/-40   49/ 145/ 344 ms  f0   36  centroid     36  pitch 188 125 50 40 35  bands -0 -28 -48 -85 -88 -87 -87 -82
Enigma_Snare   peak@ 2.5 ms  -10/-20/-40   34/  83/ 186 ms  f0  239  centroid   4551  pitch 312 417 250 290 370  bands -57 -49 -4 -23 -9 -5 -8 -12
Pop_Kick       peak@ 7.6 ms  -10/-20/-40   24/ 151/ 407 ms  f0   47  centroid     47  pitch 62 42 50 50 45  bands -0 -44 -49 -93 -87 -86 -86 -81
Pop_Snare      peak@ 2.6 ms  -10/-20/-40   41/  93/ 199 ms  f0  179  centroid   5458  pitch 250 208 317 280 360  bands -58 -49 -7 -25 -8 -4 -8 -11
Slap_Kick      peak@22.0 ms  -10/-20/-40   37/  96/ 225 ms  f0   51  centroid     51  pitch 250 125 67 50 50  bands -0 -16 -39 -74 -84 -83 -83 -78
```
