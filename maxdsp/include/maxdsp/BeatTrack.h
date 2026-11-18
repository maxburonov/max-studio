#pragma once
// Beat tracking for Grid to Audio (user 2026-11-19 01:16: the first version's greedy line-by-line search "found the
// tempo wrong" on a real drum recording: 45 - 202 BPM). Ours, from the published method (D. Ellis, "Beat Tracking by
// Dynamic Programming", J. New Music Research 2007): an onset-strength envelope (spectral flux of log magnitudes), the
// beat period from its autocorrelation weighted toward the expected tempo, then the beat times that best agree with the
// onsets AND keep a steady-ish spacing (dynamic programming over every frame - one wrong hit cannot throw it off).
// Standard C++20, no JUCE.
#include <vector>

namespace maxdsp::beat
{
    struct Envelope
    {
        double fps = 0;                // frames per second
        double offset = 0;             // seconds: a frame's onset sits at the middle of its window, not its start
        std::vector<float> v;          // onset strength per frame (>= 0, unit standard deviation)
        double timeOf (double frame) const { return frame / fps + offset; }
    };

    // spectral flux: 2048-sample frames (Hann), hop 1/4 of that... at 44.1 / 48 kHz about 11.6 / 10.7 ms; bins up to 8 kHz
    Envelope onsetEnvelope (const float* mono, size_t numSamples, double sampleRate);

    // the beat period (seconds) between minSec and maxSec, preferring the one near preferSec (0 = no preference)
    double beatPeriod (const Envelope& env, double minSec, double maxSec, double preferSec);

    // the beat times (seconds) for that period; tightness: how much the spacing may bend (100 = Ellis's default feel)
    std::vector<double> track (const Envelope& env, double periodSec, double tightness = 100.0);

    // the strongest onset frame's time between a and b (seconds), or -1 when the envelope there is flat (no onset)
    double strongestOnset (const Envelope& env, double a, double b, float minStrength = 0.5f);
}
