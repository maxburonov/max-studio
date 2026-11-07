#pragma once
// How good a pitch-shifted render is, measured against the input (stage 2b; used by the tests and mspitch_bench).
//
//  - pitch: the render is analysed again with pYIN; on frames voiced in both (and away from voicing edges) the error
//    is |render cents - (input cents + the shift asked for)|
//  - level: the RMS of the voiced frames, render vs input (dB)
//  - spectral envelope: the average log spectrum of the voiced frames, cepstrally smoothed (formants, not harmonics),
//    compared between render and input between 150 Hz and 5 kHz after removing the overall level: the RMS difference
//    in dB. A shifter that keeps the formants stays small; plain resampling moves the formants and scores high.
#include "mspitch/analysis/PYin.h"
#include <functional>
#include <vector>

namespace mspitch
{
    struct ShiftQuality
    {
        int frames = 0;                 // frames compared
        double medianCents = 0, p95Cents = 0;
        double levelDb = 0;             // render - input
        double envelopeDb = 0;          // RMS envelope difference
        double voicedKept = 0;          // share of the input's voiced frames still voiced in the render
    };

    // average log-magnitude envelope (dB per FFT bin, fftSize / 2 + 1 bins) of the voiced frames of a signal
    std::vector<double> averageEnvelopeDb (const Signal& s, const F0Track& track, int fftSize = 2048, double lifterSeconds = 0.0006);
    double envelopeDistanceDb (const std::vector<double>& a, const std::vector<double>& b, double sampleRate, int fftSize = 2048,
                               double loHz = 150.0, double hiHz = 5000.0);

    // how far the harmonics of a signal lie from a known spectral envelope (dB): on steady voiced frames each harmonic
    // up to `hiHz` is read from the spectrum and compared with envelopeDb(f); the frame's mean offset is removed; the
    // result is the RMS over all harmonics. Formants kept = small; formants moved with the pitch = large.
    double harmonicEnvelopeErrorDb (const Signal& s, const F0Track& track, const std::function<double (double)>& envelopeDb, double hiHz = 4000.0,
                                     int maxHarmonic = 1000);

    // harmonics-to-noise ratio (dB), the mean over steady voiced frames: the normalised autocorrelation r at one
    // period (40 ms window), HNR = 10 log10 (r / (1 - r)), at most 40 dB. A render that keeps the voice's breath /
    // noise stays near the input's; a "buzzy", too clean render goes up.
    double meanHnrDb (const Signal& s, const F0Track& track);

    // `shiftCents` per input frame (the input track's hops); the render must have the input's length and rate
    ShiftQuality measureShift (const Signal& input, const F0Track& inputTrack, const Signal& render,
                               const std::vector<double>& shiftCents, const PYinParams& params = {});
}
