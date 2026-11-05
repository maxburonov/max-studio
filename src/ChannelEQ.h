#pragma once
#include "Common.h"
#include "MaxLook.h"

//==============================================================================
// Max EQ (Max Studio's own channel EQ). 8 bands, each with its own shape (Bell, Low / High Shelf, Low / High Cut 6-48 dB/oct, Notch,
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
    constexpr int numBands = 24, numShapes = 8;     // up to 24 bands; a band is added where you double-click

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
    inline int defaultShape (int band) { const int s[] = { lowCut, lowShelf, bell, bell, bell, bell, highShelf, highCut }; return band < 8 ? s[band] : (int) bell; }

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
            case 7:  b.on = false; b.freq = 18000.0f; b.q = 0.71f; b.slope = 2; break;
            default: b.on = false; b.freq = 1000.0f;  b.q = 1.0f; break;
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
    // Track: the voice's pitch, so a band can follow one of its harmonics (the boxy resonance moves with the note).
    // YIN on the signal decimated to ~12 kHz (a 43 ms window, a new estimate every ~5 ms), 60 .. 1000 Hz; held while
    // there is no clear pitch (breaths, esses), and glided in octaves so a band never jumps.
    struct PitchTracker
    {
        static constexpr int W = 512, maxLag = 200, hop = 64;
        double sr = 48000.0; int dec = 4; float decSr = 12000.0f;
        std::vector<float> ring = std::vector<float> ((size_t) (W + maxLag) * 2, 0.0f);
        int pos = 0, sinceHop = 0, decCount = 0; float acc = 0, lp1 = 0, lp2 = 0;
        std::atomic<float> pitch { 0.0f };      // Hz, 0 = none yet
        float shown = 0.0f, confidence = 0.0f;
        void prepare (double rate)
        {
            sr = rate; dec = jmax (1, (int) std::round (rate / 12000.0)); decSr = (float) (rate / dec);
            std::fill (ring.begin(), ring.end(), 0.0f); pos = sinceHop = decCount = 0; acc = lp1 = lp2 = 0; pitch = 0; shown = 0;
        }
        void push (const float* l, const float* r, int n)
        {
            const float a = 1.0f - std::exp (-MathConstants<float>::twoPi * 2500.0f / (float) sr);     // anti-alias before the decimation
            for (int i = 0; i < n; ++i)
            {
                const float x = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
                lp1 += a * (x - lp1); lp2 += a * (lp1 - lp2);
                acc += lp2;
                if (++decCount < dec) continue;
                decCount = 0;
                const float v = acc / (float) dec; acc = 0;
                const int len = W + maxLag;
                ring[(size_t) pos] = v; ring[(size_t) (pos + len)] = v;       // doubled: a window reads without wrapping
                pos = (pos + 1) % len;
                if (++sinceHop >= hop) { sinceHop = 0; estimate(); }
            }
        }
    private:
        float d[maxLag + 1] {};
        void estimate()
        {
            const int len = W + maxLag;
            const float* x = ring.data() + pos;              // the last len samples, oldest first
            double energy = 0; for (int i = 0; i < W; ++i) energy += (double) x[i] * x[i];
            if (energy < 1.0e-5 * W) { confidence = 0; return; }           // silence: keep the last pitch
            const int minLag = (int) (decSr / 1000.0f);
            d[0] = 1.0f; double run = 0;
            for (int t = 1; t <= maxLag; ++t)
            {
                double s2 = 0;
                for (int i = 0; i < W; ++i) { const double df = (double) x[i] - x[i + t]; s2 += df * df; }
                run += s2;
                d[t] = run > 0 ? (float) (s2 * t / run) : 1.0f;           // cumulative mean normalised difference
            }
            int best = -1;
            for (int t = jmax (2, minLag); t < maxLag; ++t)
                if (d[t] < 0.15f) { while (t + 1 < maxLag && d[t + 1] < d[t]) ++t; best = t; break; }
            if (best < 0) { confidence = 0; return; }                       // unvoiced: hold
            const float a = d[best - 1], b = d[best], c = d[best + 1];
            const float frac = (a - 2 * b + c) != 0 ? 0.5f * (a - c) / (a - 2 * b + c) : 0.0f;
            const float hz = decSr / ((float) best + jlimit (-0.5f, 0.5f, frac));
            if (hz < 60.0f || hz > 1000.0f) return;
            confidence = 1.0f - b;
            // glide in octaves (fast, but no jumps): 60 % of the way each estimate
            shown = shown <= 0 ? hz : shown * std::pow (hz / shown, 0.6f);
            pitch = shown;
            (void) len;
        }
    };

    // A long FIR, run as a uniformly partitioned convolution (blocks of 512, FFT 1024). The input history is shared, so a new
    // impulse response is used from the very next block: the old and the new outputs are cross-faded over that one block
    // (no gap, no click, however often the curve changes). The new response is handed over lock-free from the message thread.
    struct FirConv
    {
        static constexpr int B = 512, M = 2 * B, bins = B + 1;
        using Cx = std::complex<float>;
        int P = 16, nch = 2;
        dsp::FFT fft { 10 };
        struct Spectra { std::vector<Cx> h; };          // [ch][partition][bin]
        std::unique_ptr<Spectra> cur, pending;
        std::atomic<int> handover { 0 };                  // 0 free, 1 a new one waits, 2 the audio thread is taking it
        std::vector<Cx> fdl;                              // [ch][partition][bin], a ring
        int fdlPos = 0;
        std::vector<float> inBuf, outBuf, work, prev;     // [ch][...]
        int fill = 0;
        bool hasIr = false;

        void prepare (int taps, int channels)
        {
            nch = channels; P = (taps + B - 1) / B;
            auto mk = [&] { auto x = std::make_unique<Spectra>(); x->h.assign ((size_t) (nch * P * bins), Cx {}); return x; };
            cur = mk(); pending = mk(); accum.assign ((size_t) bins, {});
            fdl.assign ((size_t) (nch * P * bins), Cx {});
            inBuf.assign ((size_t) (nch * B), 0.0f); outBuf.assign ((size_t) (nch * B), 0.0f);
            prev.assign ((size_t) (nch * B), 0.0f); work.assign ((size_t) (2 * M), 0.0f);
            fill = 0; fdlPos = 0; hasIr = false; handover = 0;
        }
        void reset()
        {
            std::fill (fdl.begin(), fdl.end(), Cx {}); std::fill (inBuf.begin(), inBuf.end(), 0.0f);
            std::fill (outBuf.begin(), outBuf.end(), 0.0f); std::fill (prev.begin(), prev.end(), 0.0f); fill = 0;
        }
        static int latency() { return B; }

        // message thread: the impulse response (one per channel) -> partition spectra -> handed over (returns false if busy)
        bool setImpulse (const AudioBuffer<float>& ir)
        {
            int expected = 1;
            handover.compare_exchange_strong (expected, 0);          // a newer one replaces one not taken yet
            if (handover.load() != 0) return false;                   // being taken right now: try again on the next tick
            std::vector<float> buf ((size_t) (2 * M));
            for (int c = 0; c < nch; ++c)
                for (int p = 0; p < P; ++p)
                {
                    std::fill (buf.begin(), buf.end(), 0.0f);
                    const int src = jmin (c, ir.getNumChannels() - 1);
                    for (int i = 0; i < B; ++i) { const int t = p * B + i; if (t < ir.getNumSamples()) buf[(size_t) i] = ir.getSample (src, t); }
                    fft.performRealOnlyForwardTransform (buf.data(), true);
                    auto* dst = pending->h.data() + (size_t) ((c * P + p) * bins);
                    for (int k = 0; k < bins; ++k) dst[k] = { buf[(size_t) (2 * k)], buf[(size_t) (2 * k + 1)] };
                }
            handover = 1;
            return true;
        }

        void process (float* const* ch, int numCh, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < nch; ++c)
                {
                    float* x = ch[jmin (c, numCh - 1)];
                    inBuf[(size_t) (c * B + fill)] = c < numCh ? x[i] : 0.0f;
                }
                for (int c = 0; c < numCh && c < nch; ++c) ch[c][i] = outBuf[(size_t) (c * B + fill)];
                if (++fill == B) { fill = 0; block(); }
            }
        }

    private:
        void block()
        {
            // a new response waiting: take it (both are run for this block and cross-faded)
            bool fade = false, took = false;
            int expected = 1;
            if (handover.compare_exchange_strong (expected, 2))
            {
                std::swap (cur, pending);        // cur = the new one, pending = the old one (used for this block's fade)
                fade = hasIr; hasIr = true; took = true;
            }
            struct Release { std::atomic<int>& h; bool on; ~Release() { if (on) h = 0; } } release { handover, took };   // the slot is free after this block
            if (! hasIr) { std::fill (outBuf.begin(), outBuf.end(), 0.0f); return; }
            fdlPos = (fdlPos + P - 1) % P;
            for (int c = 0; c < nch; ++c)
            {
                // input spectrum of [previous block, this block]
                std::fill (work.begin(), work.end(), 0.0f);
                for (int i = 0; i < B; ++i) { work[(size_t) i] = prev[(size_t) (c * B + i)]; work[(size_t) (B + i)] = inBuf[(size_t) (c * B + i)]; }
                for (int i = 0; i < B; ++i) prev[(size_t) (c * B + i)] = inBuf[(size_t) (c * B + i)];
                fft.performRealOnlyForwardTransform (work.data(), true);
                auto* slot = fdl.data() + (size_t) ((c * P + fdlPos) * bins);
                for (int k = 0; k < bins; ++k) slot[k] = { work[(size_t) (2 * k)], work[(size_t) (2 * k + 1)] };
                auto run = [&] (const Spectra& sp, float* out)
                {
                    auto& acc = accum; std::fill (acc.begin(), acc.end(), Cx {});
                    for (int p = 0; p < P; ++p)
                    {
                        const auto* X = fdl.data() + (size_t) ((c * P + (fdlPos + p) % P) * bins);
                        const auto* H = sp.h.data() + (size_t) ((c * P + p) * bins);
                        for (int k = 0; k < bins; ++k) acc[(size_t) k] += X[k] * H[k];
                    }
                    for (int k = 0; k < bins; ++k) { work[(size_t) (2 * k)] = acc[(size_t) k].real(); work[(size_t) (2 * k + 1)] = acc[(size_t) k].imag(); }
                    fft.performRealOnlyInverseTransform (work.data());
                    for (int i = 0; i < B; ++i) out[i] = work[(size_t) (B + i)];        // overlap-save: the second half
                };
                float* o = outBuf.data() + (size_t) (c * B);
                run (*cur, o);
                if (fade)
                {
                    float old[B];
                    run (*pending, old);
                    for (int i = 0; i < B; ++i) { const float w = (float) (i + 1) / (float) B; o[i] = old[i] + (o[i] - old[i]) * w; }
                }
            }
        }
        std::vector<Cx> accum;
    };

    // Linear Phase: the static bands as one long symmetric FIR (no phase shift at all, the same delay at every frequency),
    // made from the curve itself; left / right in one stereo convolution, Mid / Side bands in a second one when there are any
    struct LinearStage
    {
        static int sizeFor (double sr) { return sr > 100000.0 ? 32768 : sr > 50000.0 ? 16384 : 8192; }
        static int latencyFor (double sr) { return sizeFor (sr) / 2 + FirConv::latency(); }
        int N = 8192;
        FirConv lr, ms;
        std::atomic<bool> msOn { false }, ready { false };
        void prepare (double sr, int)
        {
            N = sizeFor (sr);
            lr.prepare (N, 2); ms.prepare (N, 2);
            ready = false; msOn = false;
        }
        void reset() { lr.reset(); ms.reset(); }
        int latency() const { return N / 2 + FirConv::latency(); }

        // magnitude (linear) at FFT bins -> a windowed, centred FIR
        static AudioBuffer<float> design (const std::vector<std::vector<float>>& mags, int N)
        {
            AudioBuffer<float> ir ((int) mags.size(), N);
            dsp::FFT fft ((int) std::round (std::log2 (N)));
            std::vector<float> buf ((size_t) N * 2);
            for (int c = 0; c < (int) mags.size(); ++c)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int k = 0; k <= N / 2; ++k) { buf[(size_t) (2 * k)] = mags[(size_t) c][(size_t) k]; buf[(size_t) (2 * k + 1)] = 0.0f; }
                fft.performRealOnlyInverseTransform (buf.data());          // zero phase: a symmetric impulse around 0
                for (int i = 0; i < N; ++i)
                {
                    const int src = (i + N / 2) % N;                          // centre it: N/2 samples of delay
                    const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) N);
                    ir.setSample (c, i, buf[(size_t) src] * w);
                }
            }
            return ir;
        }
        // (message thread) returns false when the audio thread is just taking the previous one: call again soon
        bool load (AudioBuffer<float>&& lrIr, AudioBuffer<float>* msIr, double)
        {
            if (! lr.setImpulse (lrIr)) return false;
            if (msIr != nullptr) ms.setImpulse (*msIr);
            msOn = msIr != nullptr;
            ready = true;
            return true;
        }
        void process (float* const* ch, int nch, int n)
        {
            lr.process (ch, nch, n);
            if (msOn.load() && nch > 1)
            {
                for (int i = 0; i < n; ++i) { const float m = 0.5f * (ch[0][i] + ch[1][i]), sd = 0.5f * (ch[0][i] - ch[1][i]); ch[0][i] = m; ch[1][i] = sd; }
                ms.process (ch, 2, n);
                for (int i = 0; i < n; ++i) { const float m = ch[0][i], sd = ch[1][i]; ch[0][i] = m + sd; ch[1][i] = m - sd; }
            }
            else if (msOn.load()) ms.process (ch, 1, n);
        }
    };

    struct Core
    {
        void prepare (double sampleRate)
        {
            sr = sampleRate; reset(); current = target;
            for (auto& d : dyn) d = {};
            spectral.prepare (sampleRate);
            spectral.setBands (target);
            pitch.prepare (sampleRate);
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
            if (tracking) pitch.push (ch[0], numChannels > 1 ? ch[1] : nullptr, numSamples);     // the voice's pitch, before the EQ
            if (spectralDirty) { spectralDirty = false; spectral.setBands (target); }
            for (int start = 0; start < numSamples; start += chunk)
            {
                const int n = jmin (chunk, numSamples - start);
                glide();
                float* c0 = ch[0] + start;
                float* c1 = numChannels > 1 ? ch[1] + start : nullptr;
                float dryL[chunk], dryR[chunk];
                if (solo >= 0) { std::copy (c0, c0 + n, dryL); if (c1) std::copy (c1, c1 + n, dryR); }
                for (int b = 0; b < numBands; ++b)
                    if (! (linear && current[(size_t) b].mode == staticMode)) processBand (b, c0, c1, n);    // (static bands: in the FIR)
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
            if (linear && lin.ready.load()) lin.process (ch, numChannels, numSamples);
            if (spectral.isActive()) spectral.process (ch, numChannels, numSamples);
            // denormals: the states die down to exactly nothing in silence
            for (auto& b : state) for (auto& c : b) for (auto& z : c) { if (std::abs (z.z1) < 1.0e-20) z.z1 = 0; if (std::abs (z.z2) < 1.0e-20) z.z2 = 0; }
        }

        int activeSections() const { int n = 0; for (int b = 0; b < numBands; ++b) n += nsec[b]; return n; }
        float dynamicNow (int band) const { return dyn[(size_t) band].move; }
        SpectralStage spectral;
        LinearStage lin;
        bool linear = false;            // set from the plugin (the message thread loads the FIR first)
        PitchTracker pitch;
        bool tracking = false;          // a band follows the voice (set from the plugin)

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
                // a band that was working and passes 0 dB (the gain dragged through the middle line) keeps running as its
                // own 0 dB filter: the same state goes on, so there is no gap or click (it stops only when switched off)
                if (nsec[b] == 0 && before > 0 && c.on && hasGain (c.shape))
                {
                    auto flat = c; flat.gainDb = (c.gainDb + dyn[(size_t) b].applied) >= 0.0f ? 0.011f : -0.011f;
                    nsec[b] = sectionsFor (flat, sr, sec[b], 0.0f);
                }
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
class ChannelEQPlugin : public te::Plugin, private Timer
{
public:
    static const char* getPluginName() { return "Max EQ"; }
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
            v.track.referTo (state, id + "track", um, false);
            v.harm.referTo (state, id + "harm", um, 2.0f);
            v.used.referTo (state, id + "used", um, false);
            if (! state.hasProperty (id + "used") && state.hasProperty (id + "on")) v.used.setValue (true, nullptr);   // saved before bands could be added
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
        linearValue.referTo (state, "linearPhase", um, false);
        outputParam = addParam ("outputGain", "Output Gain", { -24.0f, 24.0f }, db, num);
        outputParam->attachToCurrentValue (outputValue);
        lastLatency = latencyNow();
        state.addListener (&latencyWatch);
        startTimerHz (15);
    }

    ~ChannelEQPlugin() override
    {
        stopTimer();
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
    double getLatencySeconds() override                 { return latencyNow() / sampleRate; }
    double getTailLength() const override               { return latencyNow() / sampleRate; }
    // the delay this EQ adds now (samples): the spectral stage, and the FIR in Linear Phase
    int latencyNow() const
    {
        return (usesSpectral() ? ChannelEQ::SpectralStage::latency : 0) + (linearValue.get() ? ChannelEQ::LinearStage::latencyFor (sampleRate) : 0);
    }

    bool usesSpectral() const
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            const auto& v = values[(size_t) b];
            if (v.used.get() && v.on.get() > 0.5f && v.mode.get() == ChannelEQ::spectralMode && ChannelEQ::hasGain (v.shape.get())) return true;
        }
        return false;
    }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sampleRate = info.sampleRate;
        pull();
        core.prepare (info.sampleRate);
        core.lin.prepare (info.sampleRate, info.blockSizeSamples);
        linearHash = 0;
        if (linearValue.get()) buildLinear();
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    // the band as it is now (automation included)
    ChannelEQ::BandParams band (int b) const
    {
        const auto& p = params[(size_t) b];
        const auto& v = values[(size_t) b];
        ChannelEQ::BandParams x;
        x.on = v.used.get() && p.on->getCurrentValue() > 0.5f;
        x.shape = jlimit (0, ChannelEQ::numShapes - 1, v.shape.get());
        x.freq = p.freq->getCurrentValue();
        if (v.track.get())                                   // Track: on the voice's harmonic (the set frequency while no pitch yet)
            if (const float f0 = core.pitch.pitch.load(); f0 > 0.0f) x.freq = jlimit (20.0f, 20000.0f, f0 * jlimit (0.25f, 32.0f, v.harm.get()));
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
        for (int c = 0; c < nch; ++c)
        {
            float pk = 0; for (int i = 0; i < rc.bufferNumSamples; ++i) pk = jmax (pk, std::abs (chans[c][i]));
            outPeak[(size_t) c] = jmax (pk, outPeak[(size_t) c].load() * 0.92f);
        }
        if (nch == 1) outPeak[1] = outPeak[0].load();
        autoGainNow = core.autoGainDb();
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto& x = values[(size_t) b];
            te::copyPropertiesToCachedValues (v, x.on, x.freq, x.gain, x.q, x.slope, x.threshold, x.range, x.shape, x.stereo, x.mode, x.used);
            te::copyPropertiesToCachedValues (v, x.track, x.harm);
            const String id ("b" + String (b));
            if (! v.hasProperty (id + "used") && v.hasProperty (id + "on")) x.used.setValue (true, nullptr);
        }
        te::copyPropertiesToCachedValues (v, outputValue, autoGainValue, linearValue);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    double getSampleRate() const { return sampleRate; }
    float voicePitch() const { return core.pitch.pitch.load(); }
    // Track on: the band keeps where it is now, as a harmonic of the voice (to the nearest half)
    void setTrack (int b, bool on)
    {
        auto& v = values[(size_t) b];
        if (on)
        {
            const float f0 = voicePitch() > 0 ? voicePitch() : 220.0f;
            v.harm = jlimit (0.5f, 32.0f, std::round (params[(size_t) b].freq->getCurrentValue() / f0 * 2.0f) / 2.0f);
        }
        v.track = on;
    }

    // the editor's analyzer: a mono copy of the audio (only while an editor is open), read on the message thread
    std::atomic<bool> analyzerWanted { false };
    std::atomic<int> analyzerMode { 1 };            // 0 off, 1 post (after the EQ), 2 pre
    std::atomic<int> soloBand { -1 };               // band solo: hear only what this band works on
    std::array<std::atomic<float>, ChannelEQ::numBands> dynNow {};
    std::atomic<float> autoGainNow { 0.0f };
    std::array<std::atomic<float>, 2> outPeak {};

    //==========================================================================
    // bands: added where you double-click, removed with the panel's x (they keep their slot, so automation stays put)
    int addBand (float freq, float gainDb)
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto& v = values[(size_t) b];
            if (v.used.get()) continue;
            auto& p = params[(size_t) b];
            // the ends: a low cut at the very bottom, a high shelf (air) from 14 kHz, a bell in between
            const int shape = freq < 32.0f ? ChannelEQ::lowCut : freq >= 14000.0f ? ChannelEQ::highShelf : ChannelEQ::bell;
            v.used = true; v.shape = shape; v.stereo = 0; v.mode = 0;
            p.on->setParameter (1.0f, sendNotification);
            p.freq->setParameter (jlimit (20.0f, 20000.0f, freq), sendNotification);
            p.gain->setParameter (ChannelEQ::isCut (shape) ? 0.0f : jlimit (-24.0f, 24.0f, gainDb), sendNotification);
            p.q->setParameter (shape == ChannelEQ::bell ? 1.0f : 0.71f, sendNotification);
            p.slope->setParameter (2.0f, sendNotification);
            p.threshold->setParameter (-24.0f, sendNotification);
            p.range->setParameter (-6.0f, sendNotification);
            return b;
        }
        return -1;
    }
    void removeBand (int b)
    {
        if (b < 0 || b >= ChannelEQ::numBands) return;
        values[(size_t) b].used = false;
        if (soloBand.load() == b) soloBand = -1;
    }
    int bandsInUse() const { int n = 0; for (auto& v : values) n += v.used.get() ? 1 : 0; return n; }

    // presets: a few starting points (each band: shape, freq, gain, Q)
    struct PresetBand { int shape; float freq, gain, q; };
    struct Preset { const char* name; std::vector<PresetBand> bands; };
    static const std::vector<Preset>& presets()
    {
        using S = ChannelEQ::Shape;
        static const std::vector<Preset> p {
            { "Flat", {} },
            { "Vocal Air",      { { S::lowCut, 90, 0, 0.71f }, { S::bell, 300, -2.5f, 1.2f }, { S::bell, 3200, 2.0f, 0.9f }, { S::highShelf, 11000, 3.0f, 0.71f } } },
            { "Vocal Presence", { { S::lowCut, 100, 0, 0.71f }, { S::bell, 450, -2.0f, 1.4f }, { S::bell, 2500, 3.0f, 1.0f }, { S::bell, 7500, -1.5f, 3.0f } } },
            { "De-Mud",         { { S::bell, 280, -3.5f, 1.3f }, { S::bell, 500, -2.0f, 1.6f } } },
            { "Kick Punch",     { { S::lowCut, 30, 0, 0.71f }, { S::bell, 60, 3.5f, 1.2f }, { S::bell, 380, -4.0f, 1.8f }, { S::bell, 3500, 3.0f, 1.4f } } },
            { "Bass Tight",     { { S::lowCut, 35, 0, 0.71f }, { S::lowShelf, 90, 2.0f, 0.71f }, { S::bell, 250, -3.0f, 1.2f }, { S::bell, 900, 1.5f, 1.0f } } },
            { "Acoustic Guitar",{ { S::lowCut, 80, 0, 0.71f }, { S::bell, 220, -3.0f, 1.0f }, { S::bell, 5000, 2.0f, 0.8f }, { S::highShelf, 12000, 2.0f, 0.71f } } },
            { "Master Sheen",   { { S::lowCut, 25, 0, 0.71f }, { S::tiltShelf, 900, 1.0f, 0.71f }, { S::highShelf, 14000, 1.5f, 0.71f } } },
            { "Telephone",      { { S::lowCut, 400, 0, 0.71f }, { S::bell, 1500, 6.0f, 1.0f }, { S::highCut, 3500, 0, 0.71f } } },
        };
        return p;
    }
    void loadPreset (int index)
    {
        const auto& ps = presets();
        if (index < 0 || index >= (int) ps.size()) return;
        edit.getUndoManager().beginNewTransaction (String ("Max EQ Preset: ") + ps[(size_t) index].name);
        for (int b = 0; b < ChannelEQ::numBands; ++b) removeBand (b);
        for (auto& pb : ps[(size_t) index].bands)
        {
            const int b = addBand (pb.freq, pb.gain);
            if (b < 0) break;
            values[(size_t) b].shape = pb.shape;
            params[(size_t) b].gain->setParameter (pb.gain, sendNotification);
            params[(size_t) b].q->setParameter (pb.q, sendNotification);
        }
        state.setProperty ("presetName", ps[(size_t) index].name, getUndoManager());
    }

    // A / B: two settings to compare; switching keeps the other one
    void switchAB (int slot)
    {
        const int cur = (int) state.getProperty ("abSlot", 0);
        if (slot == cur) return;
        auto snapshot = [this]
        {
            DynamicObject::Ptr o = new DynamicObject();
            for (int i = 0; i < state.getNumProperties(); ++i)
            {
                auto id = state.getPropertyName (i);
                if (id.toString().startsWith ("ab") || id.toString() == "presetName" || id.toString() == "analyzerMode") continue;
                o->setProperty (id, state.getProperty (id));
            }
            return JSON::toString (var (o.get()), true);
        };
        state.setProperty (cur == 0 ? "abA" : "abB", snapshot(), nullptr);
        auto other = JSON::parse (state.getProperty (slot == 0 ? "abA" : "abB").toString());
        if (auto* obj = other.getDynamicObject())
        {
            edit.getUndoManager().beginNewTransaction ("Max EQ A / B");
            for (int b = 0; b < ChannelEQ::numBands; ++b) values[(size_t) b].used = false;
            for (auto& nv : obj->getProperties()) state.setProperty (nv.name, nv.value, getUndoManager());
            for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
        }
        state.setProperty ("abSlot", slot, nullptr);
    }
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

    struct Values { CachedValue<float> on, freq, gain, q, slope, threshold, range; CachedValue<int> shape, stereo, mode; CachedValue<bool> used;
                    CachedValue<bool> track; CachedValue<float> harm; };     // Track: the band at harm x the voice's pitch
    struct Params { te::AutomatableParameter::Ptr on, freq, gain, q, slope, threshold, range; };
    std::array<Values, ChannelEQ::numBands> values;
    std::array<Params, ChannelEQ::numBands> params;
    CachedValue<float> outputValue;
    CachedValue<bool> autoGainValue;
    te::AutomatableParameter::Ptr outputParam;

