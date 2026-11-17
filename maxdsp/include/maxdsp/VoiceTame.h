#pragma once
// Max Voice "Tame" (ours - docs/maxvoice/better.md): what the reference left - it cut one learnt bell by a fixed
// -2.8 dB, and its De-ess did nothing measurable on the test voices.
//   VoiceResonances: finds the voice's ringing resonances in its long-term spectrum (narrow peaks standing over the
//     1-octave average, 200 Hz - 8 kHz) and cuts each by how far it stands out (up to 3 bells).
//   VoiceDeEsser: split-band de-esser - the band above the split is turned down only while it stands more than the
//     learnt amount over the voice's own normal ratio (so a bright voice is not dulled, only its "s" moments).
// Standard C++, no allocation in process().
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace maxdsp
{
    class VoiceResonances
    {
    public:
        struct Cut { double hz = 0, db = 0, q = 4, normDb = 0; };   // normDb: the band's normal level over its octave (dynamic mode)
        static constexpr int kMax = 5;
        // learn from mono audio (the whole take): fills the cuts; returns how many
        int learn (const float* mono, int n, double sampleRate);
        void prepare (double sampleRate);
        void setAmount (double pct) { amount = pct; design(); }   // 0..150 %, 100 = the learnt depths
        // dynamic: each band cuts only while it stands over its learnt normal level (up to 2x the learnt depth);
        // static: the learnt depth all the time
        void setDynamic (bool d) { dynamic = d; design(); }
        // the normal level of each learnt band over its octave, from the whole take (call after learn)
        void learnNormals (const float* mono, int n, double sampleRate);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        const std::array<Cut, kMax>& cuts() const { return cut; }
        double curveDb (double hz) const;      // what the bands do now (display)
        int count() const { return num; }
        void setCuts (const std::array<Cut, kMax>& c, int n) { cut = c; num = n; design(); }   // restore
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        void bellCoefs (Bq& b, double hz, double db, double q) const;
        double sr = 48000.0, amount = 100.0;
        std::array<Cut, kMax> cut {}; int num = 0;
        std::array<Bq, kMax> bq {};
        bool dynamic = false;
        // dynamic mode: per band a narrow and a wide band-pass detector, their energies, the gain now
        std::array<Bq, kMax> dn {}, dw {};
        std::array<double, kMax> en {}, ew {}, gNow {};
        int tick = 0;
    };

    // spectral resonance suppression (ours, docs/maxvoice/better.md): an STFT (1024 at 48 kHz, hop 1/4, sqrt-Hann) where
    // in every frame the spectrum's peak envelope (max over +-1/12 octave, at least +-120 Hz - it rides the harmonics) is
    // compared with its own wide average (+-width/2 octave); what stands out by more than the selectivity is turned down
    // (1:1 over the selectivity, up to the depth; the detection power smoothed over ~20 ms), with fast attack and slow release per bin, smoothed across frequency.
    // Latency: the frame (1024 samples at 48 kHz, 21 ms).
    class VoiceSpectralTame
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void setDepth (double db)       { depthDb = db; }          // the most a bin is turned down (default 12)
        void setSelectivity (double db) { selDb = db; }            // how far over its surroundings before it acts (default 1.5)
        void setWidth (double oct)      { widthOct = oct; plan(); } // the surroundings (default 1 octave)
        void setAmount (double pct)     { amount = pct; }          // 0..150 %
        void setRelease (double ms)     { relMs = ms; }            // how fast a cut lets go (default 80 ms)
        void setHarsh (double db)       { harshDb = db; }          // 2 - 5 kHz: acts this much earlier and deeper (default 0)
        int latency() const { return N; }
        void process (float* const* ch, int numChannels, int numSamples);
        float reductionDb() const { return lastMax; }               // the deepest cut in the last frame (display)
        // the cut now on 64 log bands 30 Hz - 20 kHz (dB, <= 0), for the display; written by the audio thread
        static constexpr int kDisp = 64;
        static double dispHz (int b) { return 30.0 * std::pow (20000.0 / 30.0, (b + 0.5) / kDisp); }
        float cutNow (int b) const { return disp[(size_t) b].load (std::memory_order_relaxed); }
    private:
        void plan();
        void frame (int c);
        double sr = 48000.0, depthDb = 12.0, selDb = 1.5, widthOct = 1.0, amount = 100.0, relMs = 80.0, harshDb = 0.0;
        int N = 1024, H = 256, pos = 0;
        std::vector<float> win;
        std::array<std::vector<float>, 2> in, out;               // ring of the last N inputs, the overlap-add output
        std::vector<double> re, im, mag, pk, avg, gain, gs, psm;   // one frame; psm: the detection power, smoothed in time
        std::vector<int> pkLo, pkHi, avLo, avHi;                   // per bin: the peak window and the wide window
        std::array<std::vector<double>, 2> gNow;                   // per channel, per bin: the cut now (dB)
        int k0 = 0, k1 = 0;                                        // the range acted on (bins)
        float lastMax = 0;
        std::array<std::atomic<float>, kDisp> disp {};
    };

    // tone match (ours): 9 octave bells 63 Hz - 16 kHz that bring the voice's long-term spectrum towards the target
    // (both on VoiceMatchEq's grid, dB re 1 kHz). Gains = the mean difference over +-1/2 octave, +-9 dB, then iterated
    // so the overlapping bells together hit them. Amount 0..140 % (100 = the full difference).
    class VoiceToneMatch
    {
    public:
        static constexpr int kBands = 9;
        void prepare (double sampleRate) { sr = sampleRate; design(); reset(); }
        void learn (const std::vector<float>& voiceDb, const std::vector<float>& targetDb, double (*gridHz) (int));
        void setAmount (double pct) { amount = pct; design(); }
        // 100 = exact (each band its own difference); lower = gentler (each band pulled towards its neighbours)
        void setSmooth (double pct) { smooth = pct; design(); }
        void clear() { for (auto& w : want) w = 0; learnt = false; design(); }
        bool isLearnt() const { return learnt; }
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        double curveDb (double hz) const;              // what it does now (display)
        double bandHz (int i) const;
        double bandDb (int i) const { return gain[(size_t) i]; }
        const std::array<double, kBands>& wanted() const { return want; }
        void setWanted (const std::array<double, kBands>& w) { want = w; learnt = true; design(); }   // restore
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        Bq bell (double hz, double db) const;
        double sr = 48000.0, amount = 100.0, smooth = 100.0;
        std::array<double, kBands> want {}, gain {};
        bool learnt = false;
        std::array<Bq, kBands> bq {};
    };

    // the mud ("bubnit") band (ours): a dynamic low-mid cut. Learnt per voice: where its boom sits (150 - 600 Hz: the
    // strongest 1/3 octave in its boomiest moments) and its normal balance of that band against its presence (1 - 4 kHz).
    // While the voice goes boomier than that by more than 2 dB, the band comes down 1:1 (up to 6 dB at 100 %): the body
    // the voice normally has stays.
    class VoiceMud
    {
    public:
        void prepare (double sampleRate);
        void learn (const float* mono, int n, double sampleRate);   // sets hz / normal (needs ~2 s of voice)
        void set (double hz, double normalDb) { mudHz = hz; normDb = normalDb; design(); }
        double hz() const { return mudHz; }
        double normal() const { return normDb; }
        void setAmount (double pct) { amount = pct; }
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        float reductionDb() const { return (float) -g; }
        double curveDb (double hz) const;
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        double sr = 48000.0, mudHz = 0, normDb = 0, amount = 100.0;
        Bq dLow, dPres, cut;
        double eLow = 0, ePres = 0, g = 0; int tick = 0;
    };

    class VoiceDeEsser
    {
    public:
        void prepare (double sampleRate);
        // learn the voice's normal top-band ratio from the whole take (the de-esser acts above it)
        void learn (const float* mono, int n, double sampleRate);
        void setAmount (double pct) { amount = pct; }       // 0..150 %; 100: the "s" peaks brought to 6 dB over normal
        void setSplit (double hz) { if (std::abs (hz - splitHz) > 1e-6) { splitHz = hz; design(); } }   // where "s" starts (default 4.5 kHz)
        double split() const { return splitHz; }
        void setWide (bool w) { wide = w; }                  // wide: the whole voice comes down in an "s"; split: only the top
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        float reductionDb() const { return lastGr; }
        double normal() const { return normalDb; }
        void setNormal (double db) { normalDb = db; }
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design();
        double sr = 48000.0, amount = 100.0, normalDb = -12.0, splitHz = 4500.0; bool wide = false;
        Bq hp1, hp2, lp1, lp2, det1, det2;   // the split (Linkwitz-Riley 4th order: low + high = flat) and the detector band
        double eHi = 0, eAll = 0, gr = 0;
        float lastGr = 0;
    };
}
