#include "maxdsp/VoiceColor.h"
#include <utility>
#include <algorithm>
#include <vector>

namespace maxdsp
{
    namespace { constexpr double kPi = 3.14159265358979323846; }

    void VoiceColor::bell (Bq& b, double sr, double hz, double db, double q)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2 * kPi * std::clamp (hz, 20.0, 0.45 * sr) / sr;
        const double al = std::sin (w) / (2.0 * q), a0 = 1.0 + al / A;
        b.b0 = (1.0 + al * A) / a0; b.b1 = -2.0 * std::cos (w) / a0; b.b2 = (1.0 - al * A) / a0;
        b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al / A) / a0;
    }

    void VoiceColor::shelf (Bq& b, double sr, double hz, double db, bool high)
    {
        // RBJ shelves, S = 0.7 (minimum phase: their inverse is stable)
        const double A = std::pow (10.0, db / 40.0), w = 2 * kPi * std::clamp (hz, 20.0, 0.45 * sr) / sr, cs = std::cos (w);
        const double al = std::sin (w) / 2 * std::sqrt ((A + 1 / A) * (1 / 0.7 - 1) + 2), sa = 2 * std::sqrt (A) * al;
        if (high)
        {
            const double a0 = (A + 1) - (A - 1) * cs + sa;
            b.b0 = A * ((A + 1) + (A - 1) * cs + sa) / a0; b.b1 = -2 * A * ((A - 1) + (A + 1) * cs) / a0; b.b2 = A * ((A + 1) + (A - 1) * cs - sa) / a0;
            b.a1 = 2 * ((A - 1) - (A + 1) * cs) / a0; b.a2 = ((A + 1) - (A - 1) * cs - sa) / a0;
        }
        else
        {
            const double a0 = (A + 1) + (A - 1) * cs + sa;
            b.b0 = A * ((A + 1) - (A - 1) * cs + sa) / a0; b.b1 = 2 * A * ((A - 1) - (A + 1) * cs) / a0; b.b2 = A * ((A + 1) - (A - 1) * cs - sa) / a0;
            b.a1 = -2 * ((A - 1) + (A + 1) * cs) / a0; b.a2 = ((A + 1) + (A - 1) * cs - sa) / a0;
        }
    }

    VoiceColor::Bq VoiceColor::inverse (const Bq& b)
    {
        Bq r; r.b0 = 1.0 / b.b0; r.b1 = b.a1 / b.b0; r.b2 = b.a2 / b.b0; r.a1 = b.b1 / b.b0; r.a2 = b.b2 / b.b0;
        return r;
    }

    void VoiceColor::reset()
    {
        for (Bq* b : { &preTilt, &postTilt, &preFocus, &postFocus, &dc, &warm, &tapeTop }) b->clear();
        for (auto& a : adaa) a.reset();
        fresh = true;                  // (2026-12-26, plugins-8) the shaper rests at its bias, not at 0: that jump was a thump at the start
    }

    void VoiceColor::design()
    {
        const double d = std::clamp (drive, 0.0, 100.0);
        g = 0.643 * std::pow (10.0, (d - 20.0) / 80.0);          // Drive 20: the calibration point; 100: +20 dB
        wet = std::min (1.0, d / 10.0);                            // Drive 0: clean (faded in over the first 10 %)
        t = 0.22 * (std::clamp (evenOddNow(), -100.0, 100.0) + 100.0) / 100.0;   // tanh at the bias: the even part
        gb = std::atanh (t);
        norm = 1.0 / (g * (1.0 - t * t));                          // the curve's own small-signal gain taken out
        const auto keep = [] (Bq& dst, const Bq& src) { auto z1a = dst.z1[0], z1b = dst.z1[1], z2a = dst.z2[0], z2b = dst.z2[1];
                                                       dst = src; dst.z1[0] = z1a; dst.z1[1] = z1b; dst.z2[0] = z2a; dst.z2[1] = z2b; };
        Bq b;
        shelf (b, sr, 1000.0, std::clamp (tone, -100.0, 100.0) * 0.06, true);   keep (preTilt, b);  keep (postTilt, inverse (b));
        bell (b, sr, std::clamp (focusNow(), 100.0, 10000.0), 4.0, 0.7);       keep (preFocus, b); keep (postFocus, inverse (b));
        // DC (and sub) out of the added part only: 2nd-order high-pass at 20 Hz
        { const double K = std::tan (kPi * 20.0 / sr), q = 0.7071067811865476, a0 = 1.0 + K / q + K * K;
          b.b0 = 1.0 / a0; b.b1 = -2.0 / a0; b.b2 = 1.0 / a0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0; keep (dc, b); }
        shelf (b, sr, 9000.0, mode == Mode::tape ? -4.0 : mode == Mode::console ? -1.0 : -2.0, true); keep (tapeTop, b);   // the added part's top
        shelf (b, sr, mode == Mode::tape ? 110.0 : 220.0, warmthNow() * std::clamp (mix, 0.0, 100.0) / 100.0 * wet, false); keep (warm, b);
    }

    double VoiceColor::transfer (double x) const
    {
        const double y = (std::tanh (g * x + gb) - t) * norm;
        return x + (y - x) * wet * std::clamp (mix, 0.0, 100.0) / 100.0;
    }

    void VoiceColor::process (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        if (std::exchange (fresh, false)) for (auto& a : adaa) a.prev = gb;
        const double m = std::clamp (mix, 0.0, 100.0) / 100.0 * wet;
        const double go = std::pow (10.0, outDb / 20.0);
        // warmth follows the mix (design() keeps the filter state)
        { Bq w; shelf (w, sr, mode == Mode::tape ? 110.0 : 220.0, warmthNow() * m, false);
          auto z1a = warm.z1[0], z1b = warm.z1[1], z2a = warm.z2[0], z2b = warm.z2[1];
          warm = w; warm.z1[0] = z1a; warm.z1[1] = z1b; warm.z2[0] = z2a; warm.z2[1] = z2b; }
        for (int c = 0; c < nc; ++c)
        {
            float* d = ch[c];
            for (int i = 0; i < n; ++i)
            {
                const double x = d[i];
                double y = x;
                if (m > 0.0)
                {
                    const double p = preFocus.run (preTilt.run (x, c), c);
                    const double u = g * p + gb;
                    const double s = (u + adaa[(size_t) c].residual (u) - t) * norm;   // the shaped voice, its linear gain 1
                    double nl = s - p;                                                   // what the curve added
                    nl = tapeTop.run (dc.run (postTilt.run (postFocus.run (nl, c), c), c), c);
                    y = x + m * nl;
                    y = warm.run (y, c);
                }
                d[i] = (float) (y * go);
            }
        }
    }

    std::array<double, 10> VoiceColor::harmonics (double levelDb) const
    {
        VoiceColor v = *this;
        v.mix = 100.0; v.outDb = 0.0; v.design(); v.reset();
        const double f0 = 100.0, A = std::pow (10.0, levelDb / 20.0);
        const int n = (int) (0.6 * sr), keepN = (int) std::lround (0.4 * sr / (sr / f0)) * (int) std::lround (sr / f0);
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (A * std::sin (2 * kPi * f0 * i / sr));
        float* chp[1] = { x.data() };
        v.process (chp, 1, n);
        std::array<double, 10> h {};
        double h1 = 1e-30;
        for (int k = 1; k <= 10; ++k)
        {
            double re = 0, im = 0;
            for (int i = n - keepN; i < n; ++i)
            {   // Hann-windowed DFT bin at k f0
                const double w = 0.5 - 0.5 * std::cos (2 * kPi * (i - (n - keepN)) / keepN);
                re += w * x[(size_t) i] * std::cos (2 * kPi * k * f0 * i / sr); im += w * x[(size_t) i] * std::sin (2 * kPi * k * f0 * i / sr);
            }
            const double a = std::sqrt (re * re + im * im);
            if (k == 1) h1 = a;
            h[(size_t) (k - 1)] = 20.0 * std::log10 (a / h1 + 1e-12);
        }
        return h;
    }
}
