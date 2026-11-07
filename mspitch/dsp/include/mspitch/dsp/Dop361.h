#pragma once
// Max Glow, model 361: a four-band "lift the quiet detail" processor of the public Dolby-A type (bands below 80 Hz,
// 80 Hz - 3 kHz as the input minus the two outer bands, above 3 kHz, above 9 kHz; each band adds itself back with a
// gain that falls as its level rises), after a gentle wide-band compressor. Every number below was fitted by null
// tests against the reference's renders (Plugin Lab "extra" signals, 2026-11-08; mspitch/tools/glowfit/dop361.cpp
// is the same processor, dopfit.py the fit). Standard C++ only.
#include <array>
#include <cmath>
#include <vector>

namespace mspitch
{
    class Dop361
    {
    public:
        // the fitted parameters: k f1 q1 f3 q3 f4 q4, then per band c th p r attackMs releaseMs, then det fb,
        // then the compressor: pos thrDb ratio kneeDb attackMs releaseMs rms makeupDb
        static constexpr int numParams = 41;
        using Params = std::array<double, numParams>;

        // Compression 0.4 (the default), fitted on voice, bursts, pink noise, two tones and level sweeps:
        // voice null -31.4 dB fully wet, -43.6 dB as put on a track (dry + 1/4 of the effect)
        static Params fitDefault()
        {
            return { 1.27456922, 96.7028719, 0.86331235, 2813.67882, 0.614078189, 8478.92037, 0.614829286,
                     2.0611307, 0.0825693653, 1.09984584, 0.396960817, 36.2988393, 61.1352749,
                     2.06575393, 0.0739831904, 0.676027525, 0.383667582, 16.8413607, 28.9219285,
                     2.70440043, 0.0510355397, 1.15323413, 0.552918205, 8.57371573, 8.21741555,
                     1.66397238, 0.0354410925, 2.42104366, 1.41962175, 83.8185209, 2.04762136,
                     1, 0, 0, -19.9010197, 1.57193576, 92.8367643, 104.027457, 30.5330756, 1, -1.17822393 };
        }

        void prepare (double sampleRate, const Params& p)
        {
            sr = sampleRate; P = p;
            for (auto& c : ch) c = Channel();
            for (auto& c : ch)
            {
                c.lp1 = rbj (true, P[1], P[2]); c.hp3 = rbj (false, P[3], P[4]); c.hp4 = rbj (false, P[5], P[6]);
                for (int b = 0; b < 4; ++b) c.g[(size_t) b] = P[(size_t) (7 + 6 * b)];
            }
            for (int b = 0; b < 4; ++b)
            {
                ka[(size_t) b] = 1.0 - std::exp (-1.0 / (P[(size_t) (11 + 6 * b)] * 0.001 * sr));
                kr[(size_t) b] = 1.0 - std::exp (-1.0 / (P[(size_t) (12 + 6 * b)] * 0.001 * sr));
            }
            cka = 1.0 - std::exp (-1.0 / (P[37] * 0.001 * sr));
            ckr = 1.0 - std::exp (-1.0 / (P[38] * 0.001 * sr));
            cmk = std::pow (10.0, P[40] / 20.0);
        }
        void reset() { prepare (sr, P); }
        void resetChannel (int c)
        {
            auto& h = ch[(size_t) c]; h = Channel();
            h.lp1 = rbj (true, P[1], P[2]); h.hp3 = rbj (false, P[3], P[4]); h.hp4 = rbj (false, P[5], P[6]);
            for (int b = 0; b < 4; ++b) h.g[(size_t) b] = P[(size_t) (7 + 6 * b)];
        }

