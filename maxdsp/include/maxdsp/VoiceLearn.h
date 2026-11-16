#pragma once
// Max Voice: what the chain sets after listening to a voice, and its EQ module - fitted to Plugin Lab runs 3 / 4
// (docs/maxvoice/lab4.md, tools/maxvoice/lab4/). Ours: only the measured behaviour is taken, no code of the reference.
//
// Rules (19 voices of run 3, the values the reference itself set after hearing each one):
//   input gain  = -21.2 dB - integrated loudness (BS.1770, gated) of the first 8 s       rms error 1.0 dB (max 3.3)
//   low cut     = min (140 Hz, 0.785 x the 10th percentile of the sung pitch)           rms error 2.5 Hz (max 8.6)
// EQ module (run 4: the EQ alone, after listening, against all modules off; Vocal 1 / 2 / 6):
//   low cut     = 8th order (two 4th-order Butterworth high-passes) at 0.9515 x the low-cut value
//   bell        = -2.8 dB, Q = 1.213 x the set Q (3.0 -> 3.64) at the learnt frequency
//   null under the reference's EQ-alone render: -35.4 / -34.5 / -27.1 dB (do nothing +2.6 / +4.0 / +2.1 dB)
// Not found yet: how the bell frequency is chosen (1/6-octave grid 2715..8621 Hz; the best spectral rule tried picks
// 11 of 19), the low / high shelf and bell 1 frequencies; the bell is dynamic in the reference (range -3 dB) and
// static here.
#include <cmath>
#include <vector>

namespace maxdsp
{
    namespace voicelearn
    {
        // BS.1770 integrated loudness (K-weighted, 400 ms blocks, absolute -70 and relative -10 gates) of the first
        // `seconds` of a mono signal; -100 when there is nothing above the gate
        double loudnessFirst (const float* mono, int n, double sampleRate, double seconds = 8.0);
        inline double inputGainDb (double loudnessLufs) { return loudnessLufs <= -70.0 ? 0.0 : -21.2 - loudnessLufs; }
        inline double lowCutHz (double pitchP10Hz)       { return pitchP10Hz > 0 ? std::fmin (140.0, 0.785 * pitchP10Hz) : 140.0; }
    }

    // the EQ module: learnt low cut (8th order) + the learnt bell. Stereo, no allocation in process().
    class VoiceEq
    {
    public:
        void prepare (double sampleRate);
        void set (double lowCutHz, double bellHz, double bellQ = 3.0, double bellDb = -2.8);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);

    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        double sr = 48000.0, cutHz = 120.0, bHz = 3000.0, bQ = 3.0, bDb = -2.8;
        Bq hp[4], bell;
    };
}