private:
    ChannelEQ::Core core;
    double sampleRate = 44100.0;
    int lastLatency = 0;

    // a Spectral band switched on / off changes the plugin's delay: the engine is told (the graph is rebuilt)
    struct LatencyWatch : public ValueTree::Listener
    {
        ChannelEQPlugin& owner;
        explicit LatencyWatch (ChannelEQPlugin& o) : owner (o) {}
        void valueTreePropertyChanged (ValueTree&, const Identifier& id) override
        {
            auto s = id.toString();
            if (! (s.endsWith ("mode") || s.endsWith ("on") || s.endsWith ("shape") || s.endsWith ("used") || s == "linearPhase")) return;
            if (s == "linearPhase" && owner.linearValue.get()) owner.buildLinear (true);
            const int now = owner.latencyNow();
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
        core.linear = linearValue.get() && core.lin.ready.load();
        bool anyTrack = false;
        for (auto& v : values) anyTrack = anyTrack || (v.used.get() && v.track.get());
        core.tracking = anyTrack || analyzerWanted.load();       // (the window shows the pitch, so Track starts where it is)
    }

    //==========================================================================
public:
    // Linear Phase: the FIR is made here (message thread) whenever the static bands change, then handed to the convolution
    CachedValue<bool> linearValue;
    int64 linearHash = 0;
    void timerCallback() override { if (linearValue.get()) buildLinear(); }
    void buildLinear (bool force = false)
    {
        const auto all = bands();
        int64 h = 17;
        bool anyMS = false;
        for (auto& b : all)
            if (b.on && b.mode == ChannelEQ::staticMode)
            {
                h = h * 31 + b.shape; h = h * 31 + (int64) (b.freq * 10); h = h * 31 + (int64) (b.gainDb * 100); h = h * 31 + (int64) (b.q * 1000);
                h = h * 31 + b.slope; h = h * 31 + b.stereo;
                anyMS = anyMS || b.stereo == ChannelEQ::mid || b.stereo == ChannelEQ::side;
            }
        h = h * 31 + (int64) sampleRate;
        if (! force && h == linearHash && core.lin.ready.load()) return;
        linearHash = h;
        const int N = ChannelEQ::LinearStage::sizeFor (sampleRate);
        // each static band's sections once, then the response at every bin for the four placements
        std::vector<std::vector<float>> mags (4, std::vector<float> ((size_t) N / 2 + 1, 1.0f));
        std::vector<std::complex<double>> hh[4];
        for (auto& x : hh) x.assign ((size_t) N / 2 + 1, { 1.0, 0.0 });
        for (auto& b : all)
        {
            if (! b.on || b.mode != ChannelEQ::staticMode) continue;
            ChannelEQ::Coeffs c[4];
            const int ns = ChannelEQ::sectionsFor (b, sampleRate, c);
            if (ns == 0) continue;
            const int targets[4] = { b.stereo == ChannelEQ::stereo || b.stereo == ChannelEQ::left, b.stereo == ChannelEQ::stereo || b.stereo == ChannelEQ::right,
                                     b.stereo == ChannelEQ::mid, b.stereo == ChannelEQ::side };
            for (int k = 0; k <= N / 2; ++k)
            {
                const double w = MathConstants<double>::twoPi * jmax (1, k) / N;
                std::complex<double> r (1.0, 0.0);
                for (int i = 0; i < ns; ++i) r *= ChannelEQ::responseOf (c[i], w);
                for (int t = 0; t < 4; ++t) if (targets[t]) hh[t][(size_t) k] *= r;
            }
        }
        for (int t = 0; t < 4; ++t)
            for (int k = 0; k <= N / 2; ++k) mags[(size_t) t][(size_t) k] = (float) std::abs (hh[t][(size_t) k]);
        auto lr = ChannelEQ::LinearStage::design ({ mags[0], mags[1] }, N);
        if (anyMS)
        {
            auto ms = ChannelEQ::LinearStage::design ({ mags[2], mags[3] }, N);
            if (! core.lin.load (std::move (lr), &ms, sampleRate)) linearHash = 0;      // busy: again on the next tick
        }
        else if (! core.lin.load (std::move (lr), nullptr, sampleRate)) linearHash = 0;
    }
private:

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelEQPlugin)
};
inline const char* ChannelEQPlugin::xmlTypeName = "MaxChannelEQ";