        // in place, each channel on its own (the reference was measured with the same signal on both)
        void process (float* const* chans, int numChannels, int n)
        {
            for (int c = 0; c < numChannels && c < 2; ++c)
                if (chans[c] != nullptr)
                    for (int i = 0; i < n; ++i)
                    {
                        const float x = chans[c][i];
                        double y = tick (ch[(size_t) c], std::isfinite (x) ? x : 0.0f);   // a bad input sample counts as silence
                        if (! std::isfinite (y)) { resetChannel (c); y = 0.0; }       // and the state never stays broken
                        chans[c][i] = (float) y;
                    }
        }
        // the last lift (dB, the largest band) for the window
        double liftDb() const { double m = 0; for (auto& c : ch) m = std::max (m, c.liftDb); return m; }

    private:
        struct Biq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                     double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
        struct Channel { Biq lp1, hp3, hp4; std::array<double, 4> env {}, g {}; double cenv = 0, liftDb = 0; };
        double sr = 48000.0;
        Params P = fitDefault();
        std::array<Channel, 2> ch;
        std::array<double, 4> ka {}, kr {};
        double cka = 1, ckr = 1, cmk = 1;

        Biq rbj (bool lp, double f, double q) const
        {
            f = std::min (f, 0.45 * sr);       // (a low sample rate: the corner stays under Nyquist)
            const double w = 2 * 3.14159265358979323846 * f / sr, c = std::cos (w), s = std::sin (w), al = s / (2 * q), a0 = 1 + al;
            Biq b;
            if (lp) { b.b0 = (1 - c) / 2 / a0; b.b1 = (1 - c) / a0; b.b2 = (1 - c) / 2 / a0; }
            else    { b.b0 = (1 + c) / 2 / a0; b.b1 = -(1 + c) / a0; b.b2 = (1 + c) / 2 / a0; }
            b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
            return b;
        }
        double compress (Channel& c, double v)
        {
            const bool rms = P[39] > 0.5;
            const double d = rms ? v * v : std::abs (v);
            c.cenv += (d > c.cenv ? cka : ckr) * (d - c.cenv);
            const double lv = 10 * std::log10 ((rms ? c.cenv * 2 : c.cenv * c.cenv * 2.4674) + 1e-30);
            const double thr = P[34], ratio = P[35], knee = P[36], o = lv - thr;
            double gr = 0;
            if (2 * o < -knee) gr = 0;
            else if (2 * o > knee) gr = o * (1 / ratio - 1);
            else gr = (1 / ratio - 1) * (o + knee / 2) * (o + knee / 2) / (2 * knee);
            return v * std::pow (10.0, gr / 20) * cmk;
        }
        double tick (Channel& c, double x)
        {
            const int cpos = (int) P[33];
            const double xin = cpos == 0 ? compress (c, x) : x;
            const double s1 = c.lp1.run (xin), s3 = c.hp3.run (xin), s4 = c.hp4.run (xin);
            const double band[4] = { s1, xin - s1 - s3, s3, s4 };
            const bool rmsDet = P[31] > 0.5, fb = P[32] > 0.5;
            double side = 0, maxG = 0;
            for (int b = 0; b < 4; ++b)
            {
                const double cc = P[(size_t) (7 + 6 * b)], th = P[(size_t) (8 + 6 * b)], pp = P[(size_t) (9 + 6 * b)], r = P[(size_t) (10 + 6 * b)];
                const double src = fb ? c.g[(size_t) b] * band[b] / cc : band[b];
                const double d = rmsDet ? src * src : std::abs (src);
                auto& e = c.env[(size_t) b];
                e += (d > e ? ka[(size_t) b] : kr[(size_t) b]) * (d - e);
                const double amp = rmsDet ? std::sqrt (e) * 1.41421356 : e * 1.5707963;
                c.g[(size_t) b] = cc * std::pow (1 + std::pow (amp / th, pp), -r / pp);
                side += c.g[(size_t) b] * band[b];
                maxG = std::max (maxG, c.g[(size_t) b]);
            }
            if (cpos == 2) side = compress (c, side);
            const double out = xin + side;
            c.liftDb = 20 * std::log10 (1 + maxG);
            return P[0] * (cpos == 1 ? compress (c, out) : out);
        }
    };
}
