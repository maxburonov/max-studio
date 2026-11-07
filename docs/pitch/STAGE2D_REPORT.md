# Stage 2d — path A (WORLD-type) and the blind listening test

## Path A: what it is
Our own implementation (no code from the WORLD library) of published methods: CheapTrick-style spectral envelope
(Hann window 3 periods long, folding below F0, smoothing over 2/3 of a harmonic spacing, sinc + compensation
lifter), band aperiodicity (harmonic peaks against the valleys half way between them, 1 kHz bands, Blackman window
6 periods long whose zeros fall on the valleys), and pulse + noise synthesis (minimum-phase pulses at the new F0 with
fractional placement, white noise shaped by envelope x aperiodicity). Only moved voiced parts are rebuilt (30 ms
margin, 10 ms crossfade inside the rebuilt part); everything else is the input bit for bit. Level matched to the
input over 60 ms. Code: `mspitch/dsp/src/WorldShifter.cpp`; tests: `mspitch/tests/test_world.cpp`.

### Bugs found while measuring (each measured before / after)
- Envelope "dust" where the input has nothing (above a low-pass): through the minimum phase it changed every pulse's
  phase - period-to-period difference -20 dB, HNR 24 dB on a perfectly periodic tone. Floor 60 dB under the
  envelope's peak: HNR 39.8 dB (input 40).
- Aperiodicity floor -30 dB added noise to clean voices: floor -50 dB (HNR on the tone 29 -> 37.8 dB).
- Bands with no harmonic (high voices) counted as fully noisy: such bands now take their neighbours' value.
- The HNR measure itself used whole-sample lags only: it counted a period that is not a whole number of samples as
  noise (more so for bright sounds). It now refines the peak between samples (a parabola). Path B's numbers
  change too (e.g. stable voice input 31.9 -> 38.6 dB): the old STAGE2B numbers were measured with the old method.

