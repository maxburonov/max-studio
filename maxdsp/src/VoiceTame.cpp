#include "maxdsp/VoiceTame.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace maxdsp
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        void fft (std::vector<std::complex<double>>& a)
        {
            const int n = (int) a.size();
            for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
            for (int len = 2; len <= n; len <<= 1)
            {
                const double ang = -2.0 * kPi / len; const std::complex<double> wl (std::cos (ang), std::sin (ang));
                for (int i = 0; i < n; i += len)
                {
                    std::complex<double> w (1.0, 0.0);
                    for (int k = 0; k < len / 2; ++k)
                    { const auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + len / 2)] * w; a[(size_t) (i + k)] = u + v; a[(size_t) (i + k + len / 2)] = u - v; w *= wl; }
                }
            }
        }

        // long-term power spectrum (dB per bin) of the voiced part: Hann 8192, hop 4096, frames within 40 dB of the loudest
        std::vector<double> ltas (const float* x, int n, int N)
        {
            std::vector<double> e, pw ((size_t) N / 2 + 1, 0.0);
            for (int i = 0; i + N <= n; i += N / 2) { double s = 0; for (int k = 0; k < N; ++k) s += (double) x[i + k] * x[i + k]; e.push_back (s); }
            if (e.empty()) return {};
            const double top = *std::max_element (e.begin(), e.end());
            std::vector<std::complex<double>> b ((size_t) N);
            int f = 0, used = 0;
            for (int i = 0; i + N <= n; i += N / 2, ++f)
            {
                if (e[(size_t) f] < top * 1e-4 || e[(size_t) f] <= 0) continue;
                for (int k = 0; k < N; ++k) b[(size_t) k] = { x[i + k] * (0.5 - 0.5 * std::cos (2 * kPi * k / N)), 0.0 };
                fft (b);
                for (int k = 0; k <= N / 2; ++k) pw[(size_t) k] += std::norm (b[(size_t) k]);
                ++used;
            }
            if (used == 0) return {};
            for (auto& p : pw) p = 10.0 * std::log10 (p / used + 1e-30);
            return pw;
        }

        void highPass (double sr, double hz, double q, double& b0, double& b1, double& b2, double& a1, double& a2)
        {
            const double K = std::tan (kPi * hz / sr), a0 = 1.0 + K / q + K * K;
            b0 = 1.0 / a0; b1 = -2.0 / a0; b2 = 1.0 / a0; a1 = 2.0 * (K * K - 1.0) / a0; a2 = (1.0 - K / q + K * K) / a0;
        }
    }

    // ------------------------------------------------------------------ resonances
    int VoiceResonances::learn (const float* x, int n, double rate)
    {
        num = 0;
        const int N = 8192;
        const auto L = ltas (x, n, N);
        if (L.empty()) { design(); return 0; }
        const double df = rate / N;
        // the spectrum on a 1/12-octave grid 800 Hz - 8 kHz (lower down the peaks are the sung notes themselves): each point the mean power over +-1/24 octave, and the
        // 1-octave average around it; a resonance = a point standing over its octave (not the sung note's harmonics)
        auto bandDb = [&] (double lo, double hi)
        {
            const int a = std::max (1, (int) std::ceil (lo / df)), b = std::min (N / 2, (int) std::floor (hi / df));
            double s = 0; int c = 0; for (int k = a; k <= b; ++k) { s += std::pow (10.0, L[(size_t) k] / 10.0); ++c; }
            return c > 0 ? 10.0 * std::log10 (s / c) : -300.0;
        };
        const int G = (int) std::floor (std::log2 (std::min (8000.0, 0.45 * rate) / 800.0) * 12.0) + 1;
        std::vector<double> hz ((size_t) G), ex ((size_t) G);
        for (int i = 0; i < G; ++i)
        {
            const double c = 800.0 * std::pow (2.0, i / 12.0); hz[(size_t) i] = c;
            ex[(size_t) i] = bandDb (c * std::pow (2.0, -1.0 / 24), c * std::pow (2.0, 1.0 / 24)) - bandDb (c / std::sqrt (2.0), c * std::sqrt (2.0));
        }
        struct P { int i; double e; };
        std::vector<P> peaks;
        for (int i = 1; i + 1 < G; ++i)
            if (ex[(size_t) i] > 2.0 && ex[(size_t) i] >= ex[(size_t) i - 1] && ex[(size_t) i] >= ex[(size_t) i + 1]) peaks.push_back ({ i, ex[(size_t) i] });
        std::sort (peaks.begin(), peaks.end(), [] (const P& a, const P& b) { return a.e > b.e; });
        for (auto& p : peaks)
        {
            if (num >= kMax) break;
            bool near = false;
            for (int i = 0; i < num; ++i) if (std::abs (std::log2 (hz[(size_t) p.i] / cut[(size_t) i].hz)) < 1.0 / 4.0) near = true;
            if (near) continue;
            int a = p.i, b = p.i;                      // width: where the excess falls to half of its peak
            while (a > 0 && ex[(size_t) a] > 0.5 * p.e) --a;
            while (b + 1 < G && ex[(size_t) b] > 0.5 * p.e) ++b;
            const double bwOct = std::max (1.0, (double) (b - a)) / 12.0;
            cut[(size_t) num++] = { hz[(size_t) p.i], -std::min (8.0, 1.2 * (p.e - 1.0)), std::clamp (1.41 / bwOct, 2.0, 10.0) };
        }
        design();
        return num;
    }

    void VoiceResonances::prepare (double sampleRate) { sr = sampleRate; design(); reset(); }
    void VoiceResonances::reset() { for (auto& b : bq) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0; }

    void VoiceResonances::design()
    {
        for (int i = 0; i < kMax; ++i)
        {
            auto& b = bq[(size_t) i];
            const double g = i < num ? cut[(size_t) i].db * amount / 100.0 : 0.0;
            if (i >= num || std::abs (g) < 1e-3 || cut[(size_t) i].hz <= 0 || cut[(size_t) i].hz > 0.45 * sr) { b.b0 = 1; b.b1 = b.b2 = b.a1 = b.a2 = 0; continue; }
            const double A = std::pow (10.0, g / 40.0), w = 2.0 * kPi * cut[(size_t) i].hz / sr, al = std::sin (w) / (2.0 * cut[(size_t) i].q), a0 = 1.0 + al / A;
            b.b0 = (1.0 + al * A) / a0; b.b1 = -2.0 * std::cos (w) / a0; b.b2 = (1.0 - al * A) / a0; b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al / A) / a0;
        }
    }

    void VoiceResonances::process (float* const* ch, int nc, int n)
    {
        if (num == 0) return;
        nc = std::min (nc, 2);
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i)
            {
                double v = ch[c][i];
                for (int k = 0; k < num; ++k) v = bq[(size_t) k].run (v, c);
                ch[c][i] = (float) v;
            }
    }

    // ------------------------------------------------------------------ de-esser
    void VoiceDeEsser::prepare (double sampleRate) { sr = sampleRate; design(); reset(); }

    void VoiceDeEsser::design()
    {
        // split at 4.5 kHz, Linkwitz-Riley 4th order (two 2nd-order Butterworths each side): low + high sums flat
        const double fc = std::min (4500.0, 0.4 * sr), q = 0.7071067811865476;
        highPass (sr, fc, q, hp1.b0, hp1.b1, hp1.b2, hp1.a1, hp1.a2); hp2 = hp1;
        const double K = std::tan (kPi * fc / sr), a0 = 1.0 + K / q + K * K;
        lp1.b0 = K * K / a0; lp1.b1 = 2.0 * K * K / a0; lp1.b2 = K * K / a0; lp1.a1 = 2.0 * (K * K - 1.0) / a0; lp1.a2 = (1.0 - K / q + K * K) / a0; lp2 = lp1;
        det1 = hp1; det2 = hp2;
    }

    void VoiceDeEsser::reset()
    {
        for (auto* b : { &hp1, &hp2, &lp1, &lp2, &det1, &det2 }) for (int c = 0; c < 2; ++c) b->z1[c] = b->z2[c] = 0;
        eHi = eAll = 0; gr = 0; lastGr = 0;
    }

    void VoiceDeEsser::learn (const float* x, int n, double rate)
    {
        // the voice's normal top-band ratio: the median over its active 5 ms frames
        VoiceDeEsser d; d.prepare (rate);
        const int w = std::max (1, (int) (0.005 * rate));
        std::vector<double> r, e;
        double sh = 0, sa = 0; int k = 0;
        for (int i = 0; i < n; ++i)
        {
            const double v = x[i], h = d.det2.run (d.det1.run (v, 0), 0);
            sh += h * h; sa += v * v;
            if (++k == w) { r.push_back (10.0 * std::log10 ((sh + 1e-20) / (sa + 1e-20))); e.push_back (sa); sh = sa = 0; k = 0; }
        }
        if (e.empty()) return;
        const double top = *std::max_element (e.begin(), e.end());
        std::vector<double> act;
        for (size_t i = 0; i < r.size(); ++i) if (e[i] > top * 3e-4) act.push_back (r[i]);
        if (act.size() < 20) return;
        std::nth_element (act.begin(), act.begin() + (long) act.size() / 2, act.end());
        normalDb = act[act.size() / 2];
    }

    void VoiceDeEsser::process (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        const double att = 1.0 - std::exp (-1.0 / (0.0005 * sr)), rel = 1.0 - std::exp (-1.0 / (0.040 * sr));
        const double gAtt = 1.0 - std::exp (-1.0 / (0.001 * sr)), gRel = 1.0 - std::exp (-1.0 / (0.060 * sr));
        const double margin = 6.0 + (100.0 - std::clamp (amount, 0.0, 150.0)) * 0.08;   // 100 %: 6 dB over normal; 0 %: 14 dB
        const double k = std::clamp (amount, 0.0, 150.0) / 100.0;
        for (int i = 0; i < n; ++i)
        {
            double hi[2] = { 0, 0 }, lo[2] = { 0, 0 }, x[2] = { 0, 0 }, dh = 0, da = 0;
            for (int c = 0; c < nc; ++c)
            {
                x[c] = ch[c][i];
                hi[c] = hp2.run (hp1.run (x[c], c), c);
                lo[c] = lp2.run (lp1.run (x[c], c), c);
                dh += hi[c] * hi[c]; da += x[c] * x[c];
            }
            eHi += (dh - eHi) * (dh > eHi ? att : rel);
            eAll += (da - eAll) * (da > eAll ? att : rel);
            const double over = 10.0 * std::log10 ((eHi + 1e-20) / (eAll + 1e-20)) - (normalDb + margin);
            const double target = over > 0 && eAll > 1e-9 ? std::min (12.0, over * 0.75 * k) : 0.0;   // ratio 4:1 on the excess
            gr += (target - gr) * (target > gr ? gAtt : gRel);
            const double g = std::pow (10.0, -gr / 20.0);
            for (int c = 0; c < nc; ++c) ch[c][i] = (float) (lo[c] + hi[c] * g);
        }
        lastGr = (float) gr;
    }

    // ------------------------------------------------------------------ tone match
    double VoiceToneMatch::bandHz (int i) const { return 62.5 * std::pow (2.0, i); }

    void VoiceToneMatch::learn (const std::vector<float>& v, const std::vector<float>& tg, double (*gridHz) (int))
    {
        if (v.size() != tg.size() || v.empty()) { clear(); return; }
        const int G = (int) v.size();
        for (int k = 0; k < kBands; ++k)
        {
            const double c = bandHz (k); double s = 0; int n = 0;
            for (int i = 0; i < G; ++i) if (std::abs (std::log2 (gridHz (i) / c)) <= 0.5) { s += tg[(size_t) i] - v[(size_t) i]; ++n; }
            want[(size_t) k] = n > 0 ? std::clamp (s / n, -9.0, 9.0) : 0.0;
        }
        learnt = true;
        design();
    }

    VoiceToneMatch::Bq VoiceToneMatch::bell (double hz, double db) const
    {
        Bq b; const double A = std::pow (10.0, db / 40.0), w = 2.0 * kPi * std::min (hz, 0.45 * sr) / sr, al = std::sin (w) / (2.0 * 1.41), a0 = 1.0 + al / A;
        b.b0 = (1.0 + al * A) / a0; b.b1 = -2.0 * std::cos (w) / a0; b.b2 = (1.0 - al * A) / a0; b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al / A) / a0;
        return b;
    }

    void VoiceToneMatch::design()
    {
        const double k = learnt ? std::clamp (amount, 0.0, 140.0) / 100.0 : 0.0;
        std::array<double, kBands> w {};
        for (int i = 0; i < kBands; ++i) { w[(size_t) i] = want[(size_t) i] * k; gain[(size_t) i] = w[(size_t) i]; }
        auto magAt = [this] (const Bq& b, double f)
        {
            const std::complex<double> z = std::polar (1.0, -2.0 * kPi * f / sr);
            return 20.0 * std::log10 (std::abs ((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z)) + 1e-12);
        };
        for (int it = 0; it < 6; ++it)       // the bells overlap: adjust each so the sum hits the wanted gains
        {
            std::array<Bq, kBands> t; for (int i = 0; i < kBands; ++i) t[(size_t) i] = bell (bandHz (i), gain[(size_t) i]);
            for (int i = 0; i < kBands; ++i)
            {
                double r = 0; for (auto& b : t) r += magAt (b, std::min (bandHz (i), 0.45 * sr));
                gain[(size_t) i] = std::clamp (gain[(size_t) i] + 0.7 * (w[(size_t) i] - r), -12.0, 12.0);
            }
        }
        for (int i = 0; i < kBands; ++i)
        {
            const auto b = bell (bandHz (i), gain[(size_t) i]);
            auto& q = bq[(size_t) i]; q.b0 = b.b0; q.b1 = b.b1; q.b2 = b.b2; q.a1 = b.a1; q.a2 = b.a2;   // state kept
        }
    }

    double VoiceToneMatch::curveDb (double hz) const
    {
        double r = 0;
        for (int i = 0; i < kBands; ++i)
        {
            const auto& b = bq[(size_t) i];
            const std::complex<double> z = std::polar (1.0, -2.0 * kPi * std::min (hz, 0.49 * sr) / sr);
            r += 20.0 * std::log10 (std::abs ((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z)) + 1e-12);
        }
        return r;
    }

    void VoiceToneMatch::reset() { for (auto& b : bq) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0; }

    void VoiceToneMatch::process (float* const* ch, int nc, int n)
    {
        if (! learnt) return;
        nc = std::min (nc, 2);
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i) { double v = ch[c][i]; for (auto& b : bq) v = b.run (v, c); ch[c][i] = (float) v; }
    }
}
