# Vital preset study (statistics only)

Source: one free pack of 52 Vital presets (json inside a .vitalbank zip) from the user's folder; category from the preset name. Small sample, one designer:
a direction, not a rule. Envelope times converted (Vital stores the 4th root of seconds), cutoff from MIDI note to Hz. Method: `vital_study.py`.
Sylenth .fxb banks: the container is readable (float parameters, one bank zlib-packed) but the parameter order is not documented - not used.

```
presets 52 {'Pad': 5, 'Seq': 8, 'Synth': 20, 'Bass': 6, 'Other': 9, 'FX': 4}

== Synth (20)
  amp env: attack 0 ms, decay 1.00 s, sustain 0.52, release 0.70 s
  filter 1 on 95%: cutoff 702 Hz, resonance 0.36, drive 0.0 dB, key track 1.00; models {1: 3, 2: 3, 3: 1, 6: 2, 7: 2, 0: 8}
  filter 2 on 25%
  osc 1 on 100%: unison voices 2, detune 3.82, stereo spread 1.00, level 0.71, transpose 0
  osc 2 on 80%: unison voices 2, detune 4.47, stereo spread 1.00, level 0.64, transpose 0
  osc 3 on 25%: unison voices 1, detune 4.47, stereo spread 1.00, level 0.39, transpose 0
  effects on: chorus 40%, delay 60%, reverb 90%, distortion 55%, compressor 35%, eq 75%, phaser 5%, flanger 10%, filter_fx 40%
    chorus mix when on: 0.12
    delay mix when on: 0.16
    reverb mix when on: 0.17
    reverb: decay(raw) 0.72, size 0.50, high-shelf cut 2832 Hz gain -1.0 dB, pre low cut 8 Hz
    eq: low -7.8 dB, band -2.9 dB, high 0.0 dB
  voices: polyphony 8, legato 15%, portamento 10%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 8; most used sources {'env_2': 31, 'macro_control_1': 30, 'lfo_1': 23, 'macro_control_2': 18, 'macro_control_3': 15}
    most used destinations {'filter_1_cutoff': 15, 'reverb_dry_wet': 11, 'osc_1_distortion_amount': 9, 'chorus_mod_depth': 7, 'delay_dry_wet': 7, 'osc_2_wave_frame': 7, 'osc_1_wave_frame': 7, 'osc_1_tune': 6}

== Other (9)
  amp env: attack 0 ms, decay 1.01 s, sustain 1.00, release 0.09 s
  filter 1 on 89%: cutoff 700 Hz, resonance 0.20, drive 2.6 dB, key track 0.37; models {2: 2, 0: 3, 4: 1, 7: 1, 6: 1}
  filter 2 on 56%
  osc 1 on 100%: unison voices 3, detune 2.55, stereo spread 1.00, level 0.01, transpose 0
  osc 2 on 78%: unison voices 3, detune 3.97, stereo spread 1.00, level 0.11, transpose -12
  osc 3 on 44%: unison voices 3, detune 4.27, stereo spread 1.00, level 0.03, transpose 12
  effects on: chorus 22%, delay 56%, reverb 56%, distortion 44%, compressor 22%, eq 67%, phaser 11%, flanger 33%, filter_fx 0%
    chorus mix when on: 0.38
    delay mix when on: 0.29
    reverb mix when on: 0.23
    reverb: decay(raw) 1.08, size 0.50, high-shelf cut 1480 Hz gain -1.0 dB, pre low cut 8 Hz
    eq: low 0.7 dB, band -1.8 dB, high 0.0 dB
  voices: polyphony 1, legato 33%, portamento 22%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 15; most used sources {'lfo_1': 31, 'random_1': 22, 'lfo_2': 14, 'random_2': 14, 'macro_control_4': 13}
    most used destinations {'filter_1_cutoff': 10, 'osc_2_wave_frame': 9, 'osc_1_wave_frame': 8, 'osc_1_level': 6, 'osc_2_level': 5, 'filter_2_cutoff': 4, 'osc_1_unison_detune': 4, 'osc_1_distortion_amount': 4}

== Seq (8)
  amp env: attack 1 ms, decay 1.00 s, sustain 1.00, release 0.23 s
  filter 1 on 100%: cutoff 352 Hz, resonance 0.00, drive 5.7 dB, key track 0.25; models {0: 3, 2: 3, 3: 2}
  filter 2 on 62%
  osc 1 on 100%: unison voices 2, detune 3.05, stereo spread 1.00, level 0.00, transpose -12
  osc 2 on 75%: unison voices 2, detune 4.47, stereo spread 1.00, level 0.00, transpose 0
  osc 3 on 75%: unison voices 4, detune 3.62, stereo spread 1.00, level 0.00, transpose 0
  effects on: chorus 38%, delay 100%, reverb 62%, distortion 75%, compressor 75%, eq 38%, phaser 12%, flanger 25%, filter_fx 62%
    chorus mix when on: 0.12
    delay mix when on: 0.13
    reverb mix when on: 0.17
    reverb: decay(raw) -0.30, size 0.56, high-shelf cut 2167 Hz gain -2.9 dB, pre low cut 8 Hz
    eq: low 3.4 dB, band -1.4 dB, high -11.2 dB
  voices: polyphony 1, legato 75%, portamento 38%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 24; most used sources {'lfo_1': 26, 'random_1': 22, 'lfo_2': 20, 'macro_control_2': 18, 'lfo_3': 14}
    most used destinations {'filter_1_cutoff': 11, 'osc_1_level': 8, 'osc_3_level': 7, 'osc_1_wave_frame': 6, 'filter_2_cutoff': 6, 'osc_2_level': 6, 'osc_1_transpose': 5, 'delay_dry_wet': 5}

== Bass (6)
  amp env: attack 0 ms, decay 1.45 s, sustain 0.91, release 0.38 s
  filter 1 on 83%: cutoff 1329 Hz, resonance 0.00, drive 3.0 dB, key track 0.50; models {0: 4, 2: 1}
  filter 2 on 17%
  osc 1 on 100%: unison voices 4, detune 1.82, stereo spread 1.00, level 0.88, transpose 0
  osc 2 on 83%: unison voices 1, detune 4.47, stereo spread 1.00, level 0.82, transpose 0
  osc 3 on 83%: unison voices 2, detune 3.02, stereo spread 1.00, level 0.73, transpose 0
  effects on: chorus 17%, delay 17%, reverb 67%, distortion 67%, compressor 33%, eq 83%, phaser 17%, flanger 17%, filter_fx 33%
    chorus mix when on: 0.05
    delay mix when on: 0.28
    reverb mix when on: 0.34
    reverb: decay(raw) -0.42, size 0.50, high-shelf cut 1640 Hz gain -4.0 dB, pre low cut 78 Hz
    eq: low 0.0 dB, band -4.2 dB, high 1.8 dB
  voices: polyphony 1, legato 17%, portamento 17%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 7; most used sources {'lfo_1': 12, 'macro_control_2': 8, 'macro_control_1': 7, 'macro_control_3': 7, 'random_1': 6}
    most used destinations {'filter_1_cutoff': 5, 'osc_1_wave_frame': 4, 'volume': 4, 'osc_3_wave_frame': 3, 'osc_2_level': 2, 'osc_1_distortion_amount': 2, 'filter_1_resonance': 2, 'modulation_1_amount': 2}

== Pad (5)
  amp env: attack 2325 ms, decay 2.32 s, sustain 0.92, release 2.09 s
  filter 1 on 100%: cutoff 510 Hz, resonance 0.23, drive 0.0 dB, key track 0.53; models {0: 3, 5: 1, 2: 1}
  filter 2 on 40%
  osc 1 on 100%: unison voices 6, detune 3.07, stereo spread 1.00, level 0.57, transpose -12
  osc 2 on 80%: unison voices 6, detune 3.92, stereo spread 1.00, level 0.62, transpose 0
  osc 3 on 80%: unison voices 6, detune 4.47, stereo spread 1.00, level 0.55, transpose 12
  effects on: chorus 60%, delay 40%, reverb 100%, distortion 20%, compressor 20%, eq 80%, phaser 20%, flanger 60%, filter_fx 20%
    chorus mix when on: 0.19
    delay mix when on: 0.43
    reverb mix when on: 0.43
    reverb: decay(raw) 1.26, size 0.39, high-shelf cut 2672 Hz gain -1.0 dB, pre low cut 8 Hz
    eq: low -0.7 dB, band 0.0 dB, high -0.4 dB
  voices: polyphony 8, legato 40%, portamento 40%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 17; most used sources {'random_1': 18, 'lfo_1': 11, 'macro_control_1': 11, 'macro_control_3': 9, 'env_2': 8}
    most used destinations {'osc_2_level': 5, 'filter_1_cutoff': 5, 'osc_1_transpose': 3, 'sample_level': 3, 'osc_3_level': 3, 'osc_2_wave_frame': 3, 'osc_1_level': 3, 'osc_1_wave_frame': 2}

== FX (4)
  amp env: attack 296 ms, decay 1.00 s, sustain 1.00, release 0.43 s
  filter 1 on 100%: cutoff 1078 Hz, resonance 0.38, drive 4.2 dB, key track 0.00; models {0: 2, 4: 1, 6: 1}
  filter 2 on 25%
  osc 1 on 100%: unison voices 10, detune 2.87, stereo spread 1.00, level 0.71, transpose -24
  osc 2 on 50%: unison voices 2, detune 4.47, stereo spread 1.00, level 0.00, transpose -26
  osc 3 on 50%: unison voices 1, detune 4.47, stereo spread 1.00, level 0.00, transpose 0
  effects on: chorus 0%, delay 100%, reverb 100%, distortion 25%, compressor 100%, eq 25%, phaser 25%, flanger 0%, filter_fx 25%
    delay mix when on: 0.32
    reverb mix when on: 0.31
    reverb: decay(raw) 1.62, size 0.50, high-shelf cut 1758 Hz gain -1.0 dB, pre low cut 8 Hz
    eq: low 0.0 dB, band 0.0 dB, high -13.1 dB
  voices: polyphony 8, legato 0%, portamento 0%, velocity track 0.00, stereo routing 1.00
  modulation connections in use: 16; most used sources {'lfo_1': 13, 'random_1': 10, 'random_3': 10, 'env_1': 10, 'random_2': 9}
    most used destinations {'filter_1_cutoff': 7, 'osc_1_transpose': 4, 'osc_1_wave_frame': 3, 'osc_1_phase': 3, 'osc_1_spectral_morph_amount': 3, 'osc_2_wave_frame': 3, 'filter_2_cutoff': 2, 'modulation_4_amount': 2}
```