## Synthetic voices (`/tmp/mspb/mspitch_bench`, same signals and metrics as path B)
pitch shift, path A (WORLD-type) and path B (PSOLA): pitch error of the render (pYIN 40 - 2600 Hz), level, formants
(formant error = RMS dB of the harmonics against the voice's true envelope; input = the measuring floor)

| signal | shift c | path | median c | p95 c | level dB | voiced kept | formant err dB: input / render / resampled | HNR dB: input / render |
|---|---|---|---|---|---|---|---|---|
| stable-microtonal | -2400 | A | 0.03 | 0.10 | +0.12 | 97.4% | 0.46 / 1.45 / 8.17 | 38.6 / 36.4 |
| stable-microtonal | -2400 | B | 0.02 | 0.09 | +0.52 | 96.8% | 0.46 / 2.40 / 8.17 | 38.6 / 36.6 |
| stable-microtonal | -1900 | A | 0.04 | 0.11 | +0.08 | 98.2% | 0.46 / 1.47 / 7.38 | 38.6 / 35.8 |
| stable-microtonal | -1900 | B | 0.03 | 0.11 | +0.20 | 98.0% | 0.46 / 2.23 / 7.38 | 38.6 / 35.7 |
| stable-microtonal | -1200 | A | 0.05 | 0.22 | +0.03 | 99.4% | 0.46 / 1.44 / 5.52 | 38.6 / 37.4 |
| stable-microtonal | -1200 | B | 0.04 | 0.19 | +0.07 | 98.7% | 0.46 / 1.88 / 5.52 | 38.6 / 37.6 |
| stable-microtonal | -700 | A | 0.09 | 0.26 | +0.01 | 99.9% | 0.46 / 1.51 / 4.36 | 38.6 / 35.9 |
| stable-microtonal | -700 | B | 0.06 | 0.24 | +0.04 | 99.6% | 0.46 / 2.14 / 4.36 | 38.6 / 36.0 |
| stable-microtonal | -300 | A | 0.08 | 0.37 | -0.00 | 100.0% | 0.46 / 1.60 / 2.98 | 38.6 / 36.3 |
| stable-microtonal | -300 | B | 0.07 | 0.36 | +0.03 | 99.5% | 0.46 / 1.64 / 2.98 | 38.6 / 36.5 |
| stable-microtonal | +300 | A | 0.13 | 0.26 | -0.02 | 100.0% | 0.46 / 1.51 / 3.10 | 38.6 / 35.6 |
| stable-microtonal | +300 | B | 0.11 | 0.22 | -0.00 | 100.0% | 0.46 / 1.65 / 3.10 | 38.6 / 35.7 |
| stable-microtonal | +700 | A | 0.13 | 0.71 | -0.03 | 100.0% | 0.46 / 1.45 / 4.69 | 38.6 / 35.3 |
| stable-microtonal | +700 | B | 0.10 | 0.63 | +0.00 | 100.0% | 0.46 / 1.80 / 4.69 | 38.6 / 35.5 |
| stable-microtonal | +1200 | A | 0.25 | 0.51 | -0.05 | 100.0% | 0.46 / 0.69 / 5.83 | 38.6 / 35.2 |
| stable-microtonal | +1200 | B | 0.22 | 0.47 | -0.01 | 100.0% | 0.46 / 0.36 / 5.83 | 38.6 / 35.3 |
| stable-microtonal | +1900 | A | 0.39 | 1.88 | -0.06 | 100.0% | 0.46 / 0.50 / 7.12 | 38.6 / 33.4 |
| stable-microtonal | +1900 | B | 0.38 | 1.57 | -0.00 | 100.0% | 0.46 / 0.35 / 7.12 | 38.6 / 32.9 |
| stable-microtonal | +2400 | A | 0.71 | 4.05 | -0.03 | 100.0% | 0.46 / 0.45 / 7.49 | 38.6 / 32.7 |
| stable-microtonal | +2400 | B | 0.65 | 3.37 | -0.95 | 100.0% | 0.46 / 0.27 / 7.49 | 38.6 / 31.1 |
| low-male | -700 | A | 0.06 | 0.66 | +0.05 | 98.6% | 0.43 / 0.71 / 5.29 | 40.0 / 38.9 |
| low-male | -700 | B | 0.01 | 0.05 | +0.36 | 99.2% | 0.43 / 1.02 / 5.29 | 40.0 / 35.1 |
| low-male | -300 | A | 0.06 | 0.61 | +0.04 | 99.0% | 0.43 / 0.69 / 2.91 | 40.0 / 39.2 |
| low-male | -300 | B | 0.01 | 0.05 | +0.22 | 99.5% | 0.43 / 0.74 / 2.91 | 40.0 / 38.9 |
| low-male | +300 | A | 0.06 | 0.73 | -0.01 | 99.7% | 0.43 / 0.78 / 3.04 | 40.0 / 39.0 |
| low-male | +300 | B | 0.01 | 0.06 | -0.02 | 100.0% | 0.43 / 0.76 / 3.04 | 40.0 / 39.2 |
| low-male | +700 | A | 0.07 | 0.60 | -0.05 | 99.9% | 0.43 / 0.61 / 5.29 | 40.0 / 39.1 |
| low-male | +700 | B | 0.02 | 0.05 | -0.03 | 100.0% | 0.43 / 0.63 / 5.29 | 40.0 / 37.4 |
| low-male | +1200 | A | 0.08 | 0.65 | -0.07 | 99.9% | 0.43 / 0.56 / 7.60 | 40.0 / 39.3 |
| low-male | +1200 | B | 0.03 | 0.12 | -0.05 | 99.7% | 0.43 / 0.45 / 7.60 | 40.0 / 35.9 |
| low-male | +1900 | A | 0.09 | 0.57 | -0.08 | 100.0% | 0.43 / 0.36 / 7.34 | 40.0 / 39.5 |
| low-male | +1900 | B | 0.06 | 0.16 | -0.05 | 99.7% | 0.43 / 0.38 / 7.34 | 40.0 / 37.4 |
| low-male | +2400 | A | 0.13 | 0.66 | -0.10 | 100.0% | 0.43 / 0.44 / 5.57 | 40.0 / 39.7 |
| low-male | +2400 | B | 0.11 | 0.39 | -0.07 | 99.8% | 0.43 / 0.45 / 5.57 | 40.0 / 38.1 |
| high | -2400 | A | 0.13 | 0.34 | +0.08 | 98.4% | 0.44 / 2.44 / 8.14 | 32.1 / 31.0 |
| high | -2400 | B | 0.11 | 0.25 | +0.12 | 97.9% | 0.44 / 3.04 / 8.14 | 32.1 / 29.6 |
| high | -1900 | A | 0.20 | 0.31 | +0.03 | 99.3% | 0.44 / 2.46 / 7.88 | 32.1 / 33.1 |
| high | -1900 | B | 0.10 | 0.31 | +0.06 | 99.2% | 0.44 / 2.91 / 7.88 | 32.1 / 31.1 |
| high | -1200 | A | 0.45 | 0.59 | -0.00 | 100.0% | 0.44 / 2.20 / 6.09 | 32.1 / 30.3 |
| high | -1200 | B | 0.30 | 0.55 | +0.00 | 100.0% | 0.44 / 2.73 / 6.09 | 32.1 / 30.3 |
| high | -700 | A | 0.32 | 0.84 | -0.01 | 100.0% | 0.44 / 2.46 / 4.57 | 32.1 / 32.0 |
| high | -700 | B | 0.24 | 0.63 | +0.00 | 100.0% | 0.44 / 2.38 / 4.57 | 32.1 / 30.9 |
| high | -300 | A | 0.36 | 0.54 | -0.02 | 100.0% | 0.44 / 2.29 / 3.48 | 32.1 / 35.2 |
| high | -300 | B | 0.23 | 0.51 | +0.00 | 100.0% | 0.44 / 2.48 / 3.48 | 32.1 / 33.0 |
| high | +300 | A | 0.63 | 1.62 | -0.07 | 100.0% | 0.44 / 2.61 / 3.45 | 32.1 / 36.7 |
| high | +300 | B | 0.56 | 1.29 | -0.01 | 100.0% | 0.44 / 2.86 / 3.45 | 32.1 / 35.6 |
| high | +700 | A | 0.86 | 1.78 | -0.06 | 100.0% | 0.44 / 1.81 / 4.29 | 32.1 / 31.1 |
| high | +700 | B | 0.69 | 1.66 | -0.04 | 100.0% | 0.44 / 2.07 / 4.29 | 32.1 / 30.1 |
| high | +1200 | A | 1.20 | 4.86 | -0.04 | 100.0% | 0.44 / 0.86 / 5.22 | 32.1 / 30.8 |
| high | +1200 | B | 0.93 | 3.75 | -0.27 | 100.0% | 0.44 / 0.27 / 5.22 | 32.1 / 27.1 |
| vibrato | -2400 | A | 1.92 | 8.71 | +0.05 | 98.9% | 0.53 / 1.52 / 8.12 | 18.8 / 9.9 |
| vibrato | -2400 | B | 1.45 | 9.30 | +0.43 | 98.5% | 0.53 / 2.42 / 8.12 | 18.8 / 8.9 |
| vibrato | -1900 | A | 1.65 | 7.18 | +0.03 | 99.4% | 0.53 / 1.48 / 7.41 | 18.8 / 11.8 |
| vibrato | -1900 | B | 1.28 | 7.52 | +0.06 | 99.0% | 0.53 / 2.45 / 7.41 | 18.8 / 10.8 |
| vibrato | -1200 | A | 1.68 | 6.47 | +0.01 | 99.9% | 0.53 / 1.40 / 5.50 | 18.8 / 14.6 |
| vibrato | -1200 | B | 1.03 | 4.57 | +0.05 | 99.3% | 0.53 / 2.04 / 5.50 | 18.8 / 14.0 |
| vibrato | -700 | A | 1.66 | 6.18 | -0.01 | 100.0% | 0.53 / 1.24 / 4.79 | 18.8 / 16.8 |
| vibrato | -700 | B | 0.98 | 3.78 | +0.03 | 99.6% | 0.53 / 1.82 / 4.79 | 18.8 / 16.2 |
| vibrato | -300 | A | 1.56 | 6.33 | -0.01 | 100.0% | 0.53 / 1.53 / 2.58 | 18.8 / 18.3 |
| vibrato | -300 | B | 0.89 | 3.94 | +0.02 | 99.8% | 0.53 / 1.81 / 2.58 | 18.8 / 17.8 |
| vibrato | +300 | A | 1.63 | 6.21 | -0.01 | 100.0% | 0.53 / 1.83 / 2.97 | 18.8 / 20.6 |
| vibrato | +300 | B | 0.93 | 3.89 | +0.00 | 99.9% | 0.53 / 1.80 / 2.97 | 18.8 / 19.8 |
| vibrato | +700 | A | 1.61 | 6.20 | -0.02 | 100.0% | 0.53 / 1.24 / 4.57 | 18.8 / 22.2 |
| vibrato | +700 | B | 0.89 | 3.77 | -0.00 | 100.0% | 0.53 / 1.67 / 4.57 | 18.8 / 21.4 |
| vibrato | +1200 | A | 1.50 | 6.15 | -0.03 | 100.0% | 0.53 / 0.86 / 6.80 | 18.8 / 25.6 |
| vibrato | +1200 | B | 0.88 | 3.80 | -0.01 | 100.0% | 0.53 / 0.52 / 6.80 | 18.8 / 24.7 |
| vibrato | +1900 | A | 1.59 | 6.55 | -0.03 | 100.0% | 0.53 / 0.70 / 6.52 | 18.8 / 25.6 |
| vibrato | +1900 | B | 1.04 | 4.28 | -0.00 | 100.0% | 0.53 / 0.46 / 6.52 | 18.8 / 24.2 |
| vibrato | +2400 | A | 2.14 | 6.48 | -0.02 | 100.0% | 0.53 / 0.34 / 0.00 | 18.8 / 25.8 |
| vibrato | +2400 | B | 1.43 | 4.28 | -0.75 | 100.0% | 0.53 / 0.39 / 0.00 | 18.8 / 23.2 |
| noise-snr20 | -2400 | A | 0.12 | 0.36 | +0.12 | 97.4% | 0.48 / 1.47 / 8.16 | 19.9 / 22.4 |
| noise-snr20 | -2400 | B | 0.25 | 1.38 | +0.50 | 96.8% | 0.48 / 2.45 / 8.16 | 19.9 / 20.8 |
| noise-snr20 | -1900 | A | 0.13 | 0.38 | +0.07 | 98.6% | 0.48 / 1.48 / 7.38 | 19.9 / 22.3 |
| noise-snr20 | -1900 | B | 0.23 | 1.63 | +0.18 | 97.7% | 0.48 / 2.30 / 7.38 | 19.9 / 20.1 |
| noise-snr20 | -1200 | A | 0.15 | 0.46 | +0.03 | 99.5% | 0.48 / 1.44 / 5.52 | 19.9 / 23.1 |
| noise-snr20 | -1200 | B | 0.24 | 1.40 | +0.07 | 98.5% | 0.48 / 1.98 / 5.52 | 19.9 / 19.9 |
| noise-snr20 | -700 | A | 0.23 | 0.53 | -0.01 | 100.0% | 0.48 / 1.51 / 4.36 | 19.9 / 23.3 |
| noise-snr20 | -700 | B | 0.25 | 1.42 | +0.07 | 98.8% | 0.48 / 2.01 / 4.36 | 19.9 / 19.2 |
| noise-snr20 | -300 | A | 0.25 | 0.66 | -0.02 | 100.0% | 0.48 / 1.60 / 2.98 | 19.9 / 23.5 |
| noise-snr20 | -300 | B | 0.25 | 1.58 | +0.03 | 99.3% | 0.48 / 1.94 / 2.98 | 19.9 / 19.5 |
| noise-snr20 | +300 | A | 0.36 | 0.70 | -0.03 | 100.0% | 0.48 / 1.51 / 3.10 | 19.9 / 23.6 |
| noise-snr20 | +300 | B | 0.25 | 1.42 | -0.01 | 99.6% | 0.48 / 1.84 / 3.10 | 19.9 / 20.6 |
| noise-snr20 | +700 | A | 0.40 | 1.09 | -0.03 | 100.0% | 0.48 / 1.45 / 4.70 | 19.9 / 23.9 |
| noise-snr20 | +700 | B | 0.31 | 1.43 | -0.01 | 99.7% | 0.48 / 2.01 / 4.70 | 19.9 / 21.2 |
| noise-snr20 | +1200 | A | 0.59 | 1.24 | -0.03 | 100.0% | 0.48 / 0.72 / 5.84 | 19.9 / 25.3 |
| noise-snr20 | +1200 | B | 0.61 | 1.53 | -0.02 | 99.8% | 0.48 / 0.40 / 5.84 | 19.9 / 22.9 |
| noise-snr20 | +1900 | A | 0.94 | 2.44 | -0.03 | 100.0% | 0.48 / 0.51 / 7.13 | 19.9 / 23.7 |
| noise-snr20 | +1900 | B | 0.80 | 2.41 | -0.03 | 99.9% | 0.48 / 0.43 / 7.13 | 19.9 / 21.5 |
| noise-snr20 | +2400 | A | 1.50 | 4.96 | -0.02 | 100.0% | 0.48 / 0.50 / 7.61 | 19.9 / 22.5 |
| noise-snr20 | +2400 | B | 1.36 | 4.65 | -0.87 | 99.8% | 0.48 / 0.30 / 7.61 | 19.9 / 19.5 |
| noise-snr10 | -2400 | A | 0.36 | 1.11 | +0.08 | 97.8% | 0.65 / 1.60 / 8.18 | 10.0 / 12.7 |
| noise-snr10 | -2400 | B | 0.77 | 2.36 | +0.45 | 97.4% | 0.65 / 2.65 / 8.18 | 10.0 / 11.8 |
| noise-snr10 | -1900 | A | 0.40 | 1.22 | +0.05 | 98.9% | 0.65 / 1.58 / 7.41 | 10.0 / 12.7 |
| noise-snr10 | -1900 | B | 0.79 | 2.36 | +0.15 | 98.2% | 0.65 / 2.41 / 7.41 | 10.0 / 11.1 |
| noise-snr10 | -1200 | A | 0.48 | 1.46 | +0.01 | 99.9% | 0.65 / 1.52 / 5.56 | 10.0 / 13.5 |
| noise-snr10 | -1200 | B | 0.85 | 2.48 | +0.04 | 99.2% | 0.65 / 2.04 / 5.56 | 10.0 / 10.4 |
| noise-snr10 | -700 | A | 0.62 | 1.64 | +0.01 | 100.0% | 0.65 / 1.57 / 4.38 | 10.0 / 13.8 |
| noise-snr10 | -700 | B | 0.89 | 2.64 | +0.04 | 99.3% | 0.65 / 1.81 / 4.38 | 10.0 / 9.8 |
| noise-snr10 | -300 | A | 0.74 | 1.93 | +0.01 | 100.0% | 0.65 / 1.68 / 3.01 | 10.0 / 14.0 |
| noise-snr10 | -300 | B | 0.83 | 2.49 | +0.01 | 99.9% | 0.65 / 1.73 / 3.01 | 10.0 / 10.3 |
| noise-snr10 | +300 | A | 1.12 | 2.13 | +0.00 | 100.0% | 0.65 / 1.55 / 3.12 | 10.0 / 14.1 |
| noise-snr10 | +300 | B | 0.81 | 2.36 | -0.01 | 99.9% | 0.65 / 1.56 / 3.12 | 10.0 / 11.8 |
| noise-snr10 | +700 | A | 1.30 | 2.78 | -0.00 | 100.0% | 0.65 / 1.51 / 4.70 | 10.0 / 14.3 |
| noise-snr10 | +700 | B | 0.94 | 2.78 | -0.02 | 100.0% | 0.65 / 1.64 / 4.70 | 10.0 / 12.4 |
| noise-snr10 | +1200 | A | 1.48 | 3.34 | -0.00 | 100.0% | 0.65 / 0.82 / 5.84 | 10.0 / 15.8 |
| noise-snr10 | +1200 | B | 1.41 | 3.58 | -0.02 | 100.0% | 0.65 / 0.59 / 5.84 | 10.0 / 14.1 |
| noise-snr10 | +1900 | A | 2.91 | 1201.67 | -0.00 | 99.9% | 0.65 / 8.95 / 7.15 | 10.0 / 14.3 |
| noise-snr10 | +1900 | B | 2.26 | 5.47 | -0.02 | 99.9% | 0.65 / 0.59 / 7.15 | 10.0 / 12.8 |
| noise-snr10 | +2400 | A | 5.81 | 1901.94 | +0.02 | 99.4% | 0.65 / 12.97 / 14.09 | 10.0 / 13.4 |
| noise-snr10 | +2400 | B | 3.79 | 8.52 | -0.36 | 99.9% | 0.65 / 0.53 / 14.09 | 10.0 / 11.4 |

speed: A (WORLD-type) 10x real time, B (PSOLA) 318x real time (one core)

Reading: A keeps the formants better when lowering (1.4-1.6 dB against B's 1.9-2.4 dB), B slightly better when
raising an octave or more. Pitch accuracy is under 1.5 cents median for both on clean voices. A fails on a very
noisy input (10 dB SNR) moved +1900 c or more (octave errors in the render, formant error 9-13 dB); B does not.
A is about 30x slower (still faster than real time on one core).

## The user's own vocals (6 songs held out of every training: 031-036; one 7 s phrase each)
HNR of the render minus HNR of the original (the same measure; higher = more periodic, not automatically better):

| edit | A | B |
|---|---|---|
| tune (every note onto the nearest 12-TET note, vibrato kept) | +1.8 dB | -0.4 dB |
| +300 c | +2.5 dB | +0.3 dB |
| -500 c | +0.1 dB | -2.1 dB |

A comes out cleaner than the original (it rebuilds the noise from the measured aperiodicity); B keeps the original
grain but loses some periodicity when lowering. Which one sounds more natural is for the ears: the blind test.

## The blind test
18 pairs (6 phrases x tune / +3 / -5), each X/Y = A/B in a fixed random order, with the original to compare.
Page: the private artifact "Pitch ko'r test" (answers are stored with it; Claude reads them).
Tool that made the pairs: `mspitch/tools/mspitch_abtest.cpp` (`build_abtest.sh` builds it with g++ only).
In the app: Pitch tab > click the status line > Sound engine: B (PSOLA, default) / A (WORLD-type, being tested).

## Result of the blind test (the user, 2026-11-07, 18 pairs, headphones)

| edit | A preferred | B preferred | no difference |
|---|---|---|---|
| tune | 3 | 1 | 2 |
| +300 c | 5 | 0 | 1 |
| -500 c | 4 | 0 | 2 |
| **all** | **12** | **1** | **5** |

What the user heard in the worse version (tags, one pair can have several): clicks / breaks 11, noise / hiss 7,
timbre changed 6, robotic / metallic 4. In the 12 pairs where B lost, "clicks / breaks" was ticked in 9.
Two songs (035, 036) gave mostly "no difference".

**Decision: path A is the default sound engine** (Pitch tab > status line > Sound engine; B stays selectable).
Next for A: its weak case (very noisy input moved +1900 c or more) and speed; for B (if kept): the clicks heard on
real vocals.

Note (the user, 16:05): 035 is not a voice but the reverb return track of a song (sent by mistake). Its three pairs
were all "no difference" - nothing to judge there. Without 035: A 12, B 1, no difference 2 (15 pairs).
