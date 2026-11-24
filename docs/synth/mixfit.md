# Mix-fit: Max Synth 0.1.92 against commercial preset previews (first pass, 2026-11-24)

Reference: 25 preview wavs of a commercial Serum pack the user owns (progressive house: 8 bass, 6 pad, 7 pluck/stab, 4 lead) - measured only, not stored.
Ours: the quality-gate render of every factory sound in the same category. Method: `maxdsp/tools/synth/mixfit.py` (median [p25..]; band energy in dB re total).
CAVEAT: the notes differ (their musical phrases, our held test notes), so band numbers are indicative, not a like-for-like test. The pack ships the
MIDI of every preview: the next pass renders our sounds from those MIDI files.

## Bass
```
                            ref             ours
files                         8               11
20-60            -13.4[ -19.2..    -0.9[  -1.1..
60-120            -9.8[ -11.5..    -9.0[ -10.7..
120-250           -8.3[ -19.5..   -15.9[ -16.4..
250-500           -8.9[ -11.0..   -16.4[ -18.3..
500-1000         -12.6[ -17.8..   -29.5[ -33.6..
1000-2000        -14.9[ -25.5..   -53.5[ -56.4..
2000-4000        -21.9[ -36.6..   -81.7[ -86.4..
4000-8000        -33.7[ -40.5..   -92.1[ -92.2..
8000-16000       -40.5[ -48.2..   -89.2[ -89.4..
>6k              -38.2[ -44.3..   -88.2[ -88.4..
>10k             -42.5[ -52.3..   -88.2[ -88.4..
slope dB/oct      -4.5[  -7.9..   -22.1[ -23.2..
centroid Hz      280.9[ 159.6..    62.2[  55.9..
crest dB          12.5[   8.8..     9.0[   8.7..
side/mid dB      -14.3[ -35.9..   -30.1[ -31.8..
side<150 dB      -15.5[ -44.4..   -31.2[ -32.7..
```
## Pads
```
                            ref             ours
files                         6               10
20-60            -60.8[ -64.1..   -64.4[ -64.7..
60-120           -41.2[ -47.4..   -12.1[ -12.3..
120-250          -10.2[ -12.6..    -5.6[  -6.0..
250-500           -4.0[  -4.5..    -3.6[  -4.0..
500-1000          -5.6[  -7.9..    -8.8[  -9.2..
1000-2000        -10.1[ -13.1..   -12.8[ -13.5..
2000-4000        -14.6[ -23.6..   -18.6[ -19.8..
4000-8000        -22.6[ -34.7..   -27.8[ -30.6..
8000-16000       -34.9[ -39.5..   -44.9[ -53.3..
>6k              -29.4[ -36.6..   -35.0[ -42.4..
>10k             -38.4[ -43.0..   -54.4[ -63.8..
slope dB/oct      -6.1[  -7.5..    -6.1[  -7.1..
centroid Hz      651.1[ 633.3..   417.8[ 384.7..
crest dB          14.5[  13.4..    13.7[  12.9..
side/mid dB       -2.3[  -4.5..    -8.6[  -9.1..
side<150 dB       -2.1[  -3.1..   -10.4[ -10.7..
```
## Plucks
```
                            ref             ours
files                         7               11
20-60            -29.9[ -40.8..   -47.2[ -54.1..
60-120           -25.9[ -35.8..   -36.9[ -42.1..
120-250          -10.4[ -31.6..   -13.4[ -15.5..
250-500           -4.5[  -5.8..    -4.4[  -8.8..
500-1000          -7.0[  -7.3..    -4.9[  -5.7..
1000-2000         -8.6[ -13.3..    -9.6[ -12.0..
2000-4000        -15.6[ -23.7..   -16.0[ -17.7..
4000-8000        -21.7[ -26.0..   -24.9[ -26.8..
8000-16000       -22.4[ -24.1..   -39.9[ -41.4..
>6k              -18.7[ -22.5..   -32.6[ -34.9..
>10k             -22.0[ -27.0..   -45.4[ -47.2..
slope dB/oct      -3.0[  -6.1..    -6.9[  -7.6..
centroid Hz      755.5[ 551.3..   579.1[ 480.1..
crest dB          12.6[  11.9..    18.6[  17.9..
side/mid dB      -10.8[ -13.3..    -3.2[  -7.2..
side<150 dB      -11.7[ -15.1..    -3.4[  -6.3..
```
## Leads
```
                            ref             ours
files                         4                8
20-60            -26.9[ -40.3..   -68.2[ -76.0..
60-120           -20.2[ -30.7..   -76.9[ -78.9..
120-250          -10.8[ -12.3..   -55.2[ -58.4..
250-500           -8.0[  -9.7..   -11.7[ -14.4..
500-1000         -10.4[ -10.9..    -2.3[  -3.0..
1000-2000         -9.6[ -10.6..    -6.1[  -7.6..
2000-4000         -8.1[  -8.3..   -11.5[ -11.8..
4000-8000         -8.8[  -9.6..   -15.3[ -15.9..
8000-16000       -13.4[ -15.3..   -26.2[ -34.7..
>6k              -10.3[ -11.5..   -20.2[ -24.9..
>10k             -16.4[ -18.9..   -33.2[ -43.6..
slope dB/oct       0.8[  -0.1..    -4.4[  -4.7..
centroid Hz     2180.1[1935.9..   966.1[ 938.2..
crest dB          20.3[  18.6..    11.8[  11.3..
side/mid dB       -0.9[  -1.6..    -9.7[  -9.9..
side<150 dB       -3.1[  -4.2..    -5.9[  -7.0..
```