//==============================================================================
// The Channel EQ window (2026 look: near-black, rounded cards, colour only on the bands).
// No row of band switches: double-click the graph to add a band (up to 24) where you want it, click a point to pick it -
// a small bar appears over it (on / off, shape, mode, stereo, solo, remove) - drag it (left / right = frequency,
// up / down = gain; wheel or Option-drag = Q). The picked band's knobs sit below, the output on the right.
namespace EQLook = MaxLook;

class ChannelEQEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit ChannelEQEditor (ChannelEQPlugin& p) : plugin (p)
    {
        plugin.analyzerWanted = true;
        plugin.analyzerMode = jlimit (0, 2, (int) plugin.state.getProperty ("analyzerMode", 1));
        setWantsKeyboardFocus (true);
        setSize (1084, 624);
        constrainer.setMinimumSize (820, 520);
        for (int b = 0; b < ChannelEQ::numBands; ++b) if (plugin.values[(size_t) b].used.get()) { selected = b; break; }
        startTimerHz (30);
    }
    ~ChannelEQEditor() override { plugin.analyzerWanted = false; plugin.soloBand = -1; }

    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    int selected = -1;

    void resized() override
    {
        auto r = getLocalBounds();
        top = r.removeFromTop (52);
        auto t = top.reduced (16, 11).toFloat();
        prevB = t.removeFromLeft (30); t.removeFromLeft (8);
        presetB = t.removeFromLeft (150); t.removeFromLeft (8);
        nextB = t.removeFromLeft (30); t.removeFromLeft (10);
        abBox = t.removeFromLeft (74);
        powerB = t.removeFromRight (30); t.removeFromRight (8);
        redoB = t.removeFromRight (30); t.removeFromRight (6);
        undoB = t.removeFromRight (30); t.removeFromRight (10);
        analyzerBox = t.removeFromRight (150);
        t.removeFromRight (10);
        phaseBox = t.removeFromRight (140);
        r.removeFromTop (14);
        auto bottom = r.removeFromBottom (178 + 16).withTrimmedBottom (16).reduced (18, 0);
        outPanel = bottom.removeFromRight (250).toFloat();
        bottom.removeFromRight (12);
        bandPanel = bottom.toFloat();
        graph = r.withTrimmedBottom (12).reduced (18, 0);
        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).contains ("eqhover"))     // (screenshots: the cursor's shadow)
        {
            hovering = true;
            hoverPos = { graph.getX() + graph.getWidth() * 0.78f, graph.getY() + graph.getHeight() * 0.3f };
        }
    }

    void paint (Graphics& g) override
    {
        using namespace EQLook;
        g.fillAll (Colour (0xff050506));
        auto win = getLocalBounds().toFloat();
        g.setColour (bg); g.fillRect (win);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.045f), win.getX() + win.getWidth() * 0.18f, win.getY() - 40.0f,
                                           Colours::transparentWhite, win.getX() + win.getWidth() * 0.18f, win.getY() + 380.0f, true));
        g.fillRect (win);
        const auto bands = plugin.bands();
        const double sr = rate();
        float dynNow[ChannelEQ::numBands];
        for (int b = 0; b < ChannelEQ::numBands; ++b) dynNow[b] = bands[(size_t) b].mode == ChannelEQ::dynamicMode ? plugin.dynNow[(size_t) b].load() : 0.0f;
        if (selected >= 0 && ! plugin.values[(size_t) selected].used.get()) selected = -1;
        if (selected < 0)       // the panel always shows a band: the first one (by slot) while none is picked
            for (int b = 0; b < ChannelEQ::numBands; ++b) if (plugin.values[(size_t) b].used.get()) { selected = b; break; }

        // ---- top bar
        g.setColour (Colour (line)); g.fillRect (top.withTop (top.getBottom() - 1));
        const Colour teal (0xff2fd6b4);
        MaxLook::iconButton (g, prevB, MaxLook::Icon::prev, false, teal, hoverOf (prevB));
        MaxLook::iconButton (g, nextB, MaxLook::Icon::next, false, teal, hoverOf (nextB));
        cardFill (g, presetB, 10.0f, Colour (0x0affffff));
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetB.reduced (12, 0), Justification::centredLeft, true);
        g.setColour (dim); g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")), presetB.reduced (10, 0), Justification::centredRight);
        abRects = segmented (g, abBox, { "A", "B" }, (int) plugin.state.getProperty ("abSlot", 0));
        {
            auto tr = top.toFloat();
            const String title ("MAX EQ");
            auto f = caps (13.0f, 0.32f);
            const float w = (float) GlyphArrangement::getStringWidth (f, title);
            auto tb = Rectangle<float> (tr.getCentreX() - w * 0.5f + 10.0f, tr.getY(), w + 10.0f, tr.getHeight());
            g.setColour (Colour (0xff2fd6b4)); g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ tb.getX() - 14.0f, tr.getCentreY() }));
            g.setColour (Colour (0xffd6d6da)); g.setFont (f); g.drawText (title, tb, Justification::centredLeft, false);
        }
        const int am = plugin.analyzerMode.load();
        anRects = segmented (g, analyzerBox, { "Off", "Pre", "Post" }, am == 0 ? 0 : (am == 2 ? 1 : 2));
        phaseRects = segmented (g, phaseBox, { "Natural", "Linear" }, plugin.linearValue.get() ? 1 : 0);
        MaxLook::iconButton (g, undoB, MaxLook::Icon::undo, false, teal, hoverOf (undoB));
        MaxLook::iconButton (g, redoB, MaxLook::Icon::redo, false, teal, hoverOf (redoB));
        MaxLook::iconButton (g, powerB, MaxLook::Icon::power, plugin.isEnabled(), teal, hoverOf (powerB));

        // ---- graph
        auto gr = graph.toFloat();
        g.setGradientFill (ColourGradient (Colour (0xff0d0d0e), 0, gr.getY(), Colour (0xff080809), 0, gr.getBottom(), false));
        g.fillRoundedRectangle (gr, 18.0f);
        g.setColour (Colour (line)); g.drawRoundedRectangle (gr.reduced (0.5f), 18.0f, 1.0f);
        {
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addRoundedRectangle (gr, 18.0f); g.reduceClipRegion (clip);
            g.setFont (FontOptions (UI::fs (10.0f)));
            for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
            {
                auto x = (float) freqToX (f);
                g.setColour (Colours::white.withAlpha (f == 100.0 || f == 1000.0 || f == 10000.0 ? 0.07f : 0.035f));
                g.fillRect (x, gr.getY(), 1.0f, gr.getHeight());
                g.setColour (faint);
                g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "k" : String ((int) f), Rectangle<float> (x + 5, gr.getBottom() - 18, 30, 12), Justification::centredLeft);
            }
            for (int d = -range + 6; d < range; d += 6)
            {
                auto y = (float) dbToY (d);
                if (d == 0) { g.setColour (Colours::white.withAlpha (0.10f)); g.fillRect (gr.getX(), y, gr.getWidth(), 1.0f); }
                else
                {
                    Path dl; dl.startNewSubPath (gr.getX(), y); dl.lineTo (gr.getRight(), y);
                    Path dashed; const float pat[] = { 2.0f, 5.0f }; PathStrokeType (1.0f).createDashedStroke (dashed, dl, pat, 2);
                    g.setColour (Colours::white.withAlpha (0.035f)); g.fillPath (dashed);
                    g.setColour (faint); g.drawText ((d > 0 ? "+" : "") + String (d), Rectangle<float> (gr.getRight() - 36, y - 14, 30, 12), Justification::centredRight);
                }
            }
            if (plugin.bandsInUse() == 0 || selected < 0)
            {
                g.setColour (faint); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (String (juce::CharPointer_UTF8 ("Double-click to add a band  \xc2\xb7  drag a point  \xc2\xb7  wheel = Q  \xc2\xb7  Option-click = solo")),
                            gr.reduced (16, 12).removeFromTop (14), Justification::centredLeft, false);
            }
            // analyzer: a soft white fill
            if (am > 0 && ! spectrum.empty())
            {
                // a clean dark spectrum: one smooth line (through the midpoints), a faint fill fading to the floor
                const int n = (int) spectrum.size();
                auto yOf = [&] (int i) { return gr.getBottom() - (gr.getHeight() - 30.0f) * jlimit (0.0f, 1.0f, (spectrum[(size_t) jlimit (0, n - 1, i)] + 84.0f) / 84.0f); };
                auto xOf = [&] (int i) { return gr.getX() + gr.getWidth() * (float) i / (float) (n - 1); };
                Path edge;
                edge.startNewSubPath (xOf (0), yOf (0));
                for (int i = 1; i < n; ++i)
                {
                    const float mx = 0.5f * (xOf (i - 1) + xOf (i)), my = 0.5f * (yOf (i - 1) + yOf (i));
                    edge.quadraticTo (xOf (i - 1), yOf (i - 1), mx, my);
                }
                edge.lineTo (xOf (n - 1), yOf (n - 1));
                Path sp (edge);
                sp.lineTo (gr.getRight(), gr.getBottom()); sp.lineTo (gr.getX(), gr.getBottom()); sp.closeSubPath();
                g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.075f), 0, gr.getY() + gr.getHeight() * 0.25f, Colours::white.withAlpha (0.0f), 0, gr.getBottom(), false));
                g.fillPath (sp);
                g.setColour (Colours::white.withAlpha (0.05f)); g.strokePath (edge, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
                g.setColour (Colours::white.withAlpha (0.30f)); g.strokePath (edge, PathStrokeType (1.1f, PathStrokeType::curved, PathStrokeType::rounded));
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
            // Dynamic / Spectral bands: their range (a soft zone with a dashed edge)
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                const auto& bp = bands[(size_t) b];
                if (! bp.on || bp.mode == ChannelEQ::staticMode || ! ChannelEQ::hasGain (bp.shape) || std::abs (bp.range) < 0.05f) continue;
                float ex[ChannelEQ::numBands] {}; ex[b] = bp.range;
                auto edge = curve (b, ex);
                Path zone (edge);
                for (int i = steps; i >= 0; --i)
                {
                    const double x = gr.getX() + gr.getWidth() * i / steps;
                    zone.lineTo ((float) x, (float) dbToY (ChannelEQ::magnitudeDb (bands, xToFreq (x), sr, b)));
                }
                zone.closeSubPath();
                g.setColour (bandColour (b).withAlpha (0.10f)); g.fillPath (zone);
                // the dashed edge only where the band reaches (not along the whole 0 dB line)
                Path reach; bool inSeg = false;
                for (int i = 0; i <= steps; ++i)
                {
                    const double x = gr.getX() + gr.getWidth() * i / steps;
                    const double d = ChannelEQ::magnitudeDb (bands, xToFreq (x), sr, b, ex);
                    if (std::abs (d) < 0.25) { inSeg = false; continue; }
                    if (! inSeg) { reach.startNewSubPath ((float) x, (float) dbToY (d)); inSeg = true; }
                    else reach.lineTo ((float) x, (float) dbToY (d));
                }
                Path dashed; const float pat[] = { 4.0f, 4.0f };
                PathStrokeType (1.0f).createDashedStroke (dashed, reach, pat, 2);
                g.setColour (bandColour (b).withAlpha (0.65f)); g.fillPath (dashed);
            }
            if (selected >= 0 && bands[(size_t) selected].on)
            {
                auto p = curve (selected, dynNow);
                g.setColour (bandColour (selected).withAlpha (0.16f)); g.fillPath (toZero (p));
            }
            // Spectral bands working now: a glowing line of what they turn down
            bool anySpectral = false; int spectralBand = -1;
            for (int b = 0; b < ChannelEQ::numBands; ++b)
                if (bands[(size_t) b].on && bands[(size_t) b].mode == ChannelEQ::spectralMode && ChannelEQ::hasGain (bands[(size_t) b].shape)) { anySpectral = true; spectralBand = b; }
            if (anySpectral)
            {
                Path sm; bool started = false;
                for (int i = 0; i < 64; ++i)
                {
                    if (spectralShown[(size_t) i] > -0.05f && ! started) continue;
                    const float x = gr.getX() + gr.getWidth() * (i + 0.5f) / 64.0f, y = (float) dbToY (spectralShown[(size_t) i]);
                    if (! started) { sm.startNewSubPath (x, (float) dbToY (0)); started = true; }
                    sm.lineTo (x, y);
                }
                if (started)
                {
                    const auto sc = bandColour (spectralBand);
                    g.setColour (sc.withAlpha (0.22f)); g.strokePath (sm, PathStrokeType (6.0f, PathStrokeType::curved, PathStrokeType::rounded));
                    g.setColour (sc.withAlpha (0.9f)); g.strokePath (sm, PathStrokeType (1.4f));
                }
            }
            // the whole EQ: a white line with a soft glow and fill
            {
                auto p = curve (-1, dynNow);
                g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.08f), 0, gr.getY(), Colours::white.withAlpha (0.0f), 0, gr.getBottom(), false));
                g.fillPath (toZero (p));
                g.setColour (Colours::white.withAlpha (0.08f)); g.strokePath (p, PathStrokeType (8.0f, PathStrokeType::curved, PathStrokeType::rounded));
                g.setColour (Colour (0xfff4f4f6)); g.strokePath (p, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            // the voice's pitch (while a band tracks it): a thin line at the fundamental with its note, faint ticks at
            // the harmonics - the tracked bands sit on these
            {
                bool anyTrack = false;
                for (int b = 0; b < ChannelEQ::numBands; ++b) anyTrack = anyTrack || (plugin.values[(size_t) b].used.get() && plugin.values[(size_t) b].track.get());
                const float f0 = plugin.voicePitch();
                if (anyTrack && f0 > 0)
                {
                    const float x0 = (float) freqToX (f0);
                    g.setColour (Colours::white.withAlpha (0.28f)); g.fillRect (x0 - 0.5f, (float) gr.getY() + 18.0f, 1.0f, (float) gr.getHeight() - 18.0f);
                    for (int hN = 2; hN <= 16; ++hN)
                    {
                        const double fh = f0 * hN; if (fh > 20000.0) break;
                        const float xh = (float) freqToX (fh);
                        g.setColour (Colours::white.withAlpha (hN <= 4 ? 0.14f : 0.08f));
                        g.fillRect (xh - 0.5f, (float) gr.getBottom() - 14.0f, 1.0f, 14.0f);
                    }
                    const String t = noteName (f0) + "  " + String (roundToInt (f0)) + " Hz";
                    g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                    const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (10.5f), Font::bold), t) + 14.0f;
                    auto lab = Rectangle<float> (tw, 18.0f).withCentre ({ x0, (float) gr.getY() + 12.0f });
                    g.setColour (Colour (0xe0141416)); g.fillRoundedRectangle (lab, 6.0f);
                    g.setColour (Colours::white.withAlpha (0.8f)); g.drawText (t, lab, Justification::centred, false);
                }
            }
            // under the cursor: the band a double-click would add, as a shadow, and where the cursor is (Hz, note, dB)
            if (hovering && gr.contains (hoverPos))
            {
                const auto gb = ghostBand (hoverPos);
                std::array<ChannelEQ::BandParams, ChannelEQ::numBands> one {};
                for (auto& x : one) x.on = false;
                one[0] = gb;
                if (plugin.bandsInUse() < ChannelEQ::numBands)
                {
                    Path gp;
                    for (int i = 0; i <= steps; ++i)
                    {
                        const double x = gr.getX() + gr.getWidth() * i / steps;
                        const double y = dbToY (ChannelEQ::magnitudeDb (one, xToFreq (x), sr, 0));
                        if (i == 0) gp.startNewSubPath ((float) x, (float) y); else gp.lineTo ((float) x, (float) y);
                    }
                    const auto gc = bandColour (firstFreeSlot());
                    g.setColour (gc.withAlpha (0.10f)); g.fillPath (toZero (gp));
                    g.setColour (gc.withAlpha (0.45f));
                    Path dashed; const float dl[] = { 4.0f, 4.0f };
                    PathStrokeType (1.3f).createDashedStroke (dashed, gp, dl, 2);
                    g.fillPath (dashed);
                    const auto hp = Point<float> ((float) freqToX (gb.freq), ChannelEQ::isCut (gb.shape) ? (float) dbToY (0) : hoverPos.y);
                    g.setColour (gc.withAlpha (0.7f)); g.drawEllipse (Rectangle<float> (12, 12).withCentre (hp), 1.4f);
                }
                // the readout
                const double f = xToFreq (hoverPos.x), dB = yToDb (hoverPos.y);
                const String txt = (f < 1000.0 ? String (f, 0) + " Hz" : String (f / 1000.0, f < 10000.0 ? 2 : 1) + " kHz")
                                 + "   " + noteName (f) + "   " + (dB > 0 ? "+" : "") + String (dB, 1) + " dB"
                                 + (plugin.bandsInUse() < ChannelEQ::numBands ? "   " + String (ChannelEQ::shapeName (gb.shape)) : String());
                g.setFont (FontOptions (UI::fs (11.0f)));
                const float tw = GlyphArrangement::getStringWidth (g.getCurrentFont(), txt) + 16.0f;
                auto tr = Rectangle<float> (tw, 20.0f).withPosition (hoverPos.x + 14.0f, hoverPos.y - 30.0f);
                if (tr.getRight() > gr.getRight() - 4) tr.setX (hoverPos.x - 14.0f - tw);
                if (tr.getY() < gr.getY() + 4) tr.setY (hoverPos.y + 14.0f);
                g.setColour (Colour (0xe0141416)); g.fillRoundedRectangle (tr, 6.0f);
                g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (tr, 6.0f, 1.0f);
                g.setColour (Colour (0xffd8d8dc)); g.drawText (txt, tr, Justification::centred, false);
            }
            // the points
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                if (! plugin.values[(size_t) b].used.get()) continue;
                auto pt = handleOf (b, bands);
                const bool on = bands[(size_t) b].on, hot = b == selected;
                const auto col = bandColour (b);
                if (hot)
                {
                    g.setGradientFill (ColourGradient (col.withAlpha (0.45f), pt.x, pt.y, col.withAlpha (0.0f), pt.x + 34.0f, pt.y, true));
                    g.fillEllipse (Rectangle<float> (68, 68).withCentre (pt));
                }
                const float rad = hot ? 11.0f : 8.5f;
                g.setColour (on ? col : Colour (0xff2a2a2d));
                g.fillEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt));
                g.setColour (hot ? Colours::white : Colours::black.withAlpha (0.5f));
                g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt), hot ? 2.0f : 1.0f);
                if (bands[(size_t) b].mode != ChannelEQ::staticMode && ChannelEQ::hasGain (bands[(size_t) b].shape))
                {
                    Path ring; ring.addEllipse (Rectangle<float> (rad * 2 + 10, rad * 2 + 10).withCentre (pt));
                    Path dashed; const float pat[] = { 3.0f, 3.0f }; PathStrokeType (1.0f).createDashedStroke (dashed, ring, pat, 2);
                    g.setColour (col.withAlpha (0.85f)); g.fillPath (dashed);
                }
                g.setColour (on ? Colour (0xff0b0b0c) : dim); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                g.drawText (String (b + 1), Rectangle<float> (rad * 2, rad * 2).withCentre (pt), Justification::centred, false);
                if (plugin.soloBand.load() == b)
                {
                    g.setColour (Colour (0xffffd23f)); g.drawEllipse (Rectangle<float> (rad * 2 + 18, rad * 2 + 18).withCentre (pt), 1.5f);
                }
            }
            // the picked band's bar, over its point
            barItems.clear();
            if (selected >= 0) drawBandBar (g, bands, gr);
        }

        // ---- bottom: the picked band
        cardFill (g, bandPanel, 18.0f);
        modeRects.clear(); stereoRects.clear(); knobRects.clear();
        {
            auto in = bandPanel.reduced (18, 14);
            auto head = in.removeFromTop (30);
            if (selected < 0)
            {
                // an EQ with no bands yet: the band's controls are there (dimmed) - click any of them, or double-click
                // the graph, to start a band
                const auto col = bandColour (0);
                g.setColour (col.withAlpha (0.5f)); g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ head.getX() + 4.0f, head.getCentreY() }));
                g.setColour (dim); g.setFont (caps (11.0f));
                g.drawText ("NEW BAND", head.withTrimmedLeft (16), Justification::centredLeft, false);
                g.setColour (faint); g.setFont (caps (9.5f, 0.12f));
                g.drawText ("BELL" + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "STATIC" + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + "STEREO",
                            head.withTrimmedLeft (112), Justification::centredLeft, false);
                auto hr = head;
                segmented (g, hr.removeFromRight (230), { "Stereo", "L", "R", "M", "S" }, 0);
                hr.removeFromRight (10);
                segmented (g, hr.removeFromRight (230), { "Static", "Dynamic", "Spectral" }, 0);
                in.removeFromTop (12);
                struct K { const char* l; const char* v; float n; };
                const K ks[] = { { "FREQ", "1.00 kHz", 0.57f }, { "GAIN", "0.0 dB", 0.5f }, { "Q", "1.00", 0.4f },
                                 { "THRESH", "\xe2\x80\x93", 0.0f }, { "RANGE", "\xe2\x80\x93", 0.0f } };
                auto kr = in;
                for (auto& k : ks)
                {
                    auto a = kr.removeFromLeft (74).toFloat();
                    kr.removeFromLeft (22);
                    knob (g, a, k.l, String (juce::CharPointer_UTF8 (k.v)), k.n, col, false);
                }
                g.setColour (faint); g.setFont (FontOptions (UI::fs (11.5f)));
                g.drawText ("Click here or double-click the graph to start a band", kr.withTrimmedLeft (20).toFloat(), Justification::centredLeft, false);
            }
            else
            {
                const auto& bp = bands[(size_t) selected];
                const auto col = bandColour (selected);
                const bool canDyn = ChannelEQ::hasGain (bp.shape);
                g.setColour (col); g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ head.getX() + 4.0f, head.getCentreY() }));
                g.setColour (Colour (0xffd0d0d4)); g.setFont (caps (11.0f));
                g.drawText ("BAND " + String (selected + 1), head.withTrimmedLeft (16), Justification::centredLeft, false);
                g.setColour (faint); g.setFont (caps (9.5f, 0.12f));
                const bool tracked = plugin.values[(size_t) selected].track.get();
                const float f0 = plugin.voicePitch();
                const String sub = tracked ? String ("TRACK ") + String (juce::CharPointer_UTF8 ("\xc3\x97")) + String (plugin.values[(size_t) selected].harm.get(), 1)
                                             + (f0 > 0 ? String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + noteName (f0) : String())
                                           : String (ChannelEQ::shapeName (bp.shape)).toUpperCase();
                g.setColour (tracked ? col.brighter (0.4f) : faint);
                g.drawText (sub, head.withTrimmedLeft (90), Justification::centredLeft, false);
                auto hr = head;
                auto st = hr.removeFromRight (196);
                stereoRects = segmented (g, st, { "Stereo", "L", "R", "M", "S" }, bp.stereo);
                hr.removeFromRight (8);
                modeRects = segmented (g, hr.removeFromRight (206), { "Static", "Dynamic", "Spectral" }, canDyn ? bp.mode : 0);
                hr.removeFromRight (8);
                // Track: the band follows a harmonic of the voice (the pitch is shown while on)
                trackB = hr.removeFromRight (70);
                cardFill (g, trackB, 10.0f, tracked ? col.withAlpha (0.16f) : Colour (0x0affffff));
                if (tracked) { g.setColour (col.withAlpha (0.5f)); g.drawRoundedRectangle (trackB.reduced (0.5f), 10.0f, 1.0f); }
                g.setColour (tracked ? Colours::white : dim); g.setFont (FontOptions (UI::fs (11.5f), tracked ? Font::bold : Font::plain));
                g.drawText ("Track", trackB, Justification::centred, false);
                in.removeFromTop (12);
                auto& pr = plugin.params[(size_t) selected];
                const bool isCut = ChannelEQ::isCut (bp.shape);
                struct K { const char* l; te::AutomatableParameter* p; bool en; Colour c; };
                const K ks[] = { { tracked ? "HARMONIC" : "FREQ", pr.freq.get(), ! tracked, col },
                                 { isCut ? "SLOPE" : "GAIN", isCut ? pr.slope.get() : pr.gain.get(), isCut || canDyn || ChannelEQ::hasGain (bp.shape), col },
                                 { "Q", pr.q.get(), ChannelEQ::hasQ (bp.shape), col },
                                 { "THRESH", pr.threshold.get(), canDyn && bp.mode != 0, Colour (0xffc9c9cd) },
                                 { "RANGE", pr.range.get(), canDyn && bp.mode != 0, Colour (0xffc9c9cd) } };
                auto kr = in;
                int slot = 0;
                for (auto& k : ks)
                {
                    auto a = kr.removeFromLeft (74).toFloat();
                    kr.removeFromLeft (22);
                    const bool harmKnob = slot == 0 && tracked;
                    const float hNorm = harmKnob ? std::log (plugin.values[(size_t) selected].harm.get() / 0.5f) / std::log (64.0f) : 0.0f;
                    if (harmKnob)
                    {
                        // tracking: this knob is the harmonic (x0.5 .. x32); its value shows the frequency it lands on now
                        knob (g, a, k.l, String (juce::CharPointer_UTF8 ("\xc3\x97")) + String (plugin.values[(size_t) selected].harm.get(), 1) + "  " + hzText (bp.freq),
                              easedKnob (slot, hNorm), k.c, true, knobHover[(size_t) slot].v, knobActive[(size_t) slot].v);
                        knobRects.add ({ a.withHeight (a.getWidth()), nullptr });
                        knobSlotParam[(size_t) slot] = nullptr; knobSlotRect[(size_t) slot] = a.withHeight (a.getWidth());
                        harmKnobRect = a.withHeight (a.getWidth());
                        ++slot; continue;
                    }
                    knob (g, a, k.l, k.en ? k.p->getCurrentValueAsString() : String (juce::CharPointer_UTF8 ("\xe2\x80\x93")),
                          easedKnob (slot, k.p->getCurrentNormalisedValue()), k.c, k.en, knobHover[(size_t) slot].v, knobActive[(size_t) slot].v);
                    knobRects.add ({ a.withHeight (a.getWidth()), k.en ? k.p : nullptr });
                    knobSlotParam[(size_t) slot] = k.en ? k.p : nullptr;
                    knobSlotRect[(size_t) slot] = a.withHeight (a.getWidth());
                    ++slot;
                }
                // how much the band moves now (Dynamic)
                if (canDyn && bp.mode != 0)
                {
                    auto gn = kr.withTrimmedLeft (20).withSizeKeepingCentre (jmin (180.0f, kr.getWidth() - 20.0f), 60.0f);
                    g.setColour (faint); g.setFont (caps (8.5f, 0.18f));
                    g.drawText ("GAIN NOW", gn.removeFromTop (14), Justification::centredLeft, false);
                    auto bar = gn.removeFromTop (14).withSizeKeepingCentre (gn.getWidth(), 8.0f);
                    g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (bar, 4.0f);
                    const float mv = bp.mode == ChannelEQ::dynamicMode ? dynNow[selected] : spectralPeakMove();
                    const float frac = jlimit (0.0f, 1.0f, std::abs (mv) / jmax (0.5f, std::abs (bp.range)));
                    auto fill = mv < 0 ? bar.withWidth (bar.getWidth() * 0.5f * frac).withRightX (bar.getCentreX())
                                       : bar.withX (bar.getCentreX()).withWidth (bar.getWidth() * 0.5f * frac);
                    g.setColour (col); g.fillRoundedRectangle (fill, 4.0f);
                    g.setColour (text); g.setFont (FontOptions (UI::fs (12.0f)));
                    g.drawText (String (mv, 1) + " dB", gn.removeFromTop (20), Justification::centredLeft, false);
                }
            }
        }
        // ---- output
        cardFill (g, outPanel, 18.0f);
        {
            auto in = outPanel.reduced (18, 14);
            auto head = in.removeFromTop (30);
            g.setColour (Colour (0xffd0d0d4)); g.setFont (caps (11.0f));
            g.drawText ("OUTPUT", head, Justification::centredLeft, false);
            autoGainB = head.removeFromRight (124).reduced (0, 2);
            const bool ag = plugin.autoGainValue.get();
            cardFill (g, autoGainB, 10.0f, ag ? Colour (0x14ffffff) : Colour (0x0affffff));
            g.setColour (ag ? text : dim); g.setFont (FontOptions (UI::fs (11.0f)));
            auto agv = plugin.autoGainNow.load();
            g.drawText (ag ? String ("AUTO GAIN ") + (agv > 0 ? "+" : "") + String (agv, 1) + " dB" : String ("AUTO GAIN"), autoGainB, Justification::centred, false);
            in.removeFromTop (12);
            auto ka = in.removeFromLeft (74).toFloat();
            knob (g, ka, "GAIN", plugin.outputParam->getCurrentValueAsString(), easedKnob (5, plugin.outputParam->getCurrentNormalisedValue()), Colour (0xffe8e8ea), true,
                  knobHover[5].v, knobActive[5].v);
            outKnob = ka.withHeight (ka.getWidth());
            knobSlotParam[5] = plugin.outputParam.get(); knobSlotRect[5] = outKnob;
            in.removeFromLeft (30);
            auto mr = in.removeFromLeft (24).withHeight (74.0f);
            for (int c = 0; c < 2; ++c)
            {
                auto m = mr.removeFromLeft (8).toFloat(); mr.removeFromLeft (4);
                g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (m, 4.0f);
                const float db = Decibels::gainToDecibels (plugin.outPeak[(size_t) c].load(), -60.0f);
                const float h = m.getHeight() * jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
                g.setGradientFill (ColourGradient (Colour (0xff4fe07a), 0, m.getBottom(), Colour (0xffff5a6e), 0, m.getY(), false));
                g.fillRoundedRectangle (m.withTop (m.getBottom() - h), 4.0f);
            }
        }
    }

    //==========================================================================
    void mouseDown (const MouseEvent& e) override
    {
        drag = {};
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        // top bar
        if (prevB.contains (pos) || nextB.contains (pos))
        {
            const int n = (int) ChannelEQPlugin::presets().size();
            int i = (int) plugin.state.getProperty ("presetIndex", 0);
            i = (i + (prevB.contains (pos) ? n - 1 : 1)) % n;
            plugin.state.setProperty ("presetIndex", i, nullptr);
            plugin.loadPreset (i); selected = -1; repaint(); return;
        }
        if (presetB.contains (pos)) { showPresetMenu(); return; }
        for (int i = 0; i < abRects.size(); ++i) if (abRects[i].contains (pos)) { plugin.switchAB (i); selected = -1; repaint(); return; }
        for (int i = 0; i < phaseRects.size(); ++i)
            if (phaseRects[i].contains (pos))
            {
                // Linear: no phase shift (for the master, parallel paths, drum buses), at the cost of a delay the engine makes up
                um.beginNewTransaction ("Max EQ Phase");
                plugin.linearValue = i == 1;
                repaint(); return;
            }
        for (int i = 0; i < anRects.size(); ++i)
            if (anRects[i].contains (pos))
            {
                const int m = i == 0 ? 0 : (i == 1 ? 2 : 1);
                plugin.analyzerMode = m; plugin.state.setProperty ("analyzerMode", m, nullptr); spectrum.clear(); repaint(); return;
            }
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        // the band's bar
        for (auto& it : barItems)
            if (it.area.contains (pos)) { barAction (it.id); return; }
        // bottom
        if (autoGainB.contains (pos)) { um.beginNewTransaction ("Max EQ Auto Gain"); plugin.autoGainValue = ! plugin.autoGainValue.get(); repaint(); return; }
        if (selected < 0 && bandPanel.contains (pos) && plugin.bandsInUse() == 0)
        {
            um.beginNewTransaction ("Max EQ Add Band");
            selected = plugin.addBand (1000.0f, 0.0f);
            repaint(); return;
        }
        if (selected >= 0)
        {
            auto& v = plugin.values[(size_t) selected];
            for (int i = 0; i < modeRects.size(); ++i)
                if (modeRects[i].contains (pos) && ChannelEQ::hasGain (v.shape.get())) { setMode (selected, i); return; }
            for (int i = 0; i < stereoRects.size(); ++i)
                if (stereoRects[i].contains (pos)) { um.beginNewTransaction ("Max EQ Stereo"); v.stereo = i; repaint(); return; }
            if (trackB.contains (pos)) { um.beginNewTransaction ("Max EQ Track"); plugin.setTrack (selected, ! v.track.get()); repaint(); return; }
            if (v.track.get() && harmKnobRect.contains (pos))
            {
                um.beginNewTransaction ("Max EQ Harmonic");
                drag = {}; drag.harmBand = selected; drag.startY = pos.y; drag.startNorm = v.harm.get(); return;
            }
        }
        if (auto* prm = knobAt (pos))
        {
            um.beginNewTransaction ("Max EQ");
            drag.param = prm; drag.startNorm = prm->getCurrentNormalisedValue(); drag.startY = pos.y;
            prm->parameterChangeGestureBegin();
            return;
        }
        if (graph.contains (e.getPosition()))
        {
            const int best = pointAt (pos);
            if (best >= 0 && e.mods.isAltDown()) { plugin.soloBand = plugin.soloBand.load() == best ? -1 : best; selected = best; repaint(); return; }
            selected = best;
            if (best >= 0 && e.mods.isPopupMenu()) { showBandMenu (best); return; }
            if (best >= 0)
            {
                um.beginNewTransaction ("Max EQ");
                drag.band = best; drag.qMode = e.mods.isAltDown(); drag.startY = pos.y;
                auto& pr = plugin.params[(size_t) best];
                drag.startNorm = pr.q->getCurrentNormalisedValue();
                if (pr.on->getCurrentValue() < 0.5f) pr.on->setParameter (1.0f, sendNotification);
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
        if (drag.harmBand >= 0)
        {
            // the harmonic knob: up = higher (in octaves), Shift = fine; it snaps to halves unless Shift is held
            float h = drag.startNorm * std::pow (2.0f, (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.002f : 0.012f));
            if (! e.mods.isShiftDown()) h = std::round (h * 2.0f) / 2.0f;
            plugin.values[(size_t) drag.harmBand].harm = jlimit (0.5f, 32.0f, h);
            repaint(); return;
        }
        if (drag.band < 0) return;
        auto& pr = plugin.params[(size_t) drag.band];
        const int shape = plugin.values[(size_t) drag.band].shape.get();
        if (drag.qMode)
            pr.q->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + (drag.startY - e.position.y) * 0.004f * fine), sendNotification);
        else
        {
            const double fx = jlimit (20.0, 20000.0, xToFreq (jlimit ((float) graph.getX(), (float) graph.getRight(), e.position.x)));
            auto& vv = plugin.values[(size_t) drag.band];
            if (vv.track.get() && plugin.voicePitch() > 0)        // a tracked band: dragging sideways picks the harmonic
                vv.harm = jlimit (0.5f, 32.0f, (float) (e.mods.isShiftDown() ? fx / plugin.voicePitch() : std::round (fx / plugin.voicePitch() * 2.0) / 2.0));
            else pr.freq->setParameter ((float) fx, sendNotification);
            if (ChannelEQ::hasGain (shape))
                pr.gain->setParameter ((float) jlimit (-24.0, 24.0, yToDb (e.position.y) * (shape == ChannelEQ::tiltShelf ? 2.0 : 1.0)), sendNotification);
        }
        repaint();
    }

    void mouseMove (const MouseEvent& e) override
    {
        mousePos = e.position;
        bool overBar = false;
        for (auto& it : barItems) if (it.area.contains (e.position)) overBar = true;
        const bool h = graph.contains (e.getPosition()) && ! overBar && pointAt (e.position) < 0;
        if (h != hovering || (h && e.position.getDistanceFrom (hoverPos) > 0.5f)) { hovering = h; hoverPos = e.position; repaint (graph); }
    }
    void mouseExit (const MouseEvent&) override { mousePos = { -100, -100 }; if (hovering) { hovering = false; repaint (graph); } }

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
        auto& um = plugin.edit.getUndoManager();
        if (auto* prm = knobAt (e.position))
        {
            um.beginNewTransaction ("Max EQ Default");
            if (auto d = prm->getDefaultValue()) prm->setParameter (*d, sendNotification);
            repaint(); return;
        }
        if (! graph.contains (e.getPosition())) return;
        for (auto& it : barItems) if (it.area.contains (e.position)) return;
        const int hit = pointAt (e.position);
        if (hit >= 0)
        {
            um.beginNewTransaction ("Max EQ Band On / Off");
            auto& on = *plugin.params[(size_t) hit].on;
            on.setParameter (on.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification);
        }
        else
        {
            um.beginNewTransaction ("Max EQ Add Band");
            const int b = plugin.addBand ((float) xToFreq (e.position.x), (float) yToDb (e.position.y));
            if (b >= 0) selected = b;
        }
        repaint();
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        te::AutomatableParameter* prm = knobAt (e.position);
        if (prm == nullptr && graph.contains (e.getPosition()) && selected >= 0) prm = plugin.params[(size_t) selected].q.get();
        if (prm == nullptr) return;
        wheelParam = prm; wheelUntil = Time::getMillisecondCounterHiRes() + 600.0;
        const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        prm->setNormalisedParameter (jlimit (0.0f, 1.0f, prm->getCurrentNormalisedValue() + step), sendNotification);
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        if ((k == KeyPress::backspaceKey || k == KeyPress::deleteKey) && selected >= 0)
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Remove Band");
            plugin.removeBand (selected); selected = -1; repaint(); return true;
        }
        // arrows nudge the picked band: left / right = frequency (a semitone, Shift a tenth of one), up / down = gain (0.5 dB, Shift 0.1)
        if (selected >= 0)
        {
            const bool fine = k.getModifiers().isShiftDown();
            auto& pr = plugin.params[(size_t) selected];
            const int kc = k.getKeyCode();
            if (kc == KeyPress::leftKey || kc == KeyPress::rightKey)
            {
                const float st = (kc == KeyPress::rightKey ? 1.0f : -1.0f) * (fine ? 0.1f : 1.0f);
                pr.freq->setParameter (jlimit (20.0f, 20000.0f, pr.freq->getCurrentValue() * std::pow (2.0f, st / 12.0f)), sendNotification);
                repaint(); return true;
            }
            if ((kc == KeyPress::upKey || kc == KeyPress::downKey) && ChannelEQ::hasGain (plugin.values[(size_t) selected].shape.get()))
            {
                const float st = (kc == KeyPress::upKey ? 1.0f : -1.0f) * (fine ? 0.1f : 0.5f);
                pr.gain->setParameter (jlimit (-24.0f, 24.0f, pr.gain->getCurrentValue() + st), sendNotification);
                repaint(); return true;
            }
        }
        return false;
    }

