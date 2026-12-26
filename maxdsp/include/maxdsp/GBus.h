#pragma once
// Max G-Bus: a bus compressor fitted to Plugin Lab measurements of a console-style bus compressor (every knob across
// its range; tools/gbusfit). Clean when not compressing; its harmonics come only from the gain following the
// detector's ripple, as measured. Standard C++ only.
// Signal: stereo-linked rectifier (with a little asymmetry) -> detector capacitor (attack / release per knob step;
// AUTO = the larger of a fast capacitor and a scaled slow one) -> level in dB -> threshold / ratio with a soft knee per ratio ->
// a second, dB-domain pole -> gain -> make-up -> auto fade (linear in dB, 0 to -80 dB over the fade time).
#include <array>
#include <atomic>

namespace maxdsp
{
    class GBus
    {
    public:
        enum { numAttack = 6, numRelease = 5, numRatio = 3 };
        static constexpr double attackSteps[numAttack] = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 };   // ms (knob labels)
        static constexpr double releaseSteps[numRelease - 1] = { 0.1, 0.3, 0.6, 1.2 };           // s; index 4 = AUTO
        static constexpr double ratioSteps[numRatio] = { 2.0, 4.0, 10.0 };

        struct Knobs
        {
            double thresholdDb = 0.0;      // -15 .. +15
            double makeupDb = 3.1;         // 0 .. +15
            int attack = 2;                // index into attackSteps (1 ms)
            int release = 4;               // index; 4 = AUTO
            int ratio = 0;                 // index into ratioSteps (2:1)
            double fadeSeconds = 24.8;     // 1 .. 60
            bool fadeOut = false;
            bool in = true;                // the IN button (off = bypass)
        };

        // the fitted constants (tools/gbusfit; see docs/gbus.md for the measurements and null tests)
        struct Fit
        {
            double detOffsetDb = 21.5;                        // detector level -> knob threshold
            double asym = 0.2;                                // rectifier: |x| + asym * x
            double logDet = 0.0, floorDb = -60.0;             // logDet 1: the capacitors smooth the level in dB (log rectifier)
            std::array<double, numAttack> atkMs { 0.05, 0.25, 1.0, 2.5, 8.0, 25.0 };
            std::array<double, numRelease - 1> relMs { 60, 90, 200, 330 };
            double autoFastMs = 40, autoSlowAtkMs = 300, autoSlowMs = 4000, autoMix = 0.8;   // autoMix: the slow capacitor's scale
            // the static curve per ratio: the slope of the gain reduction (dB per dB over the threshold) at -6, 0, 6 .. 36 dB
            // over, linear between the nodes, 0 below -6 dB, the last node's slope above 36 dB (measured: the slope keeps rising)
            static constexpr int numNodes = 8;
            std::array<std::array<double, numNodes>, numRatio> slope { { { 0, .15, .35, .45, .5, .55, .6, .65 },
                                                                        { 0, .3, .65, .75, .75, .78, .8, .8 },
                                                                        { 0, .4, .85, .9, .9, .9, .9, .9 } } };
            std::array<double, numRatio> ratioThrDb { -16, -6, -2.5 };    // each ratio's own threshold shift (the curves pivot)
            std::array<double, numAttack> grAtkMs { 0.8, 0.8, 0.8, 0.8, 0.8, 0.8 };   // the dB-domain pole's attack per attack step
            double grRelMs = 15;
        };
        static Fit fitted();

        void prepare (double sampleRate);
        void setKnobs (const Knobs& k);
        void setFit (const Fit& f);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        std::atomic<float> grDb { 0.0f };
        void setSoftIn (bool on) { softIn = on; }              // (2026-12-26, app6-8) IN crossfades over 20 ms; false: at once

    private:
        bool softIn = false; double inS = -1;                  // how much of the compressor is heard; < 0: as IN is
        double mkS = 0, mkGlide = 1; bool fresh = true;        // (2026-12-26, plugins-39) the make-up glides (20 ms), it stepped per block
        Knobs knobs;
        Fit fit = fitted();
        double sr = 48000.0;
        double v1 = 0, v2 = 0, grS = 0, fadeDb = 0;
        std::array<float, 1400> grTable {};               // gain reduction at -6 .. 64 dB over, 0.05 dB steps
        bool logDet = false;
        double c1a = 0, c1r = 0, c2a = 0, c2r = 0, cga = 0, cgr = 0, mix = 0, fadeStep = 0;
        void coeffs();
    };
}
