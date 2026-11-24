# Virus bank statistics (study only)

Source: 10 of 41 SYX banks of the Osirus install folder + 5 Virus TI banks (mid) = about 1850 patches (A/B/C 128-patch dumps and TI dumps; pages A+B read). Parameter map: the public emulator project's table (page A = 112, B = 113). Values are the Virus's own 0..127 scales (not seconds / Hz). Patches are not copied; nothing here is redistributable sound content. Category: the patch's own category byte, else guessed from the name.

```
patches per category: {'Off': 451, 'Pad': 390, 'Bass': 229, 'Lead': 194, 'Effects': 113, 'Arpeggiator': 111, 'Classic': 86, 'Pluck': 80, 'Decay': 80, 'Drums': 66, 'Percussion': 36, 'Acoustic': 35, 'Input': 1}

== Lead (194)  median [p25..p75]
Osc1 shape 66 [49..127]; Osc1 wave 0 [0..8]; Osc2 shape 64 [54..111]; Osc2 detune 32 [0..63]; Osc balance 64 [56..66]; Sub vol 0 [0..77]; Noise vol 0 [0..13]; Cutoff 59 [32..127]; Reso 9 [0..30]; FiltEnv amt 72 [42..95]; Key follow 64 [64..86]; Flt A 0 [0..0]; Flt D 52 [40..67]; Flt S 14 [0..76]; Flt R 95 [50..127]; Amp A 0 [0..7]; Amp D 90 [58..127]; Amp S 115 [0..127]; Amp R 18 [4..36]; LFO1 rate 77 [48..102]; Unison mode 0 [0..1]; Unison detune 0 [0..52]; Chorus mix 15 [0..53]; Delay/Rev mode 1 [1..3]; FX send 40 [24..52]; Delay time 26 [0..64]; Delay fb 40 [23..54]; Rev decay 16 [16..27]
filter1 mode counts {0: 169, 1: 3, 3: 5, 2: 8, 4: 8, 6: 1}
unison mode {0: 126, 1: 34, 5: 2, 3: 6, 2: 10, 11: 16}

== Bass (229)  median [p25..p75]
Osc1 shape 64 [0..127]; Osc1 wave 0 [0..3]; Osc2 shape 64 [0..106]; Osc2 detune 32 [0..62]; Osc balance 64 [48..69]; Sub vol 68 [0..111]; Noise vol 0 [0..6]; Cutoff 36 [18..57]; Reso 13 [0..41]; FiltEnv amt 78 [51..100]; Key follow 64 [64..93]; Flt A 0 [0..0]; Flt D 46 [32..63]; Flt S 0 [0..49]; Flt R 70 [31..127]; Amp A 0 [0..0]; Amp D 78 [50..127]; Amp S 68 [0..127]; Amp R 12 [4..28]; LFO1 rate 50 [47..87]; Unison mode 0 [0..1]; Unison detune 48 [0..68]; Chorus mix 0 [0..34]; Delay/Rev mode 1 [1..1]; FX send 0 [0..34]; Delay time 37 [0..64]; Delay fb 24 [0..40]; Rev decay 16 [16..20]
filter1 mode counts {0: 191, 7: 7, 1: 6, 4: 6, 3: 10, 6: 4, 2: 5}
unison mode {0: 144, 1: 57, 4: 3, 2: 12, 3: 2, 11: 11}

== Pad (390)  median [p25..p75]
Osc1 shape 64 [14..127]; Osc1 wave 0 [0..27]; Osc2 shape 64 [42..124]; Osc2 detune 32 [13..54]; Osc balance 64 [57..65]; Sub vol 0 [0..17]; Noise vol 0 [0..0]; Cutoff 54 [30..74]; Reso 18 [0..32]; FiltEnv amt 58 [25..85]; Key follow 64 [64..88]; Flt A 15 [0..83]; Flt D 66 [46..104]; Flt S 74 [13..127]; Flt R 116 [83..127]; Amp A 33 [15..74]; Amp D 93 [64..127]; Amp S 127 [105..127]; Amp R 65 [56..80]; LFO1 rate 49 [48..84]; Unison mode 0 [0..1]; Unison detune 0 [0..48]; Chorus mix 21 [0..63]; Delay/Rev mode 2 [1..5]; FX send 64 [44..78]; Delay time 18 [0..64]; Delay fb 53 [32..69]; Rev decay 16 [0..40]
filter1 mode counts {0: 302, 6: 10, 7: 21, 4: 7, 5: 7, 2: 28, 1: 3, 3: 12}
unison mode {0: 290, 1: 72, 2: 25, 3: 3}

== Pluck (80)  median [p25..p75]
Osc1 shape 64 [0..127]; Osc1 wave 0 [0..21]; Osc2 shape 64 [0..127]; Osc2 detune 38 [0..64]; Osc balance 64 [58..70]; Sub vol 0 [0..52]; Noise vol 0 [0..16]; Cutoff 35 [20..62]; Reso 0 [0..16]; FiltEnv amt 72 [49..93]; Key follow 80 [64..91]; Flt A 0 [0..0]; Flt D 50 [36..66]; Flt S 0 [0..0]; Flt R 90 [71..127]; Amp A 0 [0..0]; Amp D 65 [50..127]; Amp S 0 [0..39]; Amp R 54 [20..72]; LFO1 rate 76 [48..103]; Unison mode 0 [0..0]; Unison detune 0 [0..48]; Chorus mix 18 [0..49]; Delay/Rev mode 1 [1..3]; FX send 65 [44..76]; Delay time 0 [0..59]; Delay fb 46 [37..53]; Rev decay 16 [7..40]
filter1 mode counts {0: 57, 4: 13, 6: 2, 3: 5, 1: 3}
unison mode {0: 67, 1: 8, 2: 4, 3: 1}

== Decay (80)  median [p25..p75]
Osc1 shape 0 [0..64]; Osc1 wave 8 [0..52]; Osc2 shape 0 [0..64]; Osc2 detune 53 [32..83]; Osc balance 64 [63..64]; Sub vol 0 [0..63]; Noise vol 0 [0..34]; Cutoff 54 [38..75]; Reso 21 [0..56]; FiltEnv amt 51 [0..76]; Key follow 87 [64..102]; Flt A 0 [0..0]; Flt D 42 [13..68]; Flt S 25 [0..69]; Flt R 85 [50..127]; Amp A 0 [0..16]; Amp D 75 [54..85]; Amp S 49 [0..105]; Amp R 58 [25..76]; LFO1 rate 86 [52..98]; Unison mode 0 [0..1]; Unison detune 48 [35..48]; Chorus mix 61 [33..66]; Delay/Rev mode 2 [1..6]; FX send 52 [39..65]; Delay time 55 [13..64]; Delay fb 53 [34..63]; Rev decay 26 [16..67]
filter1 mode counts {0: 46, 2: 25, 3: 4, 1: 5}
unison mode {0: 58, 1: 19, 2: 1, 8: 1, 3: 1}

== Acoustic (35)  median [p25..p75]
Osc1 shape 64 [61..64]; Osc1 wave 0 [0..0]; Osc2 shape 64 [64..64]; Osc2 detune 48 [32..56]; Osc balance 16 [0..64]; Sub vol 0 [0..118]; Noise vol 0 [0..0]; Cutoff 60 [21..77]; Reso 29 [17..62]; FiltEnv amt 45 [43..71]; Key follow 84 [64..112]; Flt A 0 [0..0]; Flt D 45 [25..53]; Flt S 0 [0..0]; Flt R 127 [127..127]; Amp A 0 [0..0]; Amp D 127 [69..127]; Amp S 0 [0..23]; Amp R 4 [0..4]; LFO1 rate 48 [48..64]; Unison mode 1 [0..1]; Unison detune 53 [48..100]; Chorus mix 42 [0..127]; Delay/Rev mode 4 [3..14]; FX send 37 [21..61]; Delay time 64 [64..64]; Delay fb 56 [41..68]; Rev decay 16 [16..16]
filter1 mode counts {0: 30, 2: 1, 3: 1, 1: 3}
unison mode {0: 14, 1: 15, 2: 4, 7: 1, 3: 1}

== Drums (66)  median [p25..p75]
Osc1 shape 0 [0..0]; Osc1 wave 0 [0..44]; Osc2 shape 0 [0..0]; Osc2 detune 32 [0..41]; Osc balance 64 [0..66]; Sub vol 0 [0..50]; Noise vol 78 [0..100]; Cutoff 62 [17..89]; Reso 30 [0..60]; FiltEnv amt 26 [0..78]; Key follow 64 [64..102]; Flt A 0 [0..0]; Flt D 14 [0..32]; Flt S 0 [0..0]; Flt R 60 [27..88]; Amp A 0 [0..8]; Amp D 39 [28..52]; Amp S 0 [0..0]; Amp R 28 [15..38]; LFO1 rate 78 [48..94]; Unison mode 0 [0..0]; Unison detune 48 [48..48]; Chorus mix 0 [0..0]; Delay/Rev mode 1 [1..2]; FX send 0 [0..36]; Delay time 8 [6..64]; Delay fb 0 [0..20]; Rev decay 16 [16..39]
filter1 mode counts {1: 27, 0: 29, 2: 9, 3: 1}
unison mode {0: 61, 1: 5}

== Percussion (36)  median [p25..p75]
Osc1 shape 0 [0..0]; Osc1 wave 0 [0..20]; Osc2 shape 0 [0..110]; Osc2 detune 32 [0..54]; Osc balance 64 [64..64]; Sub vol 0 [0..0]; Noise vol 0 [0..36]; Cutoff 58 [43..85]; Reso 37 [0..71]; FiltEnv amt 33 [0..69]; Key follow 76 [64..94]; Flt A 0 [0..0]; Flt D 22 [9..46]; Flt S 0 [0..22]; Flt R 75 [20..127]; Amp A 0 [0..0]; Amp D 40 [26..65]; Amp S 0 [0..72]; Amp R 30 [17..44]; LFO1 rate 92 [48..101]; Unison mode 0 [0..1]; Unison detune 48 [0..76]; Chorus mix 50 [0..64]; Delay/Rev mode 2 [2..4]; FX send 36 [19..62]; Delay time 18 [6..64]; Delay fb 43 [0..61]; Rev decay 31 [16..36]
filter1 mode counts {0: 14, 3: 3, 2: 15, 1: 4}
unison mode {0: 20, 1: 16}
```
