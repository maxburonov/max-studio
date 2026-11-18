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

    // a finer envelope for placing lines on hits: 1024-sample frames (2048 above 60 kHz), hop 1/8 (2.9 ms at 44.1 kHz),
    // flux of the bins below maxHz, minus its running mean (~0.3 s), kept >= 0 (not rescaled)
    Envelope fineEnvelope (const float* mono, size_t numSamples, double sampleRate, double maxHz = 8000.0);

    // the beat period (seconds) between minSec and maxSec, preferring the one near preferSec (0 = no preference)
    double beatPeriod (const Envelope& env, double minSec, double maxSec, double preferSec);

    // the beat times (seconds) for that period; tightness: how much the spacing may bend (100 = Ellis's default feel)
    std::vector<double> track (const Envelope& env, double periodSec, double tightness = 100.0);

    // the strongest onset frame's time between a and b (seconds), or -1 when the envelope there is flat (no onset)
    double strongestOnset (const Envelope& env, double a, double b, float minStrength = 0.5f);

    // the envelope's value below which this fraction (0..1) of its frames lie
    float percentile (const Envelope& env, double q);

    // the steady period near approxSec (within +-range, e.g. 0.03 = 3 %) under which the onsets fold sharpest when the
    // clip is cut into pieces of groupBeats periods and laid on top of each other; sharpness (mean square of the
    // normalised fold) returned through sharpnessOut
    double foldPeriod (const Envelope& fine, double approxSec, int groupBeats = 4, double range = 0.03, double* sharpnessOut = nullptr);

    // each time moves to the strongest onset within +-windowSec when that onset is over minStrength; the others stay
    std::vector<double> snap (const Envelope& fine, const std::vector<double>& times, double windowSec, float minStrength, int* snappedOut = nullptr);

    // the beats of a whole recording (user 2026-11-19 01:24: the DP alone wobbled +-20 ms around a steady loop and put
    // one beat 44 ms before its hit). The DP gives the beats' shape; when one steady tempo explains them (no beat
    // more than 8 % of a beat off the straight line through them) the lines become that straight grid, its tempo
    // from the sharpest fold; then every line goes onto its hit within +-40 ms.
    // a hit for placing lines: the fine envelope over this percentile of its frames
    constexpr double hitPercentile = 0.85;

    struct Beats
    {
        std::vector<double> beats;       // seconds, from the start of the audio
        std::vector<double> backbone;    // the same before they were snapped (the straight grid or the DP beats)
        double periodSec = 0;            // the steady period (or the DP's)
        bool steady = false;
        int snapped = 0;
        double medianShiftMs = 0;
    };
    Beats placeBeats (const float* mono, size_t numSamples, double sampleRate, double preferPeriodSec = 0.0);

    // the bar's first beat: which of every groupBeats beats has the most low end (kick) on it (0..groupBeats-1);
    // the strength per position through strengthOut
    int lowEndDownbeat (const float* mono, size_t numSamples, double sampleRate, const std::vector<double>& beats, int groupBeats,
                        std::vector<double>* strengthOut = nullptr);

    // the lines between two beats: `parts` equal pieces, each inner line moved onto a hit within +-windowSec (a limping
    // 8th / 16th keeps its limp)
    std::vector<double> subdivide (const Envelope& fine, const std::vector<double>& beats, int parts, double windowSec, float minStrength);
}
