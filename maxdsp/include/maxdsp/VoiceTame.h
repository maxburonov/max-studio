#pragma once
// Max Voice "Tame" (ours - docs/maxvoice/better.md): what the reference left - it cut one learnt bell by a fixed
// -2.8 dB, and its De-ess did nothing measurable on the test voices.
//   VoiceResonances: finds the voice's ringing resonances in its long-term spectrum (narrow peaks standing over the
//     1-octave average, 200 Hz - 8 kHz) and cuts each by how far it stands out (up to 3 bells).
//   VoiceDeEsser: split-band de-esser - the band above the split is turned down only while it stands more than the
//     learnt amount over the voice's own normal ratio (so a bright voice is not dulled, only its "s" moments).
// Standard C++, no allocation in process().
#include <array>
#include <vector>

namespace maxdsp
{
    class VoiceResonances
    {
    public:
        struct Cut { double hz = 0, db = 0, q = 4; };
        static constexpr int kMax = 5;
        // learn from mono audio (the whole take): fills the cuts; returns how many
        int learn (const float* mono, int n, double sampleRate);
        void prepare (double sampleRate);
        void setAmount (double pct) { amount = pct; design(); }   // 0..150 %, 100 = the learnt depths
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        const std::array<Cut, kMax>& cuts() const { return cut; }
        int count() const { return num; }
        void setCuts (const std::array<Cut, kMax>& c, int n) { cut = c; num = n; design(); }   // restore
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        double sr = 48000.0, amount = 100.0;
        std::array<Cut, kMax> cut {}; int num = 0;
        std::array<Bq, kMax> bq {};
    };

    class VoiceDeEsser
    {
    public:
        void prepare (double sampleRate);
        // learn the voice's normal top-band ratio from the whole take (the de-esser acts above it)
        void learn (const float* mono, int n, double sampleRate);
        void setAmount (double pct) { amount = pct; }       // 0..150 %; 100: the "s" peaks brought to 6 dB over normal
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        float reductionDb() const { return lastGr; }
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        double sr = 48000.0, amount = 100.0, normalDb = -12.0;
        Bq hp1, hp2, lp1, lp2, det1, det2;   // the split (Linkwitz-Riley 4th order: low + high = flat) and the detector band
        double eHi = 0, eAll = 0, gr = 0;
        float lastGr = 0;
    };
}
