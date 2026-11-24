# Virus bank statistics (study only)

Source: 10 of 41 SYX banks (1280 patches, Virus A/B/C single dumps, 128 per bank) from the user's OsTIrus install folder; parameter map from the public emulator project (page A = 112, B = 113). Values are the Virus's own 0..127 scales, not seconds / Hz. Patches themselves are not copied here. 621 of 1280 patches have no category set, so only categorised ones are listed.

```
patches per category: {'Off': 621, 'Pad': 135, 'Classic': 83, 'Arpeggiator': 83, 'Bass': 76, 'Decay': 74, 'Lead': 50, 'Effects': 42, 'Drums': 35, 'Acoustic': 30, 'Percussion': 28, 'Pluck': 23}

== Lead (50)  median [p25..p75]
Osc1 shape 64 [14..97]; Osc1 wave 0 [0..19]; Osc2 shape 66 [37..108]; Osc2 detune 32 [12..45]; Osc balance 64 [64..66]; Sub vol 0 [0..64]; Noise vol 0 [0..0]; Cutoff 45 [20..63]; Reso 21 [0..43]; FiltEnv amt 70 [34..87]; Key follow 76 [64..93]; Flt A 0 [0..0]; Flt D 58 [32..96]; Flt S 31 [0..73]; Flt R 93 [57..127]; Amp A 0 [0..23]; Amp D 104 [64..127]; Amp S 111 [0..127]; Amp R 17 [4..32]; LFO1 rate 48 [48..92]; Unison mode 1 [0..2]; Unison detune 50 [48..76]; Chorus mix 25 [0..63]; Delay/Rev mode 3 [1..6]; FX send 50 [41..65]; Delay time 61 [15..64]; Delay fb 42 [23..55]; Rev decay 16 [16..70]
filter1 mode counts {2: 3, 0: 45, 1: 1, 3: 1}
unison mode {0: 19, 1: 18, 5: 2, 3: 3, 2: 8}

== Bass (76)  median [p25..p75]
Osc1 shape 64 [0..127]; Osc1 wave 0 [0..16]; Osc2 shape 47 [0..107]; Osc2 detune 32 [0..54]; Osc balance 64 [64..69]; Sub vol 0 [0..100]; Noise vol 0 [0..0]; Cutoff 33 [14..49]; Reso 13 [0..41]; FiltEnv amt 75 [43..87]; Key follow 86 [64..121]; Flt A 0 [0..0]; Flt D 49 [38..66]; Flt S 25 [0..75]; Flt R 105 [63..127]; Amp A 0 [0..0]; Amp D 83 [64..127]; Amp S 65 [0..111]; Amp R 9 [4..28]; LFO1 rate 48 [43..91]; Unison mode 1 [0..1]; Unison detune 48 [48..69]; Chorus mix 10 [0..66]; Delay/Rev mode 1 [1..5]; FX send 29 [0..53]; Delay time 64 [8..64]; Delay fb 37 [0..46]; Rev decay 16 [16..18]
filter1 mode counts {0: 68, 2: 2, 3: 3, 1: 3}
unison mode {1: 22, 0: 37, 4: 3, 2: 12, 3: 2}

== Pad (135)  median [p25..p75]
Osc1 shape 64 [0..127]; Osc1 wave 0 [0..29]; Osc2 shape 64 [0..127]; Osc2 detune 47 [9..65]; Osc balance 64 [64..65]; Sub vol 0 [0..17]; Noise vol 0 [0..29]; Cutoff 55 [36..70]; Reso 18 [0..41]; FiltEnv amt 48 [0..69]; Key follow 85 [64..107]; Flt A 14 [0..87]; Flt D 96 [57..111]; Flt S 32 [4..73]; Flt R 99 [76..127]; Amp A 66 [5..81]; Amp D 92 [64..127]; Amp S 127 [91..127]; Amp R 67 [39..81]; LFO1 rate 66 [48..88]; Unison mode 1 [0..1]; Unison detune 50 [48..69]; Chorus mix 49 [0..65]; Delay/Rev mode 2 [1..3]; FX send 64 [48..75]; Delay time 64 [18..70]; Delay fb 50 [28..62]; Rev decay 38 [16..76]
filter1 mode counts {2: 21, 0: 107, 3: 6, 1: 1}
unison mode {0: 60, 1: 55, 2: 17, 3: 3}

== Pluck (23)  median [p25..p75]
Osc1 shape 100 [0..127]; Osc1 wave 0 [0..18]; Osc2 shape 64 [0..127]; Osc2 detune 50 [27..78]; Osc balance 64 [64..66]; Sub vol 0 [0..57]; Noise vol 0 [0..0]; Cutoff 22 [0..35]; Reso 11 [0..19]; FiltEnv amt 90 [56..121]; Key follow 64 [64..99]; Flt A 0 [0..0]; Flt D 39 [33..53]; Flt S 0 [0..5]; Flt R 105 [50..127]; Amp A 0 [0..0]; Amp D 127 [65..127]; Amp S 0 [0..41]; Amp R 20 [15..40]; LFO1 rate 48 [38..62]; Unison mode 1 [0..1]; Unison detune 48 [41..87]; Chorus mix 25 [0..49]; Delay/Rev mode 3 [2..14]; FX send 67 [39..70]; Delay time 64 [0..70]; Delay fb 49 [41..60]; Rev decay 16 [16..48]
filter1 mode counts {1: 1, 0: 20, 3: 2}
unison mode {0: 11, 2: 4, 1: 7, 3: 1}

== Decay (74)  median [p25..p75]
Osc1 shape 0 [0..64]; Osc1 wave 7 [0..52]; Osc2 shape 0 [0..64]; Osc2 detune 53 [29..83]; Osc balance 64 [63..64]; Sub vol 0 [0..63]; Noise vol 0 [0..34]; Cutoff 53 [37..73]; Reso 21 [0..58]; FiltEnv amt 51 [0..76]; Key follow 87 [64..102]; Flt A 0 [0..0]; Flt D 42 [13..75]; Flt S 25 [0..69]; Flt R 83 [50..122]; Amp A 0 [0..16]; Amp D 75 [55..84]; Amp S 49 [0..99]; Amp R 57 [25..76]; LFO1 rate 87 [52..99]; Unison mode 0 [0..1]; Unison detune 48 [39..48]; Chorus mix 63 [37..66]; Delay/Rev mode 2 [1..6]; FX send 52 [39..65]; Delay time 60 [17..64]; Delay fb 53 [34..63]; Rev decay 26 [16..67]
filter1 mode counts {0: 41, 2: 24, 3: 4, 1: 5}
unison mode {0: 52, 1: 19, 2: 1, 8: 1, 3: 1}

== Acoustic (30)  median [p25..p75]
Osc1 shape 64 [62..64]; Osc1 wave 0 [0..0]; Osc2 shape 64 [64..64]; Osc2 detune 48 [32..53]; Osc balance 16 [0..64]; Sub vol 0 [0..118]; Noise vol 0 [0..0]; Cutoff 60 [21..77]; Reso 29 [17..62]; FiltEnv amt 45 [43..63]; Key follow 102 [64..112]; Flt A 0 [0..0]; Flt D 44 [25..46]; Flt S 0 [0..0]; Flt R 127 [127..127]; Amp A 0 [0..0]; Amp D 127 [127..127]; Amp S 0 [0..23]; Amp R 4 [4..4]; LFO1 rate 48 [48..48]; Unison mode 1 [0..1]; Unison detune 100 [48..100]; Chorus mix 42 [0..127]; Delay/Rev mode 5 [3..14]; FX send 41 [36..61]; Delay time 64 [64..64]; Delay fb 63 [41..68]; Rev decay 16 [16..16]
filter1 mode counts {0: 25, 2: 1, 3: 1, 1: 3}
unison mode {1: 15, 0: 9, 2: 4, 7: 1, 3: 1}

== Drums (35)  median [p25..p75]
Osc1 shape 0 [0..0]; Osc1 wave 44 [0..47]; Osc2 shape 0 [0..0]; Osc2 detune 32 [0..53]; Osc balance 64 [64..80]; Sub vol 0 [0..0]; Noise vol 78 [0..127]; Cutoff 79 [50..108]; Reso 0 [0..36]; FiltEnv amt 0 [0..26]; Key follow 64 [64..104]; Flt A 0 [0..0]; Flt D 12 [0..32]; Flt S 0 [0..0]; Flt R 60 [60..127]; Amp A 8 [0..10]; Amp D 39 [28..52]; Amp S 0 [0..0]; Amp R 28 [24..42]; LFO1 rate 81 [48..97]; Unison mode 0 [0..0]; Unison detune 48 [48..48]; Chorus mix 0 [0..0]; Delay/Rev mode 2 [1..2]; FX send 34 [0..44]; Delay time 7 [3..64]; Delay fb 0 [0..0]; Rev decay 32 [16..41]
filter1 mode counts {2: 8, 1: 10, 0: 17}
unison mode {0: 32, 1: 3}

== Percussion (28)  median [p25..p75]
Osc1 shape 0 [0..0]; Osc1 wave 0 [0..21]; Osc2 shape 0 [0..0]; Osc2 detune 32 [0..50]; Osc balance 64 [64..64]; Sub vol 0 [0..0]; Noise vol 0 [0..116]; Cutoff 63 [43..84]; Reso 37 [0..65]; FiltEnv amt 0 [0..54]; Key follow 68 [64..92]; Flt A 0 [0..0]; Flt D 22 [9..47]; Flt S 0 [0..22]; Flt R 60 [0..127]; Amp A 0 [0..0]; Amp D 40 [27..65]; Amp S 6 [0..79]; Amp R 30 [17..44]; LFO1 rate 93 [48..99]; Unison mode 0 [0..1]; Unison detune 48 [29..76]; Chorus mix 60 [28..65]; Delay/Rev mode 2 [2..12]; FX send 37 [29..63]; Delay time 18 [17..64]; Delay fb 38 [0..61]; Rev decay 32 [16..36]
filter1 mode counts {3: 3, 2: 14, 0: 9, 1: 2}
unison mode {0: 16, 1: 12}
```
