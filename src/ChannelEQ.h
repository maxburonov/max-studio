#pragma once
#include "Common.h"

//==============================================================================
// Max Studio Channel EQ. 8 bands, each with its own shape (Bell, Low / High Shelf, Low / High Cut 6-48 dB/oct, Notch,
// Band Pass, Tilt Shelf), stereo placement (Stereo / Left / Right / Mid / Side) and mode:
//   Static   - a plain filter;
//   Dynamic  - the band's gain moves by up to Range when its own frequencies go over Threshold;
//   Spectral - the same, but frequency by frequency inside the band (an FFT): only the loud resonances are touched.
// Plus band solo (hear just the band), Auto Gain and an output gain. The filters are minimum-phase IIR with no latency;
// a Spectral band adds the FFT's delay (reported to the engine, so it is compensated). A flat band costs nothing.
namespace ChannelEQ
{
    enum Shape { bell, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tiltShelf };
    enum Stereo { stereo, left, right, mid, side };
    enum Mode { staticMode, dynamicMode, spectralMode };
    constexpr int numBands = 8, numShapes = 8;

    inline const char* shapeName (int s)
    {
        const char* n[] = { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt Shelf" };
        return n[jlimit (0, numShapes - 1, s)];
    }
    inline const char* stereoName (int s) { const char* n[] = { "Stereo", "Left", "Right", "Mid", "Side" }; return n[jlimit (0, 4, s)]; }
    inline const char* modeName (int m)   { const char* n[] = { "Static", "Dynamic", "Spectral" }; return n[jlimit (0, 2, m)]; }
    inline bool isCut (int shape)   { return shape == lowCut || shape == highCut; }
    inline bool hasGain (int shape) { return shape == bell || shape == lowShelf || shape == highShelf || shape == tiltShelf; }
    inline bool hasQ (int shape)    { return shape != tiltShelf; }
    inline int defaultShape (int band) { const int s[] = { lowCut, lowShelf, bell, bell, bell, bell, highShelf, highCut }; return s[jlimit (0, 7, band)]; }

    struct BandParams
    {
        bool on = true;
        int shape = bell;
        float freq = 1000.0f, gainDb = 0.0f, q = 0.71f;
        int slope = 1;                         // cuts: 0 = 6, 1 = 12, 2 = 24, 3 = 48 dB/oct
        int stereo = 0, mode = staticMode;
        float threshold = -24.0f, range = -6.0f;
        bool sameFilter (const BandParams& o) const
        {
            return on == o.on && shape == o.shape && freq == o.freq && gainDb == o.gainDb && q == o.q && slope == o.slope && stereo == o.stereo;
        }
        bool operator== (const BandParams& o) const { return sameFilter (o) && mode == o.mode && threshold == o.threshold && range == o.range; }
    };

    inline BandParams defaults (int band)
    {
        BandParams b;
        b.shape = defaultShape (band);
        switch (band)
        {
            case 0: b.on = false; b.freq = 30.0f;    b.q = 0.71f; b.slope = 2; break;
            case 1:               b.freq = 80.0f;    b.q = 0.71f; break;
            case 2:               b.freq = 200.0f;   b.q = 1.0f;  break;
            case 3:               b.freq = 600.0f;   b.q = 1.0f;  break;
            case 4:               b.freq = 2000.0f;  b.q = 1.0f;  break;
            case 5:               b.freq = 5000.0f;  b.q = 1.0f;  break;
            case 6:               b.freq = 10000.0f; b.q = 0.71f; break;
            default: b.on = false; b.freq = 18000.0f; b.q = 0.71f; b.slope = 2; break;
        }
        return b;
    }

    // a biquad section (RBJ cookbook), normalised a0 = 1
    struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

    inline std::complex<double> responseOf (const Coeffs& c, double w)
    {
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
        return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    }

    struct Rbj
    {
        double sr, w0, cw, sw;
        Rbj (double sampleRate, double f) : sr (sampleRate)
        {
            w0 = MathConstants<double>::twoPi * jlimit (10.0, sr * 0.49, f) / sr; cw = std::cos (w0); sw = std::sin (w0);
        }
        static void set (Coeffs& c, double b0, double b1, double b2, double a0, double a1, double a2)
        {
            c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
        }
        void pass (Coeffs& c, double q, bool high) const
        {
            const double alpha = sw / (2.0 * q);
            if (high) set (c, (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
            else      set (c, (1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
        }
        void firstOrder (Coeffs& c, bool high) const
        {
            const double k = std::tan (w0 / 2.0);
            if (high) set (c, 1.0, -1.0, 0.0, 1.0 + k, k - 1.0, 0.0);
            else      set (c, k, k, 0.0, 1.0 + k, k - 1.0, 0.0);
        }
        void peak (Coeffs& c, double q, double db) const
        {
            const double A = std::pow (10.0, db / 40.0), alpha = sw / (2.0 * jmax (0.05, q));
            set (c, 1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
        }
        void shelf (Coeffs& c, double q, double db, bool low) const
        {
            const double A = std::pow (10.0, db / 40.0), alpha = sw / (2.0 * jmax (0.05, q)), sa = 2.0 * std::sqrt (A) * alpha;
            if (low)
                set (c, A * ((A + 1) - (A - 1) * cw + sa), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - sa),
                        (A + 1) + (A - 1) * cw + sa, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - sa);
            else
                set (c, A * ((A + 1) + (A - 1) * cw + sa), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - sa),
                        (A + 1) - (A - 1) * cw + sa, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - sa);
        }
        void notchF (Coeffs& c, double q) const
        {
            const double alpha = sw / (2.0 * jmax (0.05, q));
            set (c, 1.0, -2 * cw, 1.0, 1 + alpha, -2 * cw, 1 - alpha);
        }
        void bandPassF (Coeffs& c, double q) const
        {
            const double alpha = sw / (2.0 * jmax (0.05, q));
            set (c, alpha, 0.0, -alpha, 1 + alpha, -2 * cw, 1 - alpha);
        }
    };

    // the sections one band needs (up to 4: a 48 dB/oct cut); none = the band does nothing. extraDb: the dynamic move
    inline int sectionsFor (const BandParams& p, double sr, Coeffs* out, float extraDb = 0.0f)
    {
        if (! p.on) return 0;
        const Rbj r (sr, p.freq);
        const double q = p.q, db = (double) p.gainDb + extraDb;
        switch (p.shape)
        {
            case lowCut:
            case highCut:
            {
                const bool high = p.shape == lowCut;
                const double qk = q / 0.7071;          // the user's Q shapes the last (resonant) section
                switch (jlimit (0, 3, p.slope))
                {
                    case 0: r.firstOrder (out[0], high); return 1;
                    case 1: r.pass (out[0], q, high); return 1;
                    case 2: r.pass (out[0], 0.5412, high); r.pass (out[1], 1.3066 * qk, high); return 2;
                    default:
                        r.pass (out[0], 0.5098, high); r.pass (out[1], 0.6013, high); r.pass (out[2], 0.9000, high); r.pass (out[3], 2.5629 * qk, high);
                        return 4;
                }
            }
            case bell:      if (std::abs (db) < 0.01) return 0; r.peak (out[0], q, db); return 1;
            case lowShelf:  if (std::abs (db) < 0.01) return 0; r.shelf (out[0], q, db, true); return 1;
            case highShelf: if (std::abs (db) < 0.01) return 0; r.shelf (out[0], q, db, false); return 1;
            case notch:     r.notchF (out[0], q); return 1;
            case bandPass:  r.bandPassF (out[0], q); return 1;
            case tiltShelf:
                if (std::abs (db) < 0.01) return 0;
                r.shelf (out[0], 0.5, -db * 0.5, true); r.shelf (out[1], 0.5, db * 0.5, false);
                return 2;
        }
        return 0;
    }

    // the filter that listens to a band (Dynamic mode, Solo): its own frequencies
    inline int listenFilterFor (const BandParams& p, double sr, Coeffs* out)
    {
        const Rbj r (sr, p.freq);
        switch (p.shape)
        {
            case lowShelf:  r.pass (out[0], 0.7071, false); return 1;
            case highShelf: r.pass (out[0], 0.7071, true); return 1;
            case lowCut:    r.pass (out[0], 0.7071, false); return 1;      // what the cut takes away
            case highCut:   r.pass (out[0], 0.7071, true); return 1;
            case tiltShelf: return 0;                                       // the whole signal
            default:        r.bandPassF (out[0], jmax (0.3, (double) p.q)); return 1;
        }
    }

    // the curve the editor draws: gain in dB at a frequency, for one band or (band < 0) all of them
    inline double magnitudeDb (const std::array<BandParams, numBands>& bands, double freq, double sr, int onlyBand = -1, const float* extraDb = nullptr)
    {
        const double w = MathConstants<double>::twoPi * jlimit (1.0, sr * 0.5, freq) / sr;
        std::complex<double> h (1.0, 0.0);
        Coeffs c[4];
        for (int b = 0; b < numBands; ++b)
        {
            if (onlyBand >= 0 && b != onlyBand) continue;
            const int n = sectionsFor (bands[(size_t) b], sr, c, extraDb != nullptr ? extraDb[b] : 0.0f);
            for (int i = 0; i < n; ++i) h *= responseOf (c[i], w);
        }
        return 20.0 * std::log10 (jmax (1.0e-9, std::abs (h)));
    }

    // how much a band moves for a level (dB) over its threshold: 2:1 (Spectral 4:1) until the whole range is used
    inline float dynamicMove (float levelDb, float threshold, float range, float ratioK = 0.5f)
    {
        const float over = jmax (0.0f, levelDb - threshold);
        const float mv = jmin (std::abs (range), over * ratioK);
        return range < 0 ? -mv : mv;
    }

    // Auto Gain: the output change that keeps the loudness level (the curve's average over the audible range,
    // gain bands only - cuts and notches are taken away on purpose)
    inline float autoGainFor (const std::array<BandParams, numBands>& bands, double sr)
    {
        double sum = 0; int n = 0;
        std::array<BandParams, numBands> g = bands;
        for (auto& b : g) if (! hasGain (b.shape)) b.on = false;
        for (int i = 0; i < 40; ++i)
        {
            const double f = 30.0 * std::pow (16000.0 / 30.0, i / 39.0);
            sum += magnitudeDb (g, f, sr); ++n;
        }
        return (float) jlimit (-18.0, 18.0, -sum / n);
    }

    //==========================================================================
    // Spectral mode: an STFT (2048 points, 4x overlap, square-root Hann in and out). For each bin a level is followed
    // (fast up, slower down); every Spectral band turns down / up the bins it covers that go over its threshold.
    struct SpectralStage
    {
        static constexpr int order = 11, N = 1 << order, hop = N / 4, latency = N + hop, ringSize = 4 * N;

        void prepare (double sampleRate)
        {
            sr = sampleRate;
            for (int i = 0; i < N; ++i) win[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / N));
            reset();
            // the FFT pair's own scale (so a frame comes back the same)
            std::vector<float> t ((size_t) N * 2, 0.0f);
            t[1] = 1.0f;
            fft.performRealOnlyForwardTransform (t.data());
            fft.performRealOnlyInverseTransform (t.data());
            scale = 1.0f / jmax (1.0e-9f, t[1]) / 2.0f;             // sqrt-Hann^2 (= Hann) at 4x overlap sums to 2
        }
        void reset()
        {
            for (auto& c : hist) std::fill (c.begin(), c.end(), 0.0f);
            for (auto& c : out) std::fill (c.begin(), c.end(), 0.0f);
            for (auto& c : level) std::fill (c.begin(), c.end(), -120.0f);
            t = 0;
        }

        // weights: how much of each bin each Spectral band covers (0..1), made again when the bands change
        void setBands (const std::array<BandParams, numBands>& bands)
        {
            active.clear();
            for (int b = 0; b < numBands; ++b)
            {
                const auto& p = bands[(size_t) b];
                if (! p.on || p.mode != spectralMode || ! hasGain (p.shape)) continue;
                Band sb; sb.threshold = p.threshold; sb.range = p.range;
                auto shapeP = p; shapeP.gainDb = 12.0f; shapeP.mode = staticMode;
                std::array<BandParams, numBands> one; for (auto& o : one) o.on = false;
                one[0] = shapeP;
                sb.weight.resize ((size_t) (N / 2 + 1));
                for (int k = 0; k <= N / 2; ++k)
                {
                    const double f = jmax (1.0, (double) k * sr / N);
                    double w = magnitudeDb (one, f, sr) / 12.0;
                    if (p.shape == tiltShelf) w = std::abs (w) * 2.0;
                    sb.weight[(size_t) k] = (float) jlimit (0.0, 1.0, w);
                }
                active.push_back (std::move (sb));
            }
        }
        bool isActive() const { return ! active.empty(); }

        void process (float* const* ch, int nch, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                const int hp = (int) (t % N);
                for (int c = 0; c < nch; ++c) hist[(size_t) c][(size_t) hp] = ch[c][i];
                if ((t + 1) % hop == 0) for (int c = 0; c < nch; ++c) frame (c);
                const int rp = (int) ((t - latency + 4 * (int64) ringSize) % ringSize);
                for (int c = 0; c < nch; ++c) { ch[c][i] = out[(size_t) c][(size_t) rp]; out[(size_t) c][(size_t) rp] = 0.0f; }
                ++t;
            }
        }

        // the bins being turned down now (for the editor's display), 0..1 per bin of channel 0
        std::array<std::atomic<float>, 64> displayMove {};

    private:
        struct Band { float threshold = -24, range = -6; std::vector<float> weight; };
        double sr = 44100.0;
        dsp::FFT fft { order };
        std::array<float, N> win {};
        std::array<std::array<float, N>, 2> hist {};
        std::array<std::array<float, ringSize>, 2> out {};
        std::array<std::array<float, N / 2 + 1>, 2> level {};
        std::vector<Band> active;
        std::vector<float> buf = std::vector<float> ((size_t) N * 2);
        int64 t = 0;
        float scale = 1.0f;

        void frame (int c)
        {
            const int64 start = t - N + 1;                 // the frame: the last N samples
            for (int i = 0; i < N; ++i) buf[(size_t) i] = hist[(size_t) c][(size_t) ((start + i + 4 * (int64) N) % N)] * win[(size_t) i];
            std::fill (buf.begin() + N, buf.end(), 0.0f);
            fft.performRealOnlyForwardTransform (buf.data());
            const float norm = 2.0f / (N * 0.5f);         // a full-scale sine reads 0 dB
            auto& lv = level[(size_t) c];
            for (int k = 0; k <= N / 2; ++k)
            {
                const float re = buf[(size_t) (2 * k)], im = buf[(size_t) (2 * k + 1)];
                const float mag = std::sqrt (re * re + im * im) * norm;
                // a +3 dB/oct tilt (around 1 kHz), so one threshold means the same across the band
                const float f = (float) jmax (20.0, (double) k * sr / N);
                const float db = Decibels::gainToDecibels (mag, -120.0f) + 3.0f * std::log2 (f / 1000.0f);
                auto& l = lv[(size_t) k];
                l = db > l ? l + (db - l) * 0.7f : l + (db - l) * 0.25f;
                float moveDb = 0.0f;
                for (auto& b : active)
                {
                    const float w = b.weight[(size_t) k];
                    if (w > 0.001f) moveDb += w * dynamicMove (l, b.threshold, b.range, 0.75f);
                }
                const float g = moveDb != 0.0f ? std::pow (10.0f, moveDb / 20.0f) : 1.0f;
                buf[(size_t) (2 * k)] = re * g; buf[(size_t) (2 * k + 1)] = im * g;
                if (c == 0) { auto slot = jlimit (0, 63, (int) (std::log2 (f / 20.0f) / std::log2 (1000.0f) * 64.0f)); displayMove[(size_t) slot] = moveDb; }
            }
            fft.performRealOnlyInverseTransform (buf.data());
            for (int i = 0; i < N; ++i)
            {
                const int op = (int) ((start + i + 4 * (int64) ringSize) % ringSize);
                out[(size_t) c][(size_t) op] += buf[(size_t) i] * win[(size_t) i] * scale;
            }
        }
    };

    //==========================================================================
    // the audio part, on its own (the plugin and the self-test use it)
    struct Core
    {
        void prepare (double sampleRate)
        {
            sr = sampleRate; reset(); current = target;
            for (auto& d : dyn) d = {};
            spectral.prepare (sampleRate);
            spectral.setBands (target);
            dirty = true;
        }
        void reset()
        {
            for (auto& b : state) for (auto& c : b) for (auto& s : c) s = {};
            for (auto& b : detState) for (auto& s : b) s = {};
            for (auto& s : soloState) s = {};
            spectral.reset();
        }
        void setBand (int b, const BandParams& p)
        {
            if (! (target[(size_t) b] == p)) { target[(size_t) b] = p; spectralDirty = spectralDirty || p.mode == spectralMode || current[(size_t) b].mode == spectralMode; }
        }
        void setOutputDb (float db) { outTarget = db; }
        void setAutoGain (bool on) { autoGain = on; }
        void setSolo (int band) { solo = band; }
        const std::array<BandParams, numBands>& targets() const { return target; }
        bool usesSpectral() const { for (auto& b : target) if (b.on && b.mode == spectralMode && hasGain (b.shape)) return true; return false; }
        float autoGainDb() const { return autoGainNow; }

        void process (float* const* ch, int numChannels, int numSamples)
        {
            numChannels = jmin (2, numChannels);
            if (spectralDirty) { spectralDirty = false; spectral.setBands (target); }
            for (int start = 0; start < numSamples; start += chunk)
            {
                const int n = jmin (chunk, numSamples - start);
                glide();
                float* c0 = ch[0] + start;
                float* c1 = numChannels > 1 ? ch[1] + start : nullptr;
                float dryL[chunk], dryR[chunk];
                if (solo >= 0) { std::copy (c0, c0 + n, dryL); if (c1) std::copy (c1, c1 + n, dryR); }
                for (int b = 0; b < numBands; ++b) processBand (b, c0, c1, n);
                if (solo >= 0)
                {
                    // solo: just what the band listens to, from the dry signal
                    Coeffs lc[1]; const int m = listenFilterFor (current[(size_t) jlimit (0, 7, solo)], sr, lc);
                    for (int i = 0; i < n; ++i) { c0[i] = dryL[i]; if (c1) c1[i] = dryR[i]; }
                    if (m > 0) { run (lc[0], soloState[0], c0, n); if (c1) run (lc[0], soloState[1], c1, n); }
                }
                const float g = outGain;
                if (std::abs (g - 1.0f) > 1.0e-6f || std::abs (g - lastOutGain) > 1.0e-6f)
                {
                    const float step = (g - lastOutGain) / (float) n;
                    for (int i = 0; i < n; ++i) { const float k = lastOutGain + step * (float) i; c0[i] *= k; if (c1) c1[i] *= k; }
                }
                lastOutGain = g;
            }
            if (spectral.isActive()) spectral.process (ch, numChannels, numSamples);
            // denormals: the states die down to exactly nothing in silence
            for (auto& b : state) for (auto& c : b) for (auto& z : c) { if (std::abs (z.z1) < 1.0e-20) z.z1 = 0; if (std::abs (z.z2) < 1.0e-20) z.z2 = 0; }
        }

        int activeSections() const { int n = 0; for (int b = 0; b < numBands; ++b) n += nsec[b]; return n; }
        float dynamicNow (int band) const { return dyn[(size_t) band].move; }
        SpectralStage spectral;

    private:
        static constexpr int chunk = 32;
        struct Z { double z1 = 0, z2 = 0; };
        struct Dyn { float env = 0, move = 0, applied = 0; };
        double sr = 44100.0;
        std::array<BandParams, numBands> target, current;
        float outTarget = 0.0f, outDb = 0.0f, outGain = 1.0f, lastOutGain = 1.0f, autoGainNow = 0.0f;
        bool autoGain = false, dirty = true, spectralDirty = true;
        int solo = -1;
        Coeffs sec[numBands][4];
        int nsec[numBands] {};
        std::array<std::array<std::array<Z, 4>, 2>, numBands> state {};
        std::array<std::array<Z, 2>, numBands> detState {};
        std::array<Z, 2> soloState {};
        std::array<Dyn, numBands> dyn {};

        static void run (const Coeffs& k, Z& z, float* d, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                const double x = d[i];
                const double y = k.b0 * x + z.z1;
                z.z1 = k.b1 * x - k.a1 * y + z.z2;
                z.z2 = k.b2 * x - k.a2 * y;
                d[i] = (float) y;
            }
        }
        static float detect (const Coeffs& k, Z& z, const float* d, int n)
        {
            float pk = 0;
            for (int i = 0; i < n; ++i)
            {
                const double x = d[i];
                const double y = k.b0 * x + z.z1;
                z.z1 = k.b1 * x - k.a1 * y + z.z2;
                z.z2 = k.b2 * x - k.a2 * y;
                pk = jmax (pk, (float) std::abs (y));
            }
            return pk;
        }

        void processBand (int b, float* c0, float* c1, int n)
        {
            const auto& p = current[(size_t) b];
            const bool dynamic = p.on && p.mode == dynamicMode && hasGain (p.shape);
            if (nsec[b] == 0 && ! dynamic) return;
            // the channels this band works on (Mid / Side: made here and put back after)
            float m[chunk], s[chunk];
            float* a = nullptr; float* bb = nullptr;
            const int st = c1 == nullptr ? (int) stereo : p.stereo;
            if (st == mid || st == side)
            {
                for (int i = 0; i < n; ++i) { m[i] = 0.5f * (c0[i] + c1[i]); s[i] = 0.5f * (c0[i] - c1[i]); }
                a = st == mid ? m : s;
            }
            else if (st == left)  a = c0;
            else if (st == right) a = c1;
            else { a = c0; bb = c1; }

            if (dynamic)
            {
                Coeffs lc[1];
                float lvl = 0;
                if (listenFilterFor (p, sr, lc) > 0)
                {
                    lvl = detect (lc[0], detState[(size_t) b][0], a, n);
                    if (bb) lvl = jmax (lvl, detect (lc[0], detState[(size_t) b][1], bb, n));
                }
                else
                {
                    for (int i = 0; i < n; ++i) lvl = jmax (lvl, std::abs (a[i]));
                    if (bb) for (int i = 0; i < n; ++i) lvl = jmax (lvl, std::abs (bb[i]));
                }
                auto& d = dyn[(size_t) b];
                // automatic timing: 3 ms up, 80 ms down (per 32-sample step)
                const float up = 1.0f - std::exp (-(float) n / (0.003f * (float) sr)), down = 1.0f - std::exp (-(float) n / (0.080f * (float) sr));
                d.env += (lvl - d.env) * (lvl > d.env ? up : down);
                d.move = dynamicMove (Decibels::gainToDecibels (d.env, -120.0f), p.threshold, p.range);
                if (std::abs (d.move - d.applied) > 0.02f || (d.move == 0 && d.applied != 0))
                {
                    d.applied = d.move;
                    const int before = nsec[b];
                    nsec[b] = sectionsFor (p, sr, sec[b], d.applied);
                    if (nsec[b] != before) for (auto& chs : state[(size_t) b]) for (auto& z : chs) z = {};
                }
            }
            for (int k = 0; k < nsec[b]; ++k)
            {
                run (sec[b][k], state[(size_t) b][0][(size_t) k], a, n);
                if (bb) run (sec[b][k], state[(size_t) b][1][(size_t) k], bb, n);
            }
            if (st == mid || st == side) for (int i = 0; i < n; ++i) { c0[i] = m[i] + s[i]; c1[i] = m[i] - s[i]; }
        }

        // the parameters move towards their targets (frequency on a log scale); a band's sections are rebuilt while
        // it is still moving, and its states start afresh when its layout changes
        void glide()
        {
            constexpr float k = 0.35f;     // per 32 samples: ~90 % of the way in 5 steps (~3.6 ms at 44.1 kHz)
            bool movedAny = dirty;
            for (int b = 0; b < numBands; ++b)
            {
                auto& c = current[(size_t) b];
                const auto& t = target[(size_t) b];
                if (c == t && ! dirty) continue;
                movedAny = true;
                const int before = nsec[b];
                if (c.on != t.on || c.slope != t.slope || c.shape != t.shape || c.stereo != t.stereo) c = t;
                else
                {
                    auto approach = [k] (float& v, float to, float eps) { v += (to - v) * k; if (std::abs (to - v) < eps) v = to; };
                    float lf = std::log (c.freq);
                    approach (lf, std::log (t.freq), 1.0e-4f);
                    c.freq = std::abs (lf - std::log (t.freq)) < 1.0e-4f ? t.freq : std::exp (lf);
                    approach (c.gainDb, t.gainDb, 0.005f);
                    approach (c.q, t.q, 0.0005f);
                    c.mode = t.mode; c.threshold = t.threshold; c.range = t.range;
                }
                if (c.mode != dynamicMode) dyn[(size_t) b].applied = dyn[(size_t) b].move = 0.0f;
                nsec[b] = sectionsFor (c, sr, sec[b], dyn[(size_t) b].applied);
                if (nsec[b] != before) for (auto& chs : state[(size_t) b]) for (auto& z : chs) z = {};
            }
            dirty = false;
            if (movedAny) autoGainNow = autoGainFor (current, sr);
            const float want = outTarget + (autoGain ? autoGainNow : 0.0f);
            if (outDb != want) { outDb += (want - outDb) * k; if (std::abs (want - outDb) < 0.005f) outDb = want; }
            outGain = (float) Decibels::decibelsToGain ((double) outDb, -120.0);
        }
    };
}

//==============================================================================
class ChannelEQPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Channel EQ"; }
    static const char* xmlTypeName;

    ChannelEQPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        auto logRange = [] (float a, float b)
        {
            return NormalisableRange<float> (a, b, [] (float lo, float hi, float v) { return lo * std::pow (hi / lo, v); },
                                             [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); });
        };
        auto hz = [] (float v) { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
        auto db = [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto hzIn = [] (const String& s) { auto v = s.retainCharacters ("0123456789.").getFloatValue(); return s.containsIgnoreCase ("k") ? v * 1000.0f : v; };
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            const auto d = ChannelEQ::defaults (b);
            const String id ("b" + String (b)), nm ("Band " + String (b + 1));
            auto& v = values[(size_t) b];
            v.on.referTo (state, id + "on", um, d.on ? 1.0f : 0.0f);
            v.freq.referTo (state, id + "freq", um, d.freq);
            v.gain.referTo (state, id + "gain", um, 0.0f);
            v.q.referTo (state, id + "q", um, d.q);
            v.slope.referTo (state, id + "slope", um, (float) d.slope);
            v.threshold.referTo (state, id + "thr", um, -24.0f);
            v.range.referTo (state, id + "range", um, -6.0f);
            v.shape.referTo (state, id + "shape", um, d.shape);
            v.stereo.referTo (state, id + "stereo", um, 0);
            v.mode.referTo (state, id + "mode", um, 0);
            auto& p = params[(size_t) b];
            p.on = addParam (id + "on", nm + " On", { 0.0f, 1.0f, 1.0f }, [] (float x) { return x > 0.5f ? String ("On") : String ("Off"); }, [] (const String& s) { return s.containsIgnoreCase ("on") ? 1.0f : 0.0f; });
            p.freq = addParam (id + "freq", nm + " Frequency", logRange (20.0f, 20000.0f), hz, hzIn);
            p.gain = addParam (id + "gain", nm + " Gain", { -24.0f, 24.0f }, db, num);
            p.q = addParam (id + "q", nm + " Q", logRange (0.1f, 12.0f), [] (float x) { return String (x, 2); }, num);
            p.slope = addParam (id + "slope", nm + " Slope", { 0.0f, 3.0f, 1.0f },
                                [] (float x) { const char* s[] = { "6 dB/Oct", "12 dB/Oct", "24 dB/Oct", "48 dB/Oct" }; return String (s[jlimit (0, 3, roundToInt (x))]); },
                                [] (const String& s) { auto v = s.getIntValue(); return v >= 48 ? 3.0f : v >= 24 ? 2.0f : v >= 12 ? 1.0f : 0.0f; });
            p.threshold = addParam (id + "thr", nm + " Threshold", { -60.0f, 0.0f }, [] (float x) { return String (x, 1) + " dB"; }, num);
            p.range = addParam (id + "range", nm + " Range", { -24.0f, 24.0f }, db, num);
            p.on->attachToCurrentValue (v.on);
            p.freq->attachToCurrentValue (v.freq);
            p.gain->attachToCurrentValue (v.gain);
            p.q->attachToCurrentValue (v.q);
            p.slope->attachToCurrentValue (v.slope);
            p.threshold->attachToCurrentValue (v.threshold);
            p.range->attachToCurrentValue (v.range);
        }
        outputValue.referTo (state, "outputGain", um, 0.0f);
        autoGainValue.referTo (state, "autoGain", um, false);
        outputParam = addParam ("outputGain", "Output Gain", { -24.0f, 24.0f }, db, num);
        outputParam->attachToCurrentValue (outputValue);
        lastLatency = core.usesSpectral();
        state.addListener (&latencyWatch);
    }

    ~ChannelEQPlugin() override
    {
        state.removeListener (&latencyWatch);
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "EQ"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    bool needsConstantBufferSize() override             { return false; }
    double getLatencySeconds() override                 { return usesSpectral() ? ChannelEQ::SpectralStage::latency / sampleRate : 0.0; }
    double getTailLength() const override               { return usesSpectral() ? ChannelEQ::SpectralStage::latency / sampleRate : 0.0; }

    bool usesSpectral() const
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            const auto& v = values[(size_t) b];
            if (v.on.get() > 0.5f && v.mode.get() == ChannelEQ::spectralMode && ChannelEQ::hasGain (v.shape.get())) return true;
        }
        return false;
    }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sampleRate = info.sampleRate;
        pull();
        core.prepare (info.sampleRate);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    // the band as it is now (automation included)
    ChannelEQ::BandParams band (int b) const
    {
        const auto& p = params[(size_t) b];
        const auto& v = values[(size_t) b];
        ChannelEQ::BandParams x;
        x.on = p.on->getCurrentValue() > 0.5f;
        x.shape = jlimit (0, ChannelEQ::numShapes - 1, v.shape.get());
        x.freq = p.freq->getCurrentValue();
        x.gainDb = p.gain->getCurrentValue();
        x.q = p.q->getCurrentValue();
        x.slope = roundToInt (p.slope->getCurrentValue());
        x.stereo = jlimit (0, 4, v.stereo.get());
        x.mode = jlimit (0, 2, v.mode.get());
        x.threshold = p.threshold->getCurrentValue();
        x.range = p.range->getCurrentValue();
        return x;
    }
    std::array<ChannelEQ::BandParams, ChannelEQ::numBands> bands() const
    {
        std::array<ChannelEQ::BandParams, ChannelEQ::numBands> a;
        for (int b = 0; b < ChannelEQ::numBands; ++b) a[(size_t) b] = band (b);
        return a;
    }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        pull();
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        float* chans[2] = { buf.getWritePointer (0, rc.bufferStartSample),
                            nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        const int mode = analyzerWanted.load() && ! rc.isRendering ? analyzerMode.load() : 0;
        if (mode == 2) feed (chans, nch, rc.bufferNumSamples);          // pre
        core.process (chans, nch, rc.bufferNumSamples);
        if (mode == 1) feed (chans, nch, rc.bufferNumSamples);          // post
        for (int b = 0; b < ChannelEQ::numBands; ++b) dynNow[(size_t) b] = core.dynamicNow (b);
        autoGainNow = core.autoGainDb();
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        for (auto& x : values) te::copyPropertiesToCachedValues (v, x.on, x.freq, x.gain, x.q, x.slope, x.threshold, x.range, x.shape, x.stereo, x.mode);
        te::copyPropertiesToCachedValues (v, outputValue, autoGainValue);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    double getSampleRate() const { return sampleRate; }

    // the editor's analyzer: a mono copy of the audio (only while an editor is open), read on the message thread
    std::atomic<bool> analyzerWanted { false };
    std::atomic<int> analyzerMode { 1 };            // 0 off, 1 post (after the EQ), 2 pre
    std::atomic<int> soloBand { -1 };               // band solo: hear only what this band works on
    std::array<std::atomic<float>, ChannelEQ::numBands> dynNow {};
    std::atomic<float> autoGainNow { 0.0f };
    AbstractFifo fifo { 1 << 15 };
    std::vector<float> fifoData = std::vector<float> ((size_t) (1 << 15));
    int readAnalyzer (float* dest, int max)
    {
        int got = 0;
        fifo.read (jmin (max, fifo.getNumReady())).forEach ([&] (int i) { dest[got++] = fifoData[(size_t) i]; });
        return got;
    }
    float spectralMoveAt (int slot) const { return core.spectral.displayMove[(size_t) jlimit (0, 63, slot)].load(); }

    std::unique_ptr<EditorComponent> createEditor() override;

    struct Values { CachedValue<float> on, freq, gain, q, slope, threshold, range; CachedValue<int> shape, stereo, mode; };
    struct Params { te::AutomatableParameter::Ptr on, freq, gain, q, slope, threshold, range; };
    std::array<Values, ChannelEQ::numBands> values;
    std::array<Params, ChannelEQ::numBands> params;
    CachedValue<float> outputValue;
    CachedValue<bool> autoGainValue;
    te::AutomatableParameter::Ptr outputParam;

private:
    ChannelEQ::Core core;
    double sampleRate = 44100.0;
    bool lastLatency = false;

    // a Spectral band switched on / off changes the plugin's delay: the engine is told (the graph is rebuilt)
    struct LatencyWatch : public ValueTree::Listener
    {
        ChannelEQPlugin& owner;
        explicit LatencyWatch (ChannelEQPlugin& o) : owner (o) {}
        void valueTreePropertyChanged (ValueTree&, const Identifier& id) override
        {
            auto s = id.toString();
            if (! (s.endsWith ("mode") || s.endsWith ("on") || s.endsWith ("shape"))) return;
            const bool now = owner.usesSpectral();
            if (now == owner.lastLatency) return;
            owner.lastLatency = now;
            MessageManager::callAsync ([p = te::Plugin::Ptr (&owner)] { p->edit.restartPlayback(); });
        }
    } latencyWatch { *this };

    void feed (float* const* ch, int nch, int n)
    {
        n = jmin (n, fifo.getFreeSpace());
        int k = 0;
        fifo.write (n).forEach ([&] (int i)
        {
            fifoData[(size_t) i] = nch > 1 ? 0.5f * (ch[0][k] + ch[1][k]) : ch[0][k];
            ++k;
        });
    }

    void pull()
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b) core.setBand (b, band (b));
        core.setOutputDb (outputParam->getCurrentValue());
        core.setAutoGain (autoGainValue.get());
        core.setSolo (soloBand.load());
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelEQPlugin)
};
inline const char* ChannelEQPlugin::xmlTypeName = "MaxChannelEQ";

