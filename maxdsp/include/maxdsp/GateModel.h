#pragma once
// Max Virtual Mix Rack gate (299): a downward expander fitted to Plugin Lab measurements of the reference rack's gates
// (tools/gatefit). Our own design: a peak detector with its own fall time feeds a static curve
//   gr = min (range, (threshold - level) * (ratio - 1))   with a soft knee,
// the gain then opens with the attack time and closes, after a hold, with the release - in dB per ms (linear in dB),
// exponential, or a mix of the two (the release slope). Sidechain high-pass / low-pass (2nd order) shape the detector.
// (2026-11-12) sidechain filters of order 4, and a transient detector for the drum gate.
// Standard C++ only.
#include <atomic>

namespace maxdsp
{
    class GateModel
    {
    public:
        struct Params
        {
            double thresholdDb = -36.0, ratio = 4.0, rangeDb = 20.0, kneeDb = 2.0;
            double attackMs = 1.0, holdMs = 0.0, releaseMs = 500.0;
            double releaseLin = 0.5;      // 0 = exponential, 1 = linear in dB (the "release slope")
            double detFallMs = 10.0;      // the peak detector's fall time
            double scHpHz = 0.0, scLpHz = 0.0;   // 0 = off
            double gainDb = 0.0;
            int scOrder = 2;              // 2 or 4 (Butterworth): the sidechain filters' slope
            // transient detector (the drum gate): the level the curve sees is mixed with how far a fast envelope stands
            // above a slow one - transWeight 1 = only transients open the gate (a steady tone stays shut, as measured)
            double transWeight = 0.0, transOffsetDb = 0.0, transFastMs = 1.0, transSlowMs = 50.0;
        };
        void prepare (double sampleRate);
        void set (const Params& p);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        static double staticGr (const Params& p, double levelDb);   // dB of reduction (>= 0)
        std::atomic<float> grDb { 0.0f };
        void setGlide (bool on) { glide = on; }              // (2026-12-26, app6-7) the gain moves in 20 ms, not per block

    private:
        bool glide = false; double outGS = -1;                 // (< 0: starts at the target)
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        Params p;
        double sr = 48000.0, det = 0, gr = 0, holdLeft = 0;
        Bq hp, lp, hp2, lp2;
        double envF = 0, envS = 0;
        void design();
    };
}