## Second pass, same notes (2026-11-25): ours rendered from the pack's own MIDI (3 phrases per sound), after the 0.1.93 retune

Changes made from the first same-note measurement: the master top one-pole was at about 7 kHz (a fixed coefficient; meant to be 14 kHz) -> now 16 kHz,
sample-rate aware; basses: cutoff x2.4, less sub; pads: cutoff x1.4, wider; plucks: cutoff x1.3, longer release, more room; leads: cutoff x2.3,
brighter tilt, wider. Gate limits for the share above 6 kHz now follow these references (leads -11.5, plucks/stabs/arps -19.5, others -22 dB).
Still open: basses 8-12 dB short of the reference between 250 Hz and 2 kHz and too sub-heavy; leads about 9 dB darker above 4 kHz.

### Bass
```
                            ref             ours
files                         8               33
20-60            -13.4[ -19.2..    -1.0[ -25.9..
60-120            -9.8[ -11.5..    -8.9[ -10.8..
120-250           -8.3[ -19.5..   -13.8[ -15.1..
250-500           -8.9[ -11.0..   -17.1[ -20.2..
500-1000         -12.6[ -17.8..   -19.8[ -26.3..
1000-2000        -14.9[ -25.5..   -27.1[ -37.1..
2000-4000        -21.9[ -36.6..   -35.3[ -53.7..
4000-8000        -33.7[ -40.5..   -45.4[ -64.8..
8000-16000       -40.5[ -48.2..   -55.8[ -68.6..
>6k              -38.2[ -44.3..   -52.4[ -65.6..
>10k             -42.5[ -52.3..   -61.1[ -71.4..
slope dB/oct      -4.5[  -7.9..    -8.8[ -13.4..
centroid Hz      280.9[ 159.6..    48.8[  35.9..
crest dB          12.5[   8.8..    10.1[   9.3..
side/mid dB      -14.3[ -35.9..   -15.8[ -16.9..
side<150 dB      -15.5[ -44.4..   -17.3[ -19.3..
```
### Pads
```
                            ref             ours
files                         6               30
20-60            -60.8[ -64.1..   -55.1[ -65.6..
60-120           -41.2[ -47.4..   -15.9[ -74.9..
120-250          -10.2[ -12.6..    -4.7[ -17.5..
250-500           -4.0[  -4.5..    -5.6[  -5.9..
500-1000          -5.6[  -7.9..    -8.2[ -10.0..
1000-2000        -10.1[ -13.1..   -13.3[ -14.4..
2000-4000        -14.6[ -23.6..   -18.0[ -19.1..
4000-8000        -22.6[ -34.7..   -24.4[ -26.8..
8000-16000       -34.9[ -39.5..   -35.9[ -42.3..
>6k              -29.4[ -36.6..   -30.2[ -33.6..
>10k             -38.4[ -43.0..   -42.5[ -51.9..
slope dB/oct      -6.1[  -7.5..    -5.3[  -6.1..
centroid Hz      651.1[ 633.3..   404.6[ 345.6..
crest dB          14.5[  13.4..    13.5[  13.1..
side/mid dB       -2.3[  -4.5..    -6.5[  -6.8..
side<150 dB       -2.1[  -3.1..    -8.5[ -15.9..
```
### Plucks
```
                            ref             ours
files                         7               33
20-60            -29.9[ -40.8..   -38.6[ -42.0..
60-120           -25.9[ -35.8..   -34.7[ -38.2..
120-250          -10.4[ -31.6..   -16.8[ -19.0..
250-500           -4.5[  -5.8..    -4.8[  -6.8..
500-1000          -7.0[  -7.3..    -6.1[  -7.1..
1000-2000         -8.6[ -13.3..    -8.7[  -9.5..
2000-4000        -15.6[ -23.7..   -12.4[ -13.9..
4000-8000        -21.7[ -26.0..   -17.5[ -19.0..
8000-16000       -22.4[ -24.1..   -25.5[ -27.8..
>6k              -18.7[ -22.5..   -21.2[ -23.3..
>10k             -22.0[ -27.0..   -29.8[ -31.9..
slope dB/oct      -3.0[  -6.1..    -3.9[  -4.7..
centroid Hz      755.5[ 551.3..   929.9[ 760.8..
crest dB          12.6[  11.9..    18.0[  17.1..
side/mid dB      -10.8[ -13.3..   -10.5[ -11.2..
side<150 dB      -11.7[ -15.1..   -14.5[ -15.2..
```
### Leads
```
                            ref             ours
files                         4               24
20-60            -26.9[ -40.3..   -48.2[ -64.2..
60-120           -20.2[ -30.7..   -22.3[ -25.3..
120-250          -10.8[ -12.3..   -10.6[ -12.2..
250-500           -8.0[  -9.7..    -3.2[  -4.7..
500-1000         -10.4[ -10.9..    -6.9[  -8.2..
1000-2000         -9.6[ -10.6..   -10.3[ -11.1..
2000-4000         -8.1[  -8.3..   -14.0[ -14.6..
4000-8000         -8.8[  -9.6..   -17.3[ -18.8..
8000-16000       -13.4[ -15.3..   -23.2[ -24.9..
>6k              -10.3[ -11.5..   -19.9[ -21.4..
>10k             -16.4[ -18.9..   -26.6[ -29.2..
slope dB/oct       0.8[  -0.1..    -3.2[  -3.8..
centroid Hz     2180.1[1935.9..   739.4[ 663.0..
crest dB          20.3[  18.6..    13.9[  13.0..
side/mid dB       -0.9[  -1.6..    -4.0[  -4.9..
side<150 dB       -3.1[  -4.2..   -14.4[ -15.2..
```