//==============================================================================
// The Channel EQ window: the bands' switches on top (right-click: shape, slope, stereo, Static / Dynamic / Spectral,
// solo), a big graph (drag a point: left / right = frequency, up / down = gain, wheel or Option-drag = Q; double-click =
// on / off), the analyzer behind it, a Dynamic / Spectral band's range and live movement, and the numbers below
// (drag up / down, double-click = default)
class ChannelEQEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit ChannelEQEditor (ChannelEQPlugin& p) : plugin (p)
    {
        plugin.analyzerWanted = true;
        plugin.analyzerMode = jlimit (0, 2, (int) plugin.state.getProperty ("analyzerMode", 1));
        setSize (900, 470);
        constrainer.setMinimumSize (660, 380);
        startTimerHz (30);
    }
    ~ChannelEQEditor() override { plugin.analyzerWanted = false; plugin.soloBand = -1; }

    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    static Colour bandColour (int b)
    {
        const uint32 c[] = { 0xffe0485a, 0xffe8843a, 0xffe2bd2a, 0xff3cc864, 0xff1fd3ae, 0xff20a8e0, 0xff8a63ec, 0xffd94fd6 };
        return Colour (c[jlimit (0, 7, b)]);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        header = r.removeFromTop (38);
        strip = r.removeFromBottom (108);
        graph = r.reduced (10, 6);
        auto hb = header.reduced (10, 6);
        outputCell = hb.removeFromRight (110);
        hb.removeFromRight (6);
        autoGainButton = hb.removeFromRight (80);
        hb.removeFromRight (6);
        analyzerButton = hb.removeFromRight (104);
        hb.removeFromRight (10);
        cols.clear();
        const int w = hb.getWidth() / ChannelEQ::numBands;
        for (int b = 0; b < ChannelEQ::numBands; ++b) cols.add (hb.removeFromLeft (w));
        auto sb = strip.reduced (10, 6);
        labelCol = sb.removeFromLeft (44);
        stripCols.clear();
        const int sw = sb.getWidth() / ChannelEQ::numBands;
        for (int b = 0; b < ChannelEQ::numBands; ++b) stripCols.add (sb.removeFromLeft (sw).reduced (3, 0));
    }

    void paint (Graphics& g) override
    {
        const auto& c = P();
        g.fillAll (Colour (0xff1d1d1d));
        const auto bands = plugin.bands();
        const double sr = rate();
        float dynNow[ChannelEQ::numBands];
        for (int b = 0; b < ChannelEQ::numBands; ++b) dynNow[b] = bands[(size_t) b].mode == ChannelEQ::dynamicMode ? plugin.dynNow[(size_t) b].load() : 0.0f;
        const int solo = plugin.soloBand.load();

        // ---- header
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = cols[b].reduced (3, 0).toFloat();
            const auto& bp = bands[(size_t) b];
            const bool hot = b == selected;
            g.setColour (bp.on ? bandColour (b).withAlpha (hot ? 0.95f : 0.75f) : Colour (0xff333333));
            g.fillRoundedRectangle (r, 6.0f);
            if (hot) { g.setColour (Colours::white.withAlpha (0.85f)); g.drawRoundedRectangle (UI::crisp (r), 6.0f, 1.0f); }
            if (solo == b) { g.setColour (Colour (0xffffd24a)); g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f); }
            auto ink = bp.on ? Colours::white : c.text3;
            drawShapeSymbol (g, bp.shape, r.removeFromLeft (r.getHeight() + 2).reduced (6.0f, 5.0f), ink);
            // badges: D / S (mode), L R M S (stereo)
            String badge;
            if (bp.mode == ChannelEQ::dynamicMode && ChannelEQ::hasGain (bp.shape)) badge << "D";
            if (bp.mode == ChannelEQ::spectralMode && ChannelEQ::hasGain (bp.shape)) badge << "SP";
            if (bp.stereo != ChannelEQ::stereo) badge << (badge.isEmpty() ? "" : " ") << String::charToString (ChannelEQ::stereoName (bp.stereo)[0]);
            g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            if (badge.isNotEmpty())
            {
                auto br = r.removeFromRight ((float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (9.0f), Font::bold), badge) + 8.0f).reduced (0, 6.0f).translated (-3.0f, 0);
                g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (br, 3.0f);
                g.setColour (ink); g.setFont (FontOptions (UI::fs (9.0f), Font::bold)); g.drawText (badge, br, Justification::centred);
                g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            }
            g.setColour (ink);
            if (GlyphArrangement::getStringWidth (FontOptions (UI::fs (10.5f), Font::bold), shortShape (bp.shape)) <= r.getWidth() - 2)
                g.drawText (shortShape (bp.shape), r.withTrimmedRight (2), Justification::centredLeft, false);
        }
        pill (g, analyzerButton, plugin.analyzerMode.load() > 0, String (std::array<const char*, 3> { "Analyzer Off", "Analyzer: Post", "Analyzer: Pre" }[(size_t) jlimit (0, 2, plugin.analyzerMode.load())]));
        {
            String ag = "Auto Gain";
            if (plugin.autoGainValue.get()) { auto v = plugin.autoGainNow.load(); ag = (v > 0 ? "+" : "") + String (v, 1) + " dB"; }
            pill (g, autoGainButton, plugin.autoGainValue.get(), ag);
        }
        drawValueCell (g, outputCell, "OUTPUT", plugin.outputParam.get());

        // ---- graph
        auto gr = graph.toFloat();
        g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (gr, 8.0f);
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (graph);
            g.setFont (FontOptions (UI::fs (10.0f)));
            for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
            {
                auto x = (float) freqToX (f);
                g.setColour (Colours::white.withAlpha (f == 100.0 || f == 1000.0 || f == 10000.0 ? 0.10f : 0.05f));
                g.fillRect (x, gr.getY(), 1.0f, gr.getHeight());
                g.setColour (c.text3);
                g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "k" : String ((int) f), Rectangle<float> (x + 3, gr.getBottom() - 15, 30, 12), Justification::centredLeft);
            }
            for (int d = -range; d <= range; d += 6)
            {
                auto y = (float) dbToY (d);
                g.setColour (Colours::white.withAlpha (d == 0 ? 0.16f : 0.05f));
                g.fillRect (gr.getX(), y, gr.getWidth(), 1.0f);
                if (d != -range && d != range)
                {
                    g.setColour (c.text3);
                    g.drawText ((d > 0 ? "+" : "") + String (d), Rectangle<float> (gr.getRight() - 34, y - 12, 30, 11), Justification::centredRight);
                }
            }
            if (solo >= 0)
            {
                g.setColour (Colour (0xffffd24a)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText ("SOLO  Band " + String (solo + 1) + "  (click the band's switch with Option to stop)", gr.reduced (10, 6).removeFromTop (14), Justification::centredLeft);
            }
            // analyzer behind everything
            if (plugin.analyzerMode.load() > 0 && ! spectrum.empty())
            {
                Path sp;
                const int n = (int) spectrum.size();
                sp.startNewSubPath (gr.getX(), gr.getBottom());
                for (int i = 0; i < n; ++i)
                {
                    const float x = gr.getX() + gr.getWidth() * (float) i / (float) (n - 1);
                    const float y = gr.getBottom() - gr.getHeight() * jlimit (0.0f, 1.0f, (spectrum[(size_t) i] + 84.0f) / 84.0f);
                    sp.lineTo (x, y);
                }
                sp.lineTo (gr.getRight(), gr.getBottom());
                sp.closeSubPath();
                g.setColour (Colours::white.withAlpha (0.10f)); g.fillPath (sp);
                g.setColour (Colours::white.withAlpha (0.22f)); g.strokePath (sp, PathStrokeType (1.0f));
            }
            const int steps = jmax (64, (int) gr.getWidth() / 2);
            auto curve = [&] (int only, const float* extra)
            {
                Path p;
                for (int i = 0; i <= steps; ++i)
                {
                    const double x = gr.getX() + gr.getWidth() * i / steps;
                    const double y = dbToY (ChannelEQ::magnitudeDb (bands, xToFreq (x), sr, only, extra));
                    if (i == 0) p.startNewSubPath ((float) x, (float) y); else p.lineTo ((float) x, (float) y);
                }
                return p;
            };
            auto toZero = [&] (Path p) { p.lineTo (gr.getRight(), (float) dbToY (0)); p.lineTo (gr.getX(), (float) dbToY (0)); p.closeSubPath(); return p; };
            // Dynamic / Spectral bands: where they can go (the range), a dashed edge
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                const auto& bp = bands[(size_t) b];
                if (! bp.on || bp.mode == ChannelEQ::staticMode || ! ChannelEQ::hasGain (bp.shape) || std::abs (bp.range) < 0.05f) continue;
                float ex[ChannelEQ::numBands] {}; ex[b] = bp.range;
                auto edge = curve (b, ex), base = curve (b, nullptr);
                Path zone (edge);
                for (int i = steps; i >= 0; --i)
                {
                    const double x = gr.getX() + gr.getWidth() * i / steps;
                    zone.lineTo ((float) x, (float) dbToY (ChannelEQ::magnitudeDb (bands, xToFreq (x), sr, b)));
                }
                zone.closeSubPath();
                g.setColour (bandColour (b).withAlpha (0.10f)); g.fillPath (zone);
                Path dashed; const float dl[] = { 4.0f, 3.0f };
                PathStrokeType (1.0f).createDashedStroke (dashed, edge, dl, 2);
                g.setColour (bandColour (b).withAlpha (0.6f)); g.fillPath (dashed);
                (void) base;
            }
            if (selected >= 0 && bands[(size_t) selected].on)
            {
                auto p = curve (selected, dynNow);
                g.setColour (bandColour (selected).withAlpha (0.18f)); g.fillPath (toZero (p));
                g.setColour (bandColour (selected).withAlpha (0.75f)); g.strokePath (p, PathStrokeType (1.2f));
            }
            // Spectral bands working now: a glow along the bottom of what they turn down
            bool anySpectral = false;
            for (auto& bp : bands) anySpectral = anySpectral || (bp.on && bp.mode == ChannelEQ::spectralMode && ChannelEQ::hasGain (bp.shape));
            if (anySpectral)
            {
                Path sm;
                sm.startNewSubPath (gr.getX(), (float) dbToY (0));
                for (int i = 0; i < 64; ++i)
                    sm.lineTo (gr.getX() + gr.getWidth() * (i + 0.5f) / 64.0f, (float) dbToY (spectralShown[(size_t) i]));
                sm.lineTo (gr.getRight(), (float) dbToY (0));
                g.setColour (Colour (0xffffd24a).withAlpha (0.55f)); g.strokePath (sm, PathStrokeType (1.2f));
            }
            {
                auto p = curve (-1, dynNow);
                g.setColour (Colour (0xffeaeaea).withAlpha (0.07f)); g.fillPath (toZero (p));
                g.setColour (Colour (0xfff0f0f0)); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                auto pt = handleOf (b, bands);
                const bool on = bands[(size_t) b].on;
                const float rad = b == selected ? 8.0f : 6.5f;
                auto col = bandColour (b);
                g.setColour (on ? col : col.withSaturation (0.15f).withAlpha (0.55f));
                g.fillEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt));
                g.setColour (b == selected ? Colours::white : Colours::black.withAlpha (0.45f));
                g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt), b == selected ? 1.6f : 1.0f);
                if (bands[(size_t) b].mode != ChannelEQ::staticMode && ChannelEQ::hasGain (bands[(size_t) b].shape))
                {
                    g.setColour (col.withAlpha (0.9f));
                    g.drawEllipse (Rectangle<float> (rad * 2 + 6, rad * 2 + 6).withCentre (pt), 1.0f);
                }
                g.setColour (Colours::black.withAlpha (on ? 0.75f : 0.5f)); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
                g.drawText (String (b + 1), Rectangle<float> (rad * 2, rad * 2).withCentre (pt), Justification::centred);
            }
        }

        // ---- the bands' numbers
        g.setColour (Colour (0xff262626)); g.fillRect (strip);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (strip.withHeight (1));
        {
            auto lr = labelCol; lr.removeFromTop (4);
            const int rowH = (lr.getHeight() - 8) / 5;
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (8.5f), Font::bold));
            for (auto* t : { "FREQ", "GAIN", "Q", "THRESH", "RANGE" }) g.drawText (t, lr.removeFromTop (rowH), Justification::centredLeft);
        }
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = stripCols[b];
            const auto& pr = plugin.params[(size_t) b];
            const auto& bp = bands[(size_t) b];
            const float alpha = bp.on ? 1.0f : 0.45f;
            const bool dynOn = bp.mode != ChannelEQ::staticMode && ChannelEQ::hasGain (bp.shape);
            r.removeFromTop (4);
            const int rowH = (r.getHeight() - 8) / 5;
            drawValueLine (g, r.removeFromTop (rowH), pr.freq.get(), alpha, b == selected ? bandColour (b) : Colour());
            drawValueLine (g, r.removeFromTop (rowH), ChannelEQ::isCut (bp.shape) ? pr.slope.get() : (ChannelEQ::hasGain (bp.shape) ? pr.gain.get() : nullptr), alpha, {});
            drawValueLine (g, r.removeFromTop (rowH), ChannelEQ::hasQ (bp.shape) ? pr.q.get() : nullptr, alpha, {});
            drawValueLine (g, r.removeFromTop (rowH), dynOn ? pr.threshold.get() : nullptr, alpha, {});
            drawValueLine (g, r.removeFromTop (rowH), dynOn ? pr.range.get() : nullptr, alpha, {});
            if (b > 0) { g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (stripCols[b].getX() - 3, strip.getY() + 8, 1, strip.getHeight() - 16); }
        }
    }

    //==========================================================================
    void mouseDown (const MouseEvent& e) override
    {
        drag = {};
        auto pos = e.position;
        for (int b = 0; b < ChannelEQ::numBands; ++b)
            if (cols[b].contains (e.getPosition()))
            {
                selected = b;
                if (e.mods.isPopupMenu()) { showBandMenu (b); return; }
                if (e.mods.isAltDown()) { plugin.soloBand = plugin.soloBand.load() == b ? -1 : b; repaint(); return; }
                auto& prm = *plugin.params[(size_t) b].on;
                beginEdit ("Channel EQ Band On / Off");
                prm.setParameter (prm.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification);
                repaint(); return;
            }
        if (analyzerButton.contains (e.getPosition()))
        {
            const int m = (plugin.analyzerMode.load() + 1) % 3;
            plugin.analyzerMode = m;
            plugin.state.setProperty ("analyzerMode", m, nullptr);
            spectrum.clear();
            repaint(); return;
        }
        if (autoGainButton.contains (e.getPosition()))
        {
            beginEdit ("Channel EQ Auto Gain");
            plugin.autoGainValue = ! plugin.autoGainValue.get();
            repaint(); return;
        }
        if (auto* prm = valueParamAt (e.getPosition()))
        {
            beginEdit ("Channel EQ");
            drag.param = prm; drag.startNorm = prm->getCurrentNormalisedValue(); drag.startY = pos.y;
            prm->parameterChangeGestureBegin();
            return;
        }
        if (graph.contains (e.getPosition()))
        {
            const auto bands = plugin.bands();
            int best = -1; float bestD = 16.0f;
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                auto d = handleOf (b, bands).getDistanceFrom (pos);
                if (d < bestD) { bestD = d; best = b; }
            }
            selected = best;
            if (best >= 0 && e.mods.isPopupMenu()) { showBandMenu (best); return; }
            if (best >= 0)
            {
                beginEdit ("Channel EQ");
                drag.band = best;
                drag.qMode = e.mods.isAltDown();
                drag.startY = pos.y;
                drag.startNorm = plugin.params[(size_t) best].q->getCurrentNormalisedValue();
                auto& pr = plugin.params[(size_t) best];
                if (! bands[(size_t) best].on) pr.on->setParameter (1.0f, sendNotification);
                for (auto* x : { pr.freq.get(), pr.gain.get(), pr.q.get() }) x->parameterChangeGestureBegin();
            }
            repaint();
        }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        if (drag.param != nullptr)
        {
            drag.param->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + (drag.startY - e.position.y) * 0.005f * fine), sendNotification);
            repaint(); return;
        }
        if (drag.band < 0) return;
        auto& pr = plugin.params[(size_t) drag.band];
        const int shape = plugin.values[(size_t) drag.band].shape.get();
        if (drag.qMode)
            pr.q->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + (drag.startY - e.position.y) * 0.004f * fine), sendNotification);
        else
        {
            pr.freq->setParameter ((float) jlimit (20.0, 20000.0, xToFreq (jlimit ((float) graph.getX(), (float) graph.getRight(), e.position.x))), sendNotification);
            if (ChannelEQ::hasGain (shape))
                pr.gain->setParameter ((float) jlimit (-24.0, 24.0, yToDb (e.position.y) * (shape == ChannelEQ::tiltShelf ? 2.0 : 1.0)), sendNotification);
        }
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (drag.param != nullptr) drag.param->parameterChangeGestureEnd();
        if (drag.band >= 0)
        {
            auto& pr = plugin.params[(size_t) drag.band];
            for (auto* x : { pr.freq.get(), pr.gain.get(), pr.q.get() }) x->parameterChangeGestureEnd();
        }
        drag = {};
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* prm = valueParamAt (e.getPosition()))
        {
            beginEdit ("Channel EQ Default");
            if (auto d = prm->getDefaultValue()) prm->setParameter (*d, sendNotification);
            repaint(); return;
        }
        if (graph.contains (e.getPosition()) && selected >= 0)
        {
            auto& prm = *plugin.params[(size_t) selected].on;
            beginEdit ("Channel EQ Band On / Off");
            prm.setParameter (prm.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification);
            repaint();
        }
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        te::AutomatableParameter* prm = valueParamAt (e.getPosition());
        if (prm == nullptr && graph.contains (e.getPosition()) && selected >= 0) prm = plugin.params[(size_t) selected].q.get();
        if (prm == nullptr) return;
        const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        prm->setNormalisedParameter (jlimit (0.0f, 1.0f, prm->getCurrentNormalisedValue() + step), sendNotification);
        repaint();
    }

    int selected = 3;

