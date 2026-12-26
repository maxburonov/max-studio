#pragma once
// A compressor model with every knob the measured references need, so each Max Comp character can be fitted to its
// reference (Plugin Lab renders) by a null test and then carried over 1 to 1. Standard C++ only (reused by V2).
// Signal: sidechain high-pass -> detector (peak, or RMS over rmsMs; stereo linked) -> static curve (threshold, ratio,
// soft knee) -> two-stage smoothing (fast attack / release, a slow stage, program-dependent release) -> gain ->
// colour (input drive into a polynomial with 2nd and 3rd harmonics, DC removed) -> a gentle tone tilt -> make-up ->
// output -> mix.
#include <array>
#include <atomic>
#include "Adaa.h"

namespace maxdsp
{
    class CompModel
    {
    public:
        struct Params
        {
            double thresholdDb = -20.0, ratio = 4.0, kneeDb = 6.0;
            double attackMs = 5.0, releaseMs = 150.0;
            double slowAttackMs = 0.0, slowReleaseMs = 0.0;       // 0 = no slow stage
            double programRelease = 0.0;                          // 0..1: release slows after long reduction
            double rmsMs = 0.0;                                   // 0 = peak
            double scHz = 0.0;                                    // sidechain high-pass, 0 = off
            double h2 = 0.0, h3 = 0.0;                            // harmonic amounts (at full scale)
            double colourGrDb = 10.0;                             // the colour grows with reduction up to this
            double lowShelfDb = 0.0, highShelfDb = 0.0;           // tone tilt (at 100 Hz / 8 kHz)
            double makeupDb = 0.0, outputDb = 0.0, mix = 1.0;
            double inputDb = 0.0;                                 // into the whole unit (the 1176-type "input")
            // (299) long memory: a slow extra reduction that grows over seconds while the rms level stays above memThresholdDb
            // (measured on the rack's FG-116 Modern / Vintage: -0.3 dB -> -1.8 dB over 6 s of a steady vocal). 0 = off
            double memAmount = 0.0;                               // dB of reduction per dB above memThresholdDb
            double memThresholdDb = -30.0, memAttackMs = 3000.0, memReleaseMs = 3000.0, memMaxDb = 6.0;
            // (299) input-stage saturation: x -> tanh (k x) / k after the input gain (heavy Input on the FET / Monster / U73b
            // modules distorts far more than the reduction-driven colour). 0 = off; k = inSat (1 = clips around 0 dBFS)
            double inSat = 0.0, inSatAsym = 0.0;
            double rmsShare = 1.0;                                // (2026-12-26, c8-1) between the peak (0) and that rms (1): a rack knob between a peak and an rms setting
        };

        // fitted by a null test to Plugin Lab renders of each reference at its default (vocal, 1 kHz level steps,
        // attack / release, sweep; tools/compfit). Residual under the reference render, vocal / levels / attack-release
        // / sweep, and the level steps' rms error:
        //   fet  <- UADx 1176 FET:     -24.7 / -28.3 / -32.1 / -17.1 dB, 0.18 dB
        //   opto <- UADx LA-2A Gray:   -26.7 / -32.9 / -31.8 / -15.7 dB, 0.07 dB
        //   bus  <- bx_townhouse Buss: -27.6 / -34.3 / -39.0 / -22.8 dB, 0.22 dB
        enum class Reference { fet, opto, bus };
        static Params reference (Reference r)
        {
            Params p;
            auto put = [&p] (std::array<double, 17> v)
            {
                p.inputDb = v[0]; p.thresholdDb = v[1]; p.ratio = v[2]; p.kneeDb = v[3]; p.attackMs = v[4]; p.releaseMs = v[5];
                p.slowAttackMs = v[6]; p.slowReleaseMs = v[7]; p.programRelease = v[8]; p.rmsMs = v[9]; p.scHz = v[10];
                p.h2 = v[11]; p.h3 = v[12]; p.colourGrDb = v[13]; p.lowShelfDb = v[14]; p.highShelfDb = v[15]; p.makeupDb = v[16];
            };
            switch (r)
            {
                case Reference::fet:  put ({ -2.858, -17.14, 4.118, 10.16, 1.472, 298.1, 41.79, 673.3, 0.3671, 0.0, 5.236, 0.3385, 0.07791, 10.92, -1.047, 0.4127, 0.5204 }); break;
                case Reference::opto: put ({ 3.434, -8.776, 4.347, 9.262, 2.572, 162.3, 28.43, 448.1, 0.2027, 0.5102, 17.93, 0.2157, 0.1638, 12.31, 0.4095, -1.159, 1.599 }); break;
                case Reference::bus:  put ({ 1.808, -9.903, 1.784, 5.289, 2.744, 341.9, 72.64, 268.9, 0.735, 1.367, 10.92, 0.1977, 0.05842, 13.36, -0.1578, -0.1416, 0.3746 }); break;
            }
            return p;
        }

        void prepare (double sampleRate);
        void set (const Params& p);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        std::atomic<float> grDb { 0.0f };
        void setGlide (bool on) { glide = on; }              // (2026-12-26, app6-7) input and output gain move in 20 ms, not per block

    private:
        bool glide = false; double inGS = -1, outGS = -1;      // (< 0: starts at the target)
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        Params p;
        double sr = 48000.0;
        Bq hp, lowSh, highSh;
        double ms = 0, grF = 0, grS = 0, longGr = 0, dc[2] {}, dcIn[2] {}, memMs = 0, memGr = 0;
        TanhResidualAdaa inSatAdaa[2];           // (2026-11-14, review AE7) input saturation, band-limited
        void design();
    };
}