## Third pass (0.1.94): octave-independent harmonic profile (`harmfit.py`: bands counted from the strongest low partial)

Basses: the plain band comparison was confounded by octave convention (the reference presets sound higher than their MIDI is written); counted from
the fundamental our basses now sit within 2.5 dB of the reference up to x16 (sub share cut to 0.3, boost tuned higher); only the extreme top (x32+) is lower.
Leads: the reference "leads" are bright unison saw stacks, a different kind from our mono solo leads; solo leads opened (12 dB filter, cutoff x2.6),
and three sounds of that kind added (Anthem Saw Lead, Skyline Lead, Saw Stack Stab): share above 6 kHz -15.5 dB against -10.3 dB (kept under on purpose), side/mid -5 against -1 dB.

```
                       refBass    oursBass
files                        8          33
strongest low Hz         117.1        41.0
x1                        -3.9        -3.9
x2                        -8.0        -7.5
x4                       -12.9       -11.5
x8                       -13.8       -15.8
x16                      -20.2       -21.6
x32                      -26.4       -31.7
x64+                     -34.0       -47.8
                       refLead    newLeads
files                        4           6
strongest low Hz         224.8       292.2
x1                        -6.7        -4.2
x2                        -7.6        -6.2
x4                        -9.4        -9.0
x8                        -8.3       -11.4
x16                       -8.6       -14.2
x32                      -11.8       -16.8
x64+                     -18.7       -26.3
```