private:
    ChannelEQPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> header, graph, strip, analyzerButton, autoGainButton, outputCell, labelCol;
    Array<Rectangle<int>> cols, stripCols;
    static constexpr int range = 24;
    struct Drag { int band = -1; bool qMode = false; float startY = 0, startNorm = 0; te::AutomatableParameter* param = nullptr; } drag;
    int64 lastHash = 0;
    std::array<float, 64> spectralShown {};

    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    dsp::FFT fft { fftOrder };
    std::vector<float> ring = std::vector<float> ((size_t) fftSize, 0.0f);
    int ringPos = 0;
    std::vector<float> spectrum;

    double rate() const { return plugin.getSampleRate() > 0 ? plugin.getSampleRate() : 48000.0; }
    void beginEdit (const String& what) { plugin.edit.getUndoManager().beginNewTransaction (what); }

    static String shortShape (int s)
    {
        const char* n[] = { "Bell", "Low", "High", "Cut", "Cut", "Notch", "Band", "Tilt" };
        return n[jlimit (0, 7, s)];
    }

    void showBandMenu (int b)
    {
        auto& v = plugin.values[(size_t) b];
        auto& pr = plugin.params[(size_t) b];
        PopupMenu m, shapes, slopes, stereoM, modes;
        for (int s = 0; s < ChannelEQ::numShapes; ++s)
            shapes.addItem (ChannelEQ::shapeName (s), true, v.shape.get() == s, [this, b, s]
            {
                beginEdit ("Channel EQ Shape");
                auto& vv = plugin.values[(size_t) b];
                vv.shape = s;
                if (! ChannelEQ::hasGain (s)) vv.mode = ChannelEQ::staticMode;
                plugin.params[(size_t) b].on->setParameter (1.0f, sendNotification);
                repaint();
            });
        m.addSubMenu ("Shape", shapes);
        if (ChannelEQ::isCut (v.shape.get()))
        {
            const char* sl[] = { "6 dB/Oct", "12 dB/Oct", "24 dB/Oct", "48 dB/Oct" };
            for (int i = 0; i < 4; ++i)
                slopes.addItem (sl[i], true, roundToInt (pr.slope->getCurrentValue()) == i, [this, b, i] { beginEdit ("Channel EQ Slope"); plugin.params[(size_t) b].slope->setParameter ((float) i, sendNotification); repaint(); });
            m.addSubMenu ("Slope", slopes);
        }
        for (int s = 0; s < 5; ++s)
            stereoM.addItem (ChannelEQ::stereoName (s), true, v.stereo.get() == s, [this, b, s] { beginEdit ("Channel EQ Stereo"); plugin.values[(size_t) b].stereo = s; repaint(); });
        m.addSubMenu ("Stereo Placement", stereoM);
        const bool canDyn = ChannelEQ::hasGain (v.shape.get());
        for (int md = 0; md < 3; ++md)
            modes.addItem (String (ChannelEQ::modeName (md)) + (md == 2 ? String (" (adds ") + String (roundToInt (1000.0 * ChannelEQ::SpectralStage::latency / rate())) + " ms latency)" : String()),
                           canDyn || md == 0, v.mode.get() == md, [this, b, md]
                           {
                               beginEdit ("Channel EQ Mode");
                               plugin.values[(size_t) b].mode = md;
                               if (md != 0 && std::abs (plugin.params[(size_t) b].range->getCurrentValue()) < 0.1f) plugin.params[(size_t) b].range->setParameter (-6.0f, sendNotification);
                               repaint();
                           });
        m.addSubMenu ("Mode", modes);
        m.addSeparator();
        m.addItem ("Solo (hear only this band)", true, plugin.soloBand.load() == b, [this, b] { plugin.soloBand = plugin.soloBand.load() == b ? -1 : b; repaint(); });
        m.addItem ("Reset Band", [this, b]
        {
            beginEdit ("Channel EQ Reset Band");
            const auto d = ChannelEQ::defaults (b);
            auto& p2 = plugin.params[(size_t) b];
            auto& v2 = plugin.values[(size_t) b];
            v2.shape = d.shape; v2.stereo = 0; v2.mode = 0;
            p2.on->setParameter (d.on ? 1.0f : 0.0f, sendNotification); p2.freq->setParameter (d.freq, sendNotification);
            p2.gain->setParameter (0.0f, sendNotification); p2.q->setParameter (d.q, sendNotification); p2.slope->setParameter ((float) d.slope, sendNotification);
            p2.threshold->setParameter (-24.0f, sendNotification); p2.range->setParameter (-6.0f, sendNotification);
            repaint();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    double freqToX (double f) const { auto gr = graph.toDouble(); return gr.getX() + gr.getWidth() * std::log (f / 20.0) / std::log (1000.0); }
    double xToFreq (double x) const { auto gr = graph.toDouble(); return 20.0 * std::pow (1000.0, (x - gr.getX()) / gr.getWidth()); }
    double dbToY (double d) const { auto gr = graph.toDouble().reduced (0, 14); return gr.getCentreY() - d / range * gr.getHeight() * 0.5; }
    double yToDb (double y) const { auto gr = graph.toDouble().reduced (0, 14); return (gr.getCentreY() - y) / (gr.getHeight() * 0.5) * range; }

    Point<float> handleOf (int b, const std::array<ChannelEQ::BandParams, ChannelEQ::numBands>& bands) const
    {
        const auto& p = bands[(size_t) b];
        double db = 0.0;
        if (ChannelEQ::isCut (p.shape))
            db = p.on ? ChannelEQ::magnitudeDb (bands, p.freq, rate(), b) : 0.0;     // on the cut's own curve
        else if (p.shape == ChannelEQ::tiltShelf) db = p.gainDb * 0.5;
        else if (ChannelEQ::hasGain (p.shape)) db = p.gainDb;
        return { (float) freqToX (p.freq), (float) dbToY (db) };
    }

    te::AutomatableParameter* valueParamAt (Point<int> pos)
    {
        if (outputCell.contains (pos)) return plugin.outputParam.get();
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = stripCols[b];
            if (! r.contains (pos)) continue;
            r.removeFromTop (4);
            const int rowH = (r.getHeight() - 8) / 5;
            const auto& pr = plugin.params[(size_t) b];
            const int shape = plugin.values[(size_t) b].shape.get();
            const bool dynOn = plugin.values[(size_t) b].mode.get() != ChannelEQ::staticMode && ChannelEQ::hasGain (shape);
            selected = b;
            if (r.removeFromTop (rowH).contains (pos)) return pr.freq.get();
            if (r.removeFromTop (rowH).contains (pos)) return ChannelEQ::isCut (shape) ? pr.slope.get() : (ChannelEQ::hasGain (shape) ? pr.gain.get() : nullptr);
            if (r.removeFromTop (rowH).contains (pos)) return ChannelEQ::hasQ (shape) ? pr.q.get() : nullptr;
            if (r.removeFromTop (rowH).contains (pos)) return dynOn ? pr.threshold.get() : nullptr;
            return dynOn ? pr.range.get() : nullptr;
        }
        return nullptr;
    }

    void pill (Graphics& g, Rectangle<int> r, bool on, const String& text)
    {
        auto rr = r.toFloat();
        g.setColour (on ? Colour (0xff444444) : Colour (0xff2c2c2c)); g.fillRoundedRectangle (rr, rr.getHeight() * 0.5f);
        g.setColour (on ? P().text : P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (text, rr, Justification::centred);
    }

    void drawValueLine (Graphics& g, Rectangle<int> r, te::AutomatableParameter* prm, float alpha, Colour mark)
    {
        auto rr = r.reduced (0, 1).toFloat();
        if (! mark.isTransparent()) { g.setColour (mark.withAlpha (0.16f)); g.fillRoundedRectangle (rr, 4.0f); }
        g.setColour (P().text.withAlpha (prm != nullptr ? alpha : 0.25f)); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (prm != nullptr ? prm->getCurrentValueAsString() : String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), rr, Justification::centred, true);
    }

    void drawValueCell (Graphics& g, Rectangle<int> r, const String& label, te::AutomatableParameter* prm)
    {
        auto rr = r.toFloat();
        g.setColour (Colour (0xff2c2c2c)); g.fillRoundedRectangle (rr, rr.getHeight() * 0.5f);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (8.5f), Font::bold));
        g.drawText (label, rr.reduced (10, 0), Justification::centredLeft);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.5f)));
        if (prm) g.drawText (prm->getCurrentValueAsString(), rr.reduced (10, 0), Justification::centredRight);
    }

    void drawShapeSymbol (Graphics& g, int shape, Rectangle<float> r, Colour ink)
    {
        Path p;
        const float x0 = r.getX(), x1 = r.getRight(), y0 = r.getY(), y1 = r.getBottom(), ym = r.getCentreY(), w = r.getWidth();
        switch (shape)
        {
            case ChannelEQ::lowCut:    p.startNewSubPath (x0, y1); p.quadraticTo (x0 + w * 0.35f, ym - 1, x0 + w * 0.55f, ym - 2); p.lineTo (x1, ym - 2); break;
            case ChannelEQ::highCut:   p.startNewSubPath (x0, ym - 2); p.lineTo (x0 + w * 0.45f, ym - 2); p.quadraticTo (x0 + w * 0.65f, ym - 1, x1, y1); break;
            case ChannelEQ::lowShelf:  p.startNewSubPath (x0, y0 + 2); p.lineTo (x0 + w * 0.3f, y0 + 2); p.cubicTo (x0 + w * 0.5f, y0 + 2, x0 + w * 0.5f, ym + 2, x0 + w * 0.7f, ym + 2); p.lineTo (x1, ym + 2); break;
            case ChannelEQ::highShelf: p.startNewSubPath (x0, ym + 2); p.lineTo (x0 + w * 0.3f, ym + 2); p.cubicTo (x0 + w * 0.5f, ym + 2, x0 + w * 0.5f, y0 + 2, x0 + w * 0.7f, y0 + 2); p.lineTo (x1, y0 + 2); break;
            case ChannelEQ::notch:     p.startNewSubPath (x0, y0 + 3); p.lineTo (x0 + w * 0.4f, y0 + 3); p.lineTo (r.getCentreX(), y1); p.lineTo (x0 + w * 0.6f, y0 + 3); p.lineTo (x1, y0 + 3); break;
            case ChannelEQ::bandPass:  p.startNewSubPath (x0, y1); p.quadraticTo (r.getCentreX(), y0 - 4, x1, y1); break;
            case ChannelEQ::tiltShelf: p.startNewSubPath (x0, y1 - 2); p.lineTo (x0 + w * 0.3f, y1 - 2); p.lineTo (x0 + w * 0.7f, y0 + 2); p.lineTo (x1, y0 + 2); break;
            default:                   p.startNewSubPath (x0, ym + 3); p.cubicTo (x0 + w * 0.35f, ym + 3, x0 + w * 0.4f, y0, r.getCentreX(), y0); p.cubicTo (x0 + w * 0.6f, y0, x0 + w * 0.65f, ym + 3, x1, ym + 3); break;
        }
        g.setColour (ink); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void timerCallback() override
    {
        int64 h = plugin.analyzerMode.load() * 7 + plugin.soloBand.load() * 13 + (plugin.autoGainValue.get() ? 1 : 0);
        for (auto p : plugin.getAutomatableParameters()) h = h * 31 + (int64) (p->getCurrentValue() * 1000.0f);
        for (auto& v : plugin.values) h = h * 31 + v.shape.get() * 100 + v.stereo.get() * 10 + v.mode.get();
        for (auto& d : plugin.dynNow) h = h * 31 + (int64) (d.load() * 50.0f);
        h = h * 31 + (int64) (plugin.autoGainNow.load() * 100.0f);
        bool changed = h != lastHash;
        lastHash = h;
        for (int i = 0; i < 64; ++i)
        {
            const float v = plugin.spectralMoveAt (i);
            auto& s = spectralShown[(size_t) i];
            const float ns = v < s ? v : s + (v - s) * 0.2f;
            if (std::abs (ns - s) > 0.01f) changed = true;
            s = ns;
        }
        if (plugin.analyzerMode.load() > 0 && updateSpectrum()) changed = true;
        if (changed) repaint();
    }

    bool updateSpectrum()
    {
        float tmp[4096];
        int total = 0;
        for (;;)
        {
            const int got = plugin.readAnalyzer (tmp, 4096);
            if (got <= 0) break;
            for (int i = 0; i < got; ++i) { ring[(size_t) ringPos] = tmp[i]; ringPos = (ringPos + 1) % fftSize; }
            total += got;
        }
        const int cols = jmax (32, graph.getWidth() / 3);
        if ((int) spectrum.size() != cols) spectrum.assign ((size_t) cols, -120.0f);
        if (total == 0)
        {
            bool any = false;
            for (auto& v : spectrum) { v = jmax (-120.0f, v - 1.5f); any = any || v > -100.0f; }
            return any;
        }
        std::vector<float> buf ((size_t) fftSize * 2, 0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
            buf[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)] * w;
        }
        fft.performFrequencyOnlyForwardTransform (buf.data());
        const double sr = rate();
        const float norm = 2.0f / (fftSize * 0.5f);
        for (int c = 0; c < cols; ++c)
        {
            const double f0 = 20.0 * std::pow (1000.0, (double) c / cols), f1 = 20.0 * std::pow (1000.0, (double) (c + 1) / cols);
            int b0 = jlimit (1, fftSize / 2 - 1, (int) std::floor (f0 / sr * fftSize)), b1 = jlimit (b0, fftSize / 2 - 1, (int) std::ceil (f1 / sr * fftSize));
            float m = 0; for (int b = b0; b <= b1; ++b) m = jmax (m, buf[(size_t) b]);
            const float db = Decibels::gainToDecibels (m * norm, -120.0f) + 3.0f * (float) std::log2 (jmax (20.0, f0) / 1000.0);
            auto& v = spectrum[(size_t) c];
            v = db > v ? v + (db - v) * 0.6f : jmax (db, v - 1.2f);
        }
        return true;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> ChannelEQPlugin::createEditor() { return std::make_unique<ChannelEQEditor> (*this); }
