#pragma once
// Max Voice TUNE (ours, design/324_mod_tune.png; allowed in the plug-in, user 2026-11-17 02:21): real-time pitch
// correction of a monophonic voice.
//   Pitch: YIN on the voice decimated to a quarter rate (anti-alias low-pass first), a 43 ms window every 5.3 ms,
//     70 - 1000 Hz, parabolic refinement; voiced when the YIN dip is under 0.2 and the level over -55 dBFS.
//   Target: the nearest note that is on in the scale (12 on / off notes; a key fills them), with hysteresis.
//   Correction: the sung pitch is split into its slow centre (80 ms) and what moves around it (vibrato, scoops); the
//     centre is pulled to the target with the Speed time constant; the movement is kept by Humanize (all of it with
//     Vibrato on). Amount scales the whole correction.
//   Shifting: pitch-synchronous overlap-add (TD-PSOLA): pitch marks on the input one period apart (on its peaks),
//     two-period Hann grains laid at the corrected period - the grain shape (the formants) is kept. With Formant off
//     the grains are resampled too (the formants move with the pitch). Unvoiced parts pass unchanged (crossfaded).
//   Latency: 32 ms (two periods of the lowest voice and the mark search); 0 when off (the chain asks for it only then).
// Standard C++, no allocation in process().
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace maxdsp
{
    class VoiceTune
    {
    public:
        void prepare (double sampleRate);
        void reset();
        int latency() const { return L; }
        void setScale (unsigned mask12)    { mask = mask12 & 0xfffu; if (mask == 0) mask = 0xfffu; }   // bit i: pitch class i (C = 0) on
        unsigned scale() const              { return mask; }
        void setSpeed (double ms)           { speedMs = ms; }      // 0 = instant
        void setHumanize (double pct)       { humanize = pct; }    // 0..100: how much of the movement around the note stays
        void setAmount (double pct)         { amount = pct; }      // 0..100
        void setVibrato (bool keep)         { keepVibrato = keep; }
        void setFormant (bool keep)         { keepFormant = keep; }
        // mono or stereo in place (stereo: both channels shifted alike, the pitch heard on their sum)
        void process (float* const* ch, int numChannels, int numSamples);

        // display: the latest sung / corrected pitch (MIDI note numbers with cents; 0 = unvoiced), and a history of
        // both (kHist points, one per hop, the newest at histPos - 1)
        float sungNow() const      { return sungN.load (std::memory_order_relaxed); }
        float correctedNow() const { return corrN.load (std::memory_order_relaxed); }
        static constexpr int kHist = 400;
        float histSung (int i) const { return hs[(size_t) ((i % kHist + kHist) % kHist)].load (std::memory_order_relaxed); }
        float histCorr (int i) const { return hc[(size_t) ((i % kHist + kHist) % kHist)].load (std::memory_order_relaxed); }
        int histPos() const { return hpos.load (std::memory_order_relaxed); }
        // the pitch classes heard so far (for "auto key" without a learnt key), weighted by time
        std::array<float, 12> heardClasses() const { std::array<float, 12> a {}; for (int i = 0; i < 12; ++i) a[(size_t) i] = pcs[(size_t) i].load (std::memory_order_relaxed); return a; }
        // the scale of a key: root 0..11 (C = 0), minor or major
        static unsigned keyMask (int root, bool minor);

    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
        void detect();
        double targetFor (double midi);
        float in (long long n, int c) const { return buf[(size_t) c][(size_t) (n & (long long) (B - 1))]; }
        float inF (double p, int c) const   // 4-point cubic (Catmull-Rom): the top is kept (linear lost ~1 dB above 4 kHz)
        { const double a = std::floor (p); const float t = (float) (p - a); const long long i = (long long) a;
          const float y0 = in (i - 1, c), y1 = in (i, c), y2 = in (i + 1, c), y3 = in (i + 2, c);
          return y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0))); }
        double sr = 48000.0;
        int L = 1536, B = 1 << 15, hop = 256, W = 512;   // latency, ring size, the detector's hop (input samples) and window (decimated)
        unsigned mask = 0xfffu;
        double speedMs = 20, humanize = 30, amount = 100;
        bool keepVibrato = true, keepFormant = true;
        // input rings (per channel) and the mono sum, decimated for the detector
        std::array<std::vector<float>, 2> buf; std::vector<float> dec, yinD; Bq lp1, lp2; int decPhase = 0; long long decN = 0;
        long long n = 0;                 // input samples written
        int nc = 1;
        // pitch per hop
        struct Ctl { long long when; bool voiced; double cents; };
        static constexpr int kCtl = 128; std::array<Ctl, kCtl> ctl {}; int ctlHead = 0, ctlCount = 0;
        Ctl ctlAt (double q) const;
        double f0 = 0, period = 256; bool voiced = false; int onRun = 0, offRun = 0, jumpRun = 0;
        double centre = 0, lastTarget = -1, corr = 0, shiftCents = 0;
        // analysis marks (absolute positions, their period)
        static constexpr int kMarks = 512;
        std::array<double, kMarks> mPos {}; std::array<double, kMarks> mPer {}; int mHead = 0, mCount = 0; double lastMark = 0;   // fractional positions
        // synthesis
        double ts = 0;                   // the next synthesis mark (absolute output time, fractional)
        std::array<std::vector<float>, 2> acc;   // overlap-add accumulator (ring, indexed by output time)
        double wet = 0;                  // crossfade dry <-> shifted
        std::vector<float> hann;         // a long periodic Hann, read at any length
        std::atomic<float> sungN { 0 }, corrN { 0 };
        std::array<std::atomic<float>, kHist> hs {}, hc {}; std::atomic<int> hpos { 0 };
        std::array<std::atomic<float>, 12> pcs {};
    };
}
