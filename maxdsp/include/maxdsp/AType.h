#pragma once
// Max A-Type: a four-band dynamic enhancer fitted to Plugin Lab measurements of a classic noise-reduction-style
// enhancer (every parameter the Lab stepped; tools/atypefit, docs/atype.md for the method and the null tests).
// Standard C++ only, our own code.
//
// What the measurements showed (tools/atypefit/README.md):
//  - the output is the sum of four bands, nothing else (no dry path at Mix 100 %): the default's sweep equals the sum of
//    the four band contributions isolated with each band's Gain at -Inf, to 0.1 dB at every frequency;
//  - the bands (from the phase of each isolated band, rms error 0.0-0.4 degrees, 7 for the second):
//      Lo      2nd-order low-pass at Xover Lo (Butterworth),
//      Lo-Mid  the input less Lo and Hi-Mid (the isolated band's phase against that: 0.0 degrees everywhere),
//      Hi-Mid  2nd-order high-pass at Xover Mid (Butterworth),
//      Hi      2nd-order high-pass at Xover Hi x r4, Q q4 - it overlaps Hi-Mid: at Amount 0 the highs sum to +6 dB;
//  - each band's Gain is a plain gain after its dynamics (the -15 / -30 dB steps scale each band's part by exactly 0.82 /
//    0.97 at every frequency: the detector is before it);
//  - each band's dynamics: a gain from the band's own level - boost at low levels (about 17 dB x Amount), less above a
//    level that falls as Amount rises, and in "Limit" more than one dB less per dB at the top (the output falls);
//  - Headroom moves the detector's level only (12 dB a 12 dBu step, the low-level gain unchanged).
#include <array>
#include <atomic>
#include <vector>

namespace maxdsp
{
    class AType
    {
    public:
        enum Mode { excite = 0, expand, air, crush, gated, numModes };
        static constexpr int numAmount = 5;          // the table's Amount rows: 0, 25, 50, 75, 100 %
        static constexpr int numLevel = 31;          // its band level columns: -72 .. +18 dB, 3 dB apart
        static constexpr double levelFrom = -72.0, levelStep = 3.0;

        struct Knobs
        {
            int mode = excite;
            double amount = 0.29;                    // 0..1
            double mix = 1.0;                        // 0..1
            int scFilter = 0;                        // 0 Off, 1 Cut, 2 Tilt
            bool scLink = true;
            bool limit = true;                       // Ratio: Limit (true) / Compress
            double atkKnee = 0.0, release = 0.0;     // -10 .. +10
            std::array<double, 4> bandGainDb { 0, 0, 0, 0 };   // Lo, Lo-Mid, Hi-Mid, Hi; <= -200 = -Inf
            double xoverLo = 80.0, xoverMid = 3000.0, xoverHi = 9400.0;
            double outputDb = 0.0;
            double headroomDbu = 16.0;               // 4 .. 28
            bool power = true;
            // (2026-12-26, plugins-19) Link off = a gain of its own for each side; false: the sound of projects saved before
            // (one common gain from the mean of the two)
            bool ownSides = true;
        };

        using Table = std::array<std::array<float, numLevel>, numAmount>;
        struct Fit
        {
            double r1 = 1.0, r2 = 1.0, r4 = 0.9, q4 = 0.65;            // the band filters (see above)
            // the detector: a rectifier into one capacitor (attack / release) per band, its level in dB + detCalDb
            double atkMs = 8.0, atkPerStep = 0.12;                      // attack = atkMs x exp (atkPerStep x Atk Knee)
            double relMs = 90.0, relPerStep = -0.10;                    // release = relMs x exp (relPerStep x Release)
            double detCalDb = 0.0;
            double gainAtkMs = 0.5, gainRelMs = 5.0;                     // a dB-domain pole on the gain (the overshoot)
            double cutHz = 200.0;                                       // SC Filt Cut: a 2nd-order high-pass in the detector
            double tiltDbPerOct = 3.0, tiltPivotHz = 1000.0;            // SC Filt Tilt: a 1st-order shelf pair in the detector
            double gateDb = -40.0, gateRangeDb = 100.0, gateMs = 5.0;   // Gated: below this band level the band closes
            double compressScale = 0.8;                                  // Ratio Compress: the reduction x this
            // look-ahead (287): the detector hears the audio this much before the gain is applied - the reference
            // reports 576 samples (12 ms at 48 kHz) of latency; without it a loud onset got the quiet parts' boost for
            // a few ms (overs, a harsh burst on a hot vocal)
            double lookaheadMs = 0.0;
            std::array<Table, numModes> gain {};                         // dB: [mode][amount row][band level]
            Table compressExcite {};                                     // Excite with Ratio Compress (its own table, measured)
            // each mode's fixed level per band, dB (Air: the low bands off, measured -67 dB at 30 Hz); <= -200 = off
            std::array<std::array<float, 4>, numModes> modeBandDb {};
            // a mode that works on the whole signal (Crush, Gated: their sweep is flat, +0.2 dB at every frequency at
            // -12 dBFS - no bands): one detector on the input, its gain on the input
            std::array<int, numModes> wide { 0, 0, 0, 1, 1 };
        };
        static Fit fitted();

        void prepare (double sampleRate, int maxBlock = 4096);
        void setKnobs (const Knobs& k);
        void setFit (const Fit& f);
        const Knobs& getKnobs() const { return knobs; }
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        std::atomic<float> grDb { 0.0f };            // for the meter: the loudest band's gain change, dB
        std::atomic<float> gainDb { 0.0f };          // the same with its sign (reduction is below zero)
        std::atomic<float> inDb { -100.0f };

        // (tools) the static gain of a band at a band level, dB, for the knobs set
        double staticGainDb (double bandLevelDb) const;
        int latencySamples() const { return la; }

    private:
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double z1[2] {}, z2[2] {};
            double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
            void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        };
        static Biquad lp2 (double sr, double f, double q);
        static Biquad hp2 (double sr, double f, double q);
        static Biquad lp1 (double sr, double f);
        static Biquad hp1 (double sr, double f);
        static Biquad shelf1 (double sr, double f, double db, bool high);

        Knobs knobs;
        Fit fit = fitted();
        double sr = 48000.0;
        std::array<Biquad, 5> band;                 // Lo, Lo-Mid (hp1), Lo-Mid (lp1), Hi-Mid, Hi
        std::array<Biquad, 5> det;                  // the same for the detector, after the SC filter
        std::array<Biquad, 2> scf;                  // the SC filter
        std::array<double, 4> env[2] {}, gdb[2] {}, gateG[2] {};     // [side]: one detector when linked
        // (2026-12-26, plugins-39) output, mix and band levels glide (20 ms), a new mode comes in over 2 x 8 ms through the dry sound
        double outS = 1.0, mixS = 1.0, modeMix = 1.0, glide = 0; std::array<double, 4> bandS {}; bool fresh = true, changing = false; Knobs next;
        void settle(); void run (float* const* ch, int numChannels, int numSamples, float& gr, float& peak, bool& broken);
        double ca = 0, cr = 0, cga = 0, cgr = 0, cgate = 0;
        std::array<double, 4> bandLin {};
        double outLin = 1.0;
        std::array<float, numLevel> row {};         // the gain row for the knobs' amount (per mode)
        bool needDet = false;
        int la = 0, ringPos = 0;                    // look-ahead: the audio (input and bands) delayed by la samples
        std::vector<std::array<double, 10>> ring;
        void design();
        double lookup (double e) const;
    };
}
