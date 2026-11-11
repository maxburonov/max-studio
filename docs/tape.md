# Max Tape (298) - the fit and the checks

Reference: a tape plug-in measured in Max Plugin Lab 1.4 / 1.5 (2026-11-11): single controls (Virtual_Tape_Machines) and
every switch combination at three input settings (Virtual_Tape_Machines 2/combinations: 2 tapes x 2 speeds x 2 machines
x 3 biases, input 0 / +5.40 / +12.6 dB; levels.wav, sweep.wav, voice.wav).

## Model (maxdsp::Tape)
input gain -> pre-emphasis shelf P -> static curve g -> de-emphasis 1/P -> small-signal FIR h -> wow / flutter -> output gain -> mix

- INPUT: a plain pre-gain (measured: +5.40 -> +5.39 dB, +12.6 -> +12.61 dB at low level). OUTPUT: a clean post-gain.
- g: soft-knee curve with even / odd terms (a2, a3, a5, T, n, asym), fitted to the 1 kHz level steps (gain, H2, H3).
- P: first-order high shelf, fitted to the sweep's level-dependent HF loss (e.g. Bias High: -5.7 dB at 10 kHz for a -6
  dBFS sweep against -30).
- h: the -12 dBFS sweep's response with the model's own compression divided out, cut to 32 taps before the peak + 4064
  after, magnitude corrected (1/12 octave) after the cut. Our latency: 166 samples at 48 kHz (reference: 1881-1882).
- Wow / flutter: a random delay in three bands, measured as delay noise on the reference's 8 s sweep (1.5-12 kHz part):
  30 ips 5.7 / 2.4 / 0.56 us rms in 1-4 / 4-10 / 10-40 Hz, 15 ips 8.7 / 3.2 / 0.97 us. WOW 100 % = measured.
- Hiss: the reference's output is silent without input (silence.wav: -231 dBFS) and the noise under the tone steps
  follows the level (modulation noise, -89 dBFS under a -48 dBFS tone), so HISS AUTO = as measured (none);
  HISS ON is our own (pink-ish, -70 dBFS at 30 ips, -66 at 15) - not a measured number.

## Null test (voice, input 0, residual in dB under the reference render; python fit = C++ to 0.05 dB on the two checked)
The reference against itself (default vs default again): -23.6 dB (its own random flutter limits any null).
C++ (maxdsp_tests, MAXDSP_LAB set): FG9 30 ips A80 Normal -22.7 dB (wow 0) / -20.4 (wow 100 %);
FG456 15 ips A827 High -20.0 / -18.5.

| combination | voice null dB | reference effect dB | gain fit rms dB (in 0 / +12.6) | H3 fit rms dB | HF level-ratio rms dB (+5.4 / +12.6) | emphasis |
|---|---|---|---|---|---|---|
| FG456_15ips_A80_High | -19.1 | -12.2 | 0.09 / 0.11 | 2.3 | 0.51 / 0.38 | 20000 Hz +9.7 dB |
| FG456_15ips_A80_Low | -18.4 | -9.7 | 0.28 / 0.28 | 3.5 | 0.33 / 0.31 | 20000 Hz +1.0 dB |
| FG456_15ips_A80_Normal | -19.5 | -9.9 | 0.19 / 0.34 | 2.2 | 0.43 / 0.80 | 20000 Hz +12.6 dB |
| FG456_15ips_A827_High | -20.0 | -13.1 | 0.07 / 0.08 | 5.9 | 0.44 / 0.87 | 20000 Hz +0.0 dB |
| FG456_15ips_A827_Low | -20.2 | -10.5 | 0.07 / 0.08 | 1.1 | 0.08 / 1.05 | 20000 Hz +5.0 dB |
| FG456_15ips_A827_Normal | -18.6 | -10.1 | 0.10 / 0.40 | 3.7 | 0.41 / 1.12 | 20000 Hz +14.0 dB |
| FG456_30ips_A80_High | -21.9 | -11.8 | 0.10 / 0.18 | 2.6 | 0.55 / 0.30 | 20000 Hz +11.2 dB |
| FG456_30ips_A80_Low | -23.0 | -8.5 | 0.35 / 0.34 | 5.2 | 0.35 / 0.30 | 300 Hz +13.8 dB |
| FG456_30ips_A80_Normal | -21.9 | -8.1 | 0.22 / 0.23 | 3.3 | 0.41 / 0.65 | 20000 Hz +11.4 dB |
| FG456_30ips_A827_High | -24.7 | -11.2 | 0.04 / 0.04 | 4.5 | 0.12 / 0.19 | 334 Hz +0.0 dB |
| FG456_30ips_A827_Low | -25.2 | -11.0 | 0.22 / 0.22 | 3.4 | 0.21 / 0.44 | 20000 Hz +5.3 dB |
| FG456_30ips_A827_Normal | -24.7 | -11.3 | 0.07 / 0.11 | 1.7 | 0.65 / 0.78 | 20000 Hz +12.2 dB |
| FG9_15ips_A80_High | -19.5 | -8.4 | 0.03 / 0.09 | 2.5 | 0.53 / 0.29 | 20000 Hz +11.5 dB |
| FG9_15ips_A80_Low | -21.0 | -12.2 | 0.11 / 0.11 | 2.2 | 0.11 / 0.15 | 20000 Hz +3.2 dB |
| FG9_15ips_A80_Normal | -19.3 | -11.3 | 0.03 / 0.05 | 1.3 | 0.06 / 0.81 | 20000 Hz +11.1 dB |
| FG9_15ips_A827_High | -18.1 | -13.2 | 0.35 / 0.36 | 8.6 | 0.57 / 0.65 | 20000 Hz +1.8 dB |
| FG9_15ips_A827_Low | -19.7 | -11.4 | 0.64 / 0.64 | 6.8 | 0.79 / 0.86 | 20000 Hz +9.3 dB |
| FG9_15ips_A827_Normal | -18.4 | -11.1 | 0.55 / 0.56 | 8.2 | 0.70 / 1.19 | 20000 Hz +16.8 dB |
| FG9_30ips_A80_High | -23.2 | -12.5 | 0.05 / 0.14 | 1.1 | 0.71 / 0.42 | 20000 Hz +13.0 dB |
| FG9_30ips_A80_Low | -21.8 | -12.3 | 0.10 / 0.10 | 1.4 | 0.11 / 0.11 | 20000 Hz +3.0 dB |
| FG9_30ips_A80_Normal | -22.7 | -12.6 | 0.02 / 0.04 | 1.1 | 0.07 / 0.52 | 20000 Hz +10.2 dB |
| FG9_30ips_A827_High | -24.3 | -11.6 | 0.13 / 0.14 | 4.8 | 0.22 / 0.19 | 20000 Hz +4.5 dB |
| FG9_30ips_A827_Low | -25.2 | -10.7 | 0.36 / 0.36 | 6.4 | 0.40 / 0.34 | 20000 Hz +8.0 dB |
| FG9_30ips_A827_Normal | -26.3 | -11.0 | 0.24 / 0.28 | 2.8 | 0.50 / 0.81 | 20000 Hz +15.5 dB |

Tools: maxdsp/tools/tapefit (analyze.py, summary.py, proto.py, combofit.py = model 1, tapefit2.py = this model,
gen_data.py -> maxdsp/src/TapeData.inc).