private:
    // the band a double-click at this point would add (the same rule as addBand: cuts at the ends, else a bell)
    ChannelEQ::BandParams ghostBand (Point<float> pos) const
    {
        ChannelEQ::BandParams b;
        b.freq = (float) jlimit (20.0, 20000.0, xToFreq (pos.x));
        b.shape = b.freq < 32.0f ? ChannelEQ::lowCut : b.freq >= 14000.0f ? ChannelEQ::highShelf : ChannelEQ::bell;
        b.gainDb = ChannelEQ::isCut (b.shape) ? 0.0f : (float) jlimit (-24.0, 24.0, yToDb (pos.y));
        b.q = b.shape == ChannelEQ::bell ? 1.0f : 0.71f;
        b.slope = 2;
        return b;
    }
    int firstFreeSlot() const
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b) if (! plugin.values[(size_t) b].used.get()) return b;
        return 0;
    }
    static String noteName (double f)
    {
        const int m = (int) std::round (69.0 + 12.0 * std::log2 (f / 440.0));
        const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return String (n[((m % 12) + 12) % 12]) + String (m / 12 - 1);
    }
    bool hovering = false;
    Point<float> hoverPos, mousePos { -100, -100 };
    Rectangle<float> trackB, harmKnobRect;
    static String hzText (float f) { return f >= 1000.0f ? String (f / 1000.0f, 2) + " kHz" : String (roundToInt (f)) + " Hz"; }
    // the turning knobs ease to their values (a new band, a preset, A / B: they sweep there), lift under the pointer and
    // light up while turned; 5 band knobs + the output gain
    std::array<MaxLook::Smooth, 6> knobEase, knobHover, knobActive;
    std::array<float, 6> knobTarget {};
    std::array<te::AutomatableParameter*, 6> knobSlotParam {};
    std::array<Rectangle<float>, 6> knobSlotRect {};
    double wheelUntil = 0; te::AutomatableParameter* wheelParam = nullptr;
    float hoverOf (Rectangle<float> r) const { return r.contains (mousePos) ? 1.0f : 0.0f; }
    float easedKnob (int slot, float target)
    {
        knobTarget[(size_t) slot] = target;
        auto& e = knobEase[(size_t) slot];
        if (! e.started) e.step (target);
        return e.v;
    }
    bool stepKnobs()
    {
        bool moving = false;
        const double now = Time::getMillisecondCounterHiRes();
        for (size_t i = 0; i < 6; ++i)
        {
            static const bool shotKnobs = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).contains ("eqknob");   // (screenshots)
            const bool over = knobSlotParam[i] != nullptr && (knobSlotRect[i].contains (mousePos) || (shotKnobs && i == 0));
            const bool turning = knobSlotParam[i] != nullptr && (drag.param == knobSlotParam[i] || (wheelParam == knobSlotParam[i] && now < wheelUntil) || (shotKnobs && i == 1));
            moving |= knobEase[i].step (knobTarget[i], turning ? 0.7f : 0.3f);      // under the hand it follows at once
            moving |= knobHover[i].step (over ? 1.0f : 0.0f, 0.3f);
            moving |= knobActive[i].step (turning ? 1.0f : 0.0f, turning ? 0.4f : 0.12f);
        }
        return moving;
    }

    ChannelEQPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> top, graph;
    Rectangle<float> prevB, nextB, presetB, abBox, analyzerBox, phaseBox, undoB, redoB, powerB, bandPanel, outPanel, autoGainB, outKnob;
    Array<Rectangle<float>> abRects, anRects, phaseRects, modeRects, stereoRects;
    struct KnobHit { Rectangle<float> area; te::AutomatableParameter* param; };
    Array<KnobHit> knobRects;
    struct BarItem { Rectangle<float> area; int id; };
    std::vector<BarItem> barItems;
    static constexpr int range = 18;
    struct Drag { int band = -1; bool qMode = false; float startY = 0, startNorm = 0; te::AutomatableParameter* param = nullptr; int harmBand = -1; } drag;
    int64 lastHash = 0;
    std::array<float, 64> spectralShown {};
    static constexpr int fftOrder = 13, fftSize = 1 << fftOrder;
    dsp::FFT fft { fftOrder };
    std::vector<float> ring = std::vector<float> ((size_t) fftSize, 0.0f);
    int ringPos = 0;
    std::vector<float> spectrum;

    double rate() const { return plugin.getSampleRate() > 0 ? plugin.getSampleRate() : 48000.0; }
    double freqToX (double f) const { auto gr = graph.toDouble(); return gr.getX() + gr.getWidth() * std::log (f / 20.0) / std::log (1000.0); }
    double xToFreq (double x) const { auto gr = graph.toDouble(); return 20.0 * std::pow (1000.0, (x - gr.getX()) / gr.getWidth()); }
    double dbToY (double d) const { auto gr = graph.toDouble().reduced (0, 20); return gr.getCentreY() - d / range * gr.getHeight() * 0.5; }
    double yToDb (double y) const { auto gr = graph.toDouble().reduced (0, 20); return (gr.getCentreY() - y) / (gr.getHeight() * 0.5) * range; }

    float spectralPeakMove() const { float m = 0; for (auto v : spectralShown) m = jmin (m, v); return m; }

    void iconButton (Graphics& g, Rectangle<float> r, const String& glyph, bool lit = false)
    {
        EQLook::cardFill (g, r, 10.0f, lit ? Colour (0x1affffff) : Colour (0x0affffff));
        if (lit) { g.setColour (Colours::white.withAlpha (0.3f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f); }
        g.setColour (lit ? Colours::white : EQLook::dim); g.setFont (FontOptions (UI::fs (13.0f)));
        g.drawText (glyph, r, Justification::centred, false);
    }

    Point<float> handleOf (int b, const std::array<ChannelEQ::BandParams, ChannelEQ::numBands>& bands) const
    {
        const auto& p = bands[(size_t) b];
        const int shape = plugin.values[(size_t) b].shape.get();
        const float freq = plugin.params[(size_t) b].freq->getCurrentValue();
        double db = 0.0;
        if (ChannelEQ::isCut (shape)) { auto one = p; one.on = true; std::array<ChannelEQ::BandParams, ChannelEQ::numBands> a {}; for (auto& x : a) x.on = false; a[0] = one; db = ChannelEQ::magnitudeDb (a, freq, rate(), 0); }
        else if (shape == ChannelEQ::tiltShelf) db = p.gainDb * 0.5;
        else if (ChannelEQ::hasGain (shape)) db = plugin.params[(size_t) b].gain->getCurrentValue();
        return { (float) freqToX (freq), (float) jlimit ((double) graph.getY() + 12.0, (double) graph.getBottom() - 12.0, dbToY (db)) };
    }

    int pointAt (Point<float> pos) const
    {
        const auto bands = plugin.bands();
        int best = -1; float bestD = 16.0f;
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            if (! plugin.values[(size_t) b].used.get()) continue;
            auto d = handleOf (b, bands).getDistanceFrom (pos);
            if (d < bestD) { bestD = d; best = b; }
        }
        return best;
    }

    te::AutomatableParameter* knobAt (Point<float> pos)
    {
        if (outKnob.contains (pos)) return plugin.outputParam.get();
        for (auto& k : knobRects) if (k.area.contains (pos)) return k.param;
        return nullptr;
    }

    void setMode (int b, int md)
    {
        plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Mode");
        plugin.values[(size_t) b].mode = md;
        if (md != 0 && std::abs (plugin.params[(size_t) b].range->getCurrentValue()) < 0.1f) plugin.params[(size_t) b].range->setParameter (-6.0f, sendNotification);
        repaint();
    }

    // the small bar over the picked point: name and values, then on / off, shape, mode, stereo, solo, remove
    void drawBandBar (Graphics& g, const std::array<ChannelEQ::BandParams, ChannelEQ::numBands>& bands, Rectangle<float> gr)
    {
        const auto& bp = bands[(size_t) selected];
        const auto& pr = plugin.params[(size_t) selected];
        const auto col = EQLook::bandColour (selected);
        const auto pt = handleOf (selected, bands);
        String vals = pr.freq->getCurrentValueAsString();
        if (ChannelEQ::hasGain (bp.shape)) vals << "   " << pr.gain->getCurrentValueAsString();
        if (ChannelEQ::isCut (bp.shape)) vals << "   " << pr.slope->getCurrentValueAsString();
        if (ChannelEQ::hasQ (bp.shape)) vals << "   Q " << pr.q->getCurrentValueAsString();
        const bool canDyn = ChannelEQ::hasGain (bp.shape);
        struct I { String t; int id; bool lit; };
        const I items[] = { { String (juce::CharPointer_UTF8 ("\xe2\x8f\xbb")), 0, bp.on },
                            { String (ChannelEQ::shapeName (bp.shape)), 1, false },
                            { String (ChannelEQ::modeName (canDyn ? bp.mode : 0)), 2, canDyn && bp.mode != 0 },
                            { String (ChannelEQ::stereoName (bp.stereo)), 3, bp.stereo != 0 },
                            { "Solo", 4, plugin.soloBand.load() == selected },
                            { String (juce::CharPointer_UTF8 ("\xe2\x9c\x95")), 5, false } };
        float w = 24.0f;
        Array<float> ws;
        for (auto& it : items) { const float x = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f)), it.t) + 22.0f; ws.add (x); w += x + 6.0f; }
        w = jmax (w, (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), vals) + 100.0f);
        const float h = 62.0f;
        auto r = Rectangle<float> (pt.x - w * 0.5f, pt.y - h - 26.0f, w, h);
        if (r.getY() < gr.getY() + 6.0f) r.setY (pt.y + 26.0f);
        r.setX (jlimit (gr.getX() + 6.0f, gr.getRight() - w - 6.0f, r.getX()));
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (r.translated (0, 4), 14.0f);
        EQLook::cardFill (g, r, 14.0f, Colour (0xff1a1a1c));
        g.setColour (Colours::white.withAlpha (0.14f)); g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);
        auto row1 = r.reduced (14, 8).removeFromTop (18);
        g.setColour (col); g.setFont (EQLook::caps (10.0f, 0.16f));
        g.drawText ("BAND " + String (selected + 1), row1, Justification::centredLeft, false);
        g.setColour (EQLook::text); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (vals, row1.withTrimmedLeft (62), Justification::centredLeft, false);
        float x = r.getX() + 12.0f;
        for (int i = 0; i < 6; ++i)
        {
            auto ir = Rectangle<float> (x, r.getY() + 30.0f, ws[i], 22.0f);
            const bool lit = items[i].lit;
            g.setColour (lit ? col.withAlpha (0.18f) : Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (ir, 7.0f);
            g.setColour (lit ? col.withAlpha (0.55f) : Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (ir.reduced (0.5f), 7.0f, 1.0f);
            g.setColour (lit ? col.brighter (0.6f) : Colour (0xffb9b9be)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (items[i].t, ir, Justification::centred, false);
            barItems.push_back ({ ir, items[i].id });
            x += ws[i] + 6.0f;
        }
        g.setColour (Colours::white.withAlpha (0.18f));
        g.drawLine (pt.x, r.getY() < pt.y ? r.getBottom() : r.getY(), pt.x, r.getY() < pt.y ? pt.y - 13.0f : pt.y + 13.0f, 1.0f);
    }

    void barAction (int id)
    {
        if (selected < 0) return;
        auto& um = plugin.edit.getUndoManager();
        const int b = selected;
        switch (id)
        {
            case 0: { um.beginNewTransaction ("Max EQ Band On / Off"); auto& on = *plugin.params[(size_t) b].on; on.setParameter (on.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); break; }
            case 1:
            {
                PopupMenu m;
                for (int s = 0; s < ChannelEQ::numShapes; ++s)
                    m.addItem (ChannelEQ::shapeName (s), true, plugin.values[(size_t) b].shape.get() == s, [this, b, s]
                    {
                        plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Shape");
                        auto& vv = plugin.values[(size_t) b];
                        vv.shape = s;
                        if (! ChannelEQ::hasGain (s)) vv.mode = ChannelEQ::staticMode;
                        repaint();
                    });
                if (ChannelEQ::isCut (plugin.values[(size_t) b].shape.get()))
                {
                    m.addSeparator();
                    const char* sl[] = { "6 dB/Oct", "12 dB/Oct", "24 dB/Oct", "48 dB/Oct" };
                    for (int i = 0; i < 4; ++i)
                        m.addItem (sl[i], true, roundToInt (plugin.params[(size_t) b].slope->getCurrentValue()) == i,
                                   [this, b, i] { plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Slope"); plugin.params[(size_t) b].slope->setParameter ((float) i, sendNotification); repaint(); });
                }
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
                return;
            }
            case 2:
            {
                if (! ChannelEQ::hasGain (plugin.values[(size_t) b].shape.get())) return;
                PopupMenu m;
                for (int md = 0; md < 3; ++md)
                    m.addItem (String (ChannelEQ::modeName (md)) + (md == 2 ? String (" (adds ") + String (roundToInt (1000.0 * ChannelEQ::SpectralStage::latency / rate())) + " ms latency)" : String()),
                               true, plugin.values[(size_t) b].mode.get() == md, [this, b, md] { setMode (b, md); });
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
                return;
            }
            case 3:
            {
                PopupMenu m;
                for (int s = 0; s < 5; ++s)
                    m.addItem (ChannelEQ::stereoName (s), true, plugin.values[(size_t) b].stereo.get() == s,
                               [this, b, s] { plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Stereo"); plugin.values[(size_t) b].stereo = s; repaint(); });
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
                return;
            }
            case 4: plugin.soloBand = plugin.soloBand.load() == b ? -1 : b; break;
            case 5: um.beginNewTransaction ("Max EQ Remove Band"); plugin.removeBand (b); selected = -1; break;
            default: break;
        }
        repaint();
    }

    void showBandMenu (int b)
    {
        selected = b;
        PopupMenu m;
        m.addItem ("Solo (hear only this band)", true, plugin.soloBand.load() == b, [this, b] { plugin.soloBand = plugin.soloBand.load() == b ? -1 : b; repaint(); });
        m.addItem ("Remove Band", [this, b] { plugin.edit.getUndoManager().beginNewTransaction ("Max EQ Remove Band"); plugin.removeBand (b); selected = -1; repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void showPresetMenu()
    {
        PopupMenu m;
        const auto& ps = ChannelEQPlugin::presets();
        for (int i = 0; i < (int) ps.size(); ++i)
            m.addItem (ps[(size_t) i].name, [this, i] { plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); selected = -1; repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void timerCallback() override
    {
        int64 h = plugin.analyzerMode.load() * 7 + plugin.soloBand.load() * 13 + (plugin.autoGainValue.get() ? 1 : 0) + (plugin.isEnabled() ? 3 : 0);
        for (auto p : plugin.getAutomatableParameters()) h = h * 31 + (int64) (p->getCurrentValue() * 1000.0f);
        for (auto& v : plugin.values) h = h * 31 + v.shape.get() * 100 + v.stereo.get() * 10 + v.mode.get() + (v.used.get() ? 1000 : 0);
        for (auto& d : plugin.dynNow) h = h * 31 + (int64) (d.load() * 50.0f);
        h = h * 31 + (int64) (plugin.voicePitch() * 4.0f);                                     // a tracked band moves with the voice
        for (auto& v : plugin.values) h = h * 31 + (v.track.get() ? 7 : 0) + (int64) (v.harm.get() * 20.0f);
        for (auto& d : plugin.outPeak) h = h * 31 + (int64) (d.load() * 200.0f);
        h = h * 31 + (int64) (plugin.autoGainNow.load() * 100.0f) + plugin.state.getProperty ("abSlot", 0).toString().hashCode();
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
        for (auto& d : plugin.outPeak) d = d.load() * 0.85f;
        if (stepKnobs()) changed = true;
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
        // the power in 1/6 octave around each column (a natural, ear-like curve rather than single FFT bins),
        // tilted 4.5 dB / octave so a balanced mix reads flat
        std::vector<float> now ((size_t) cols);
        for (int c = 0; c < cols; ++c)
        {
            const double fc = 20.0 * std::pow (1000.0, (c + 0.5) / cols);
            const double lo = fc / std::pow (2.0, 1.0 / 12.0), hi = fc * std::pow (2.0, 1.0 / 12.0);
            const double bLo = lo / sr * fftSize, bHi = hi / sr * fftSize;
            int b0 = jlimit (1, fftSize / 2 - 1, (int) std::floor (bLo)), b1 = jlimit (b0, fftSize / 2 - 1, (int) std::ceil (bHi));
            double e = 0, wsum = 0;
            for (int b = b0; b <= b1; ++b)
            {
                const double x = (b - 0.5 * (bLo + bHi)) / jmax (0.5, 0.5 * (bHi - bLo));       // a soft (raised cosine) window
                const double w = std::abs (x) >= 1.0 ? 0.15 : 0.5 + 0.5 * std::cos (MathConstants<double>::pi * x);
                e += w * (double) buf[(size_t) b] * buf[(size_t) b]; wsum += w;
            }
            const float mag = (float) std::sqrt (e / jmax (1.0e-9, wsum));
            now[(size_t) c] = Decibels::gainToDecibels (mag * norm, -120.0f) + 4.5f * (float) std::log2 (fc / 1000.0);
        }
        // calm ballistics: it rises quickly and settles back slowly (about 12 dB a second), like a good meter
        for (int c = 0; c < cols; ++c)
        {
            auto& v = spectrum[(size_t) c];
            const float db = now[(size_t) c];
            v = db > v ? v + (db - v) * 0.45f : jmax (db, v - 0.4f);
        }
        return true;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> ChannelEQPlugin::createEditor() { return std::make_unique<ChannelEQEditor> (*this); }
