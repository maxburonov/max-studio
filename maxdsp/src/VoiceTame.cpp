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

    double VoiceResonances::curveDb (double hz) const
    {
        double r = 0;
        for (int i = 0; i < num; ++i)
        {
            const auto& b = bq[(size_t) i];
            const std::complex<double> z = std::polar (1.0, -2.0 * kPi * std::min (hz, 0.49 * sr) / sr);
            r += 20.0 * std::log10 (std::abs ((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z)) + 1e-12);
        }
        return r;
    }

    void VoiceResonances::prepare (double sampleRate) { sr = sampleRate; design(); reset(); }
    void VoiceResonances::reset()
    {
        for (auto* arr : { &bq, &dn, &dw }) for (auto& b : *arr) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0;
        en.fill (0); ew.fill (0); gNow.fill (0); tick = 0;
        if (dynamic) design();
    }

    void VoiceResonances::bellCoefs (Bq& b, double hz, double db, double q) const
    {
        if (std::abs (db) < 1e-3 || hz <= 0 || hz > 0.45 * sr) { b.b0 = 1; b.b1 = b.b2 = b.a1 = b.a2 = 0; return; }
        const double A = std::pow (10.0, db / 40.0), w = 2.0 * kPi * hz / sr, al = std::sin (w) / (2.0 * q), a0 = 1.0 + al / A;
        b.b0 = (1.0 + al * A) / a0; b.b1 = -2.0 * std::cos (w) / a0; b.b2 = (1.0 - al * A) / a0; b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al / A) / a0;
    }

    namespace
    {
        // RBJ band-pass, 0 dB at the centre
        template <typename B> void bandPass (B& b, double sr, double hz, double q)
        {
            const double w = 2.0 * kPi * std::min (hz, 0.45 * sr) / sr, al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
            b.b0 = al / a0; b.b1 = 0.0; b.b2 = -al / a0; b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al) / a0;
        }
    }

    void VoiceResonances::design()
    {
        for (int i = 0; i < kMax; ++i)
        {
            const auto& c = cut[(size_t) i];
            if (dynamic)
            {
                if (i < num) { bandPass (dn[(size_t) i], sr, c.hz, c.q); bandPass (dw[(size_t) i], sr, c.hz, 0.7); }
                bellCoefs (bq[(size_t) i], c.hz, i < num ? gNow[(size_t) i] : 0.0, c.q);
            }
            else bellCoefs (bq[(size_t) i], c.hz, i < num ? c.db * amount / 100.0 : 0.0, c.q);
        }
    }

    void VoiceResonances::learnNormals (const float* x, int n, double rate)
    {
        const int w = std::max (1, (int) (0.010 * rate));
        for (int i = 0; i < num; ++i)
        {
            Bq a, b;
            bandPass (a, rate, cut[(size_t) i].hz, cut[(size_t) i].q); bandPass (b, rate, cut[(size_t) i].hz, 0.7);
            std::vector<double> r, e; double sa = 0, sb = 0; int k = 0;
            for (int j = 0; j < n; ++j)
            {
                const double ya = a.run (x[j], 0), yb = b.run (x[j], 0); sa += ya * ya; sb += yb * yb;
                if (++k == w) { r.push_back (10.0 * std::log10 ((sa + 1e-20) / (sb + 1e-20))); e.push_back (sb); sa = sb = 0; k = 0; }
            }
            if (e.empty()) continue;
            const double top = *std::max_element (e.begin(), e.end());
            std::vector<double> act; for (size_t j = 0; j < r.size(); ++j) if (e[j] > top * 1e-4) act.push_back (r[j]);
            if (act.size() < 10) continue;
            std::nth_element (act.begin(), act.begin() + (long) act.size() / 2, act.end());
            cut[(size_t) i].normDb = act[act.size() / 2];
        }
    }

    void VoiceResonances::process (float* const* ch, int nc, int n)
    {
        if (num == 0) return;
        nc = std::min (nc, 2);
        if (dynamic)
        {
            const double att = 1.0 - std::exp (-1.0 / (0.002 * sr)), rel = 1.0 - std::exp (-1.0 / (0.060 * sr));
            const double gA = 1.0 - std::exp (-16.0 / (0.002 * sr)), gR = 1.0 - std::exp (-16.0 / (0.080 * sr));
            const double k = std::clamp (amount, 0.0, 150.0) / 100.0;
            for (int i = 0; i < n; ++i)
            {
                double m = 0; for (int c = 0; c < nc; ++c) m += ch[c][i]; m /= nc;
                for (int b = 0; b < num; ++b)
                {
                    const double a = dn[(size_t) b].run (m, 0), w = dw[(size_t) b].run (m, 0);
                    en[(size_t) b] += (a * a - en[(size_t) b]) * (a * a > en[(size_t) b] ? att : rel);
                    ew[(size_t) b] += (w * w - ew[(size_t) b]) * (w * w > ew[(size_t) b] ? att : rel);
                }
                if (++tick >= 16)
                {
                    tick = 0;
                    for (int b = 0; b < num; ++b)
                    {
                        const auto& c = cut[(size_t) b];
                        const double over = ew[(size_t) b] > 1e-12 ? 10.0 * std::log10 ((en[(size_t) b] + 1e-20) / ew[(size_t) b]) - c.normDb - 1.0 : 0.0;
                        const double target = -std::clamp (over, 0.0, 2.0 * std::abs (c.db) * k);
                        auto& g = gNow[(size_t) b]; g += (target - g) * (target < g ? gA : gR);
                        bellCoefs (bq[(size_t) b], c.hz, g, c.q);      // the filter state is kept
                    }
                }
                for (int c = 0; c < nc; ++c) { double v = ch[c][i]; for (int b = 0; b < num; ++b) v = bq[(size_t) b].run (v, c); ch[c][i] = (float) v; }
            }
            return;
        }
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
        const double fc = std::clamp (splitHz, 1000.0, 0.4 * sr), q = 0.7071067811865476;
        Bq h, l;
        highPass (sr, fc, q, h.b0, h.b1, h.b2, h.a1, h.a2);
        const double K = std::tan (kPi * fc / sr), a0 = 1.0 + K / q + K * K;
        l.b0 = K * K / a0; l.b1 = 2.0 * K * K / a0; l.b2 = K * K / a0; l.a1 = 2.0 * (K * K - 1.0) / a0; l.a2 = (1.0 - K / q + K * K) / a0;
        auto put = [] (Bq& d, const Bq& c) { d.b0 = c.b0; d.b1 = c.b1; d.b2 = c.b2; d.a1 = c.a1; d.a2 = c.a2; };   // the state kept
        put (hp1, h); put (hp2, h); put (lp1, l); put (lp2, l); put (det1, h); put (det2, h);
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
            for (int c = 0; c < nc; ++c) ch[c][i] = (float) (wide ? (lo[c] + hi[c]) * g : lo[c] + hi[c] * g);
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
        for (int i = 0; i < kBands; ++i) w[(size_t) i] = want[(size_t) i] * k;
        if (smooth < 100.0)   // gentler: each band pulled towards the mean of itself and its neighbours (up to 60 % at 0)
        {
            const double a = (100.0 - std::clamp (smooth, 0.0, 100.0)) / 100.0 * 0.6; const auto w0 = w;
            for (int i = 0; i < kBands; ++i)
            {
                double s = w0[(size_t) i]; int c = 1;
                if (i > 0) { s += w0[(size_t) i - 1]; ++c; }
                if (i < kBands - 1) { s += w0[(size_t) i + 1]; ++c; }
                w[(size_t) i] = (1.0 - a) * w0[(size_t) i] + a * s / c;
            }
        }
        for (int i = 0; i < kBands; ++i) gain[(size_t) i] = w[(size_t) i];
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

    // ------------------------------------------------------------------ spectral
    void VoiceSpectralTame::prepare (double sampleRate)
    {
        sr = sampleRate;
        N = sr > 70000.0 ? 2048 : 1024; H = N / 4;
        win.resize ((size_t) N);
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));
        for (int c = 0; c < 2; ++c) { in[(size_t) c].assign ((size_t) N, 0.0f); out[(size_t) c].assign ((size_t) N, 0.0f); gNow[(size_t) c].assign ((size_t) N / 2 + 1, 0.0); }
        re.assign ((size_t) N * 2, 0.0); im.assign ((size_t) N * 2, 0.0);
        mag.assign ((size_t) N / 2 + 1, 0.0); pk = avg = gain = gs = psm = mag;
        plan(); reset();
    }

    void VoiceSpectralTame::plan()
    {
        const int K = N / 2;
        pkLo.assign ((size_t) K + 1, 0); pkHi = pkLo; avLo = pkLo; avHi = pkLo;
        const double df = sr / N;
        for (int k = 0; k <= K; ++k)
        {
            const double f = std::max (df, k * df);
            const double pw = std::max (f * (std::pow (2.0, 1.0 / 12.0) - 1.0), 120.0);
            pkLo[(size_t) k] = std::clamp ((int) std::floor ((f - pw) / df), 0, K); pkHi[(size_t) k] = std::clamp ((int) std::ceil ((f + pw) / df), 0, K);
            avLo[(size_t) k] = std::clamp ((int) std::floor (f * std::pow (2.0, -widthOct / 2) / df), 0, K);
            avHi[(size_t) k] = std::clamp ((int) std::ceil (f * std::pow (2.0, widthOct / 2) / df), 0, K);
        }
        k0 = std::clamp ((int) (300.0 / df), 1, K); k1 = std::clamp ((int) (std::min (18000.0, 0.45 * sr) / df), k0, K);
    }

    void VoiceSpectralTame::reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            std::fill (in[(size_t) c].begin(), in[(size_t) c].end(), 0.0f); std::fill (out[(size_t) c].begin(), out[(size_t) c].end(), 0.0f);
            std::fill (gNow[(size_t) c].begin(), gNow[(size_t) c].end(), 0.0);
        }
        std::fill (psm.begin(), psm.end(), 0.0);
        pos = 0; lastMax = 0;
    }

    namespace
    {
        // in-place complex FFT on separate arrays (n a power of two); inverse = conj trick by the caller
        void fftRI (double* re, double* im, int n)
        {
            for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); } }
            for (int len = 2; len <= n; len <<= 1)
            {
                const double ang = -2.0 * kPi / len, wr = std::cos (ang), wi = std::sin (ang);
                for (int i = 0; i < n; i += len)
                {
                    double cr = 1, ci = 0;
                    for (int k = 0; k < len / 2; ++k)
                    {
                        const int a = i + k, b = a + len / 2;
                        const double tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                        re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                        const double nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
                    }
                }
            }
        }
    }

    void VoiceSpectralTame::frame (int nc)
    {
        const int K = N / 2;
        // both channels' spectra (channel c in re/im + c*N), the detection on their summed power
        for (int c = 0; c < nc; ++c)
        {
            double* r = re.data() + c * N; double* m = im.data() + c * N;
            const auto& b = in[(size_t) c];
            for (int i = 0; i < N; ++i) { r[i] = b[(size_t) ((pos + i) % N)] * win[(size_t) i]; m[i] = 0.0; }
            fftRI (r, m, N);
        }
        double tot = 0;
        // the detection power per bin, smoothed over ~20 ms (one frame of noise is not a resonance)
        const double sm = 1.0 - std::exp (-(double) H / (0.020 * sr));
        for (int k = 0; k <= K; ++k)
        {
            double p = 0; for (int c = 0; c < nc; ++c) { const double a = re[(size_t) (c * N + k)], b = im[(size_t) (c * N + k)]; p += a * a + b * b; }
            tot += p; p /= nc;
            auto& q = psm[(size_t) k]; q += (p - q) * (p > q ? std::min (1.0, 3.0 * sm) : sm);
            mag[(size_t) k] = 10.0 * std::log10 (q + 1e-20);
        }
        const bool quiet = 10.0 * std::log10 (tot / nc / (N * N * 0.375) + 1e-20) < -70.0;
        // the peak envelope (rides the harmonics) and its wide average
        for (int k = 0; k <= K; ++k) { double m = -400; for (int j = pkLo[(size_t) k]; j <= pkHi[(size_t) k]; ++j) m = std::max (m, mag[(size_t) j]); pk[(size_t) k] = m; }
        double run = 0;                                              // prefix sums of pk
        for (int k = 0; k <= K; ++k) { run += pk[(size_t) k]; avg[(size_t) k] = run; }
        const double k100 = std::clamp (amount, 0.0, 150.0) / 100.0;
        float deepest = 0;
        for (int k = 0; k <= K; ++k)
        {
            const int a = avLo[(size_t) k], b = avHi[(size_t) k];
            const double mean = (avg[(size_t) b] - (a > 0 ? avg[(size_t) a - 1] : 0.0)) / (b - a + 1);
            double g = 0;
            if (! quiet && k >= k0 && k <= k1)
            {
                const double hz = k * sr / N, hb = hz >= 2000.0 && hz <= 5000.0 ? harshDb : 0.0;   // the harsh band
                const double ex = pk[(size_t) k] - mean - std::max (0.0, selDb - hb);
                if (ex > 0) g = -std::min ((depthDb + hb) * k100, ex);
                // soft edges of the range
                const double edge = std::min (1.0, std::min ((k - k0) / 4.0, (k1 - k) / 4.0));
                g *= std::max (0.0, edge);
            }
            gain[(size_t) k] = g;
        }
        // across frequency: a 5-bin average; in time: fast attack, slow release
        const double aA = 1.0 - std::exp (-(double) H / (0.003 * sr)), aR = 1.0 - std::exp (-(double) H / (std::max (5.0, relMs) * 0.001 * sr));
        for (int k = 0; k <= K; ++k)
        {
            double s = 0; int c = 0; for (int j = std::max (0, k - 2); j <= std::min (K, k + 2); ++j) { s += gain[(size_t) j]; ++c; }
            const double target = s / c;
            for (int ch = 0; ch < nc; ++ch) { auto& g = gNow[(size_t) ch][(size_t) k]; g += (target - g) * (target < g ? aA : aR); }
            deepest = std::max (deepest, (float) -gNow[0][(size_t) k]);
        }
        lastMax = deepest;
        {   // the display: the deepest cut in each log band
            const double df = sr / N;
            for (int b = 0; b < kDisp; ++b)
            {
                const int a = std::clamp ((int) (30.0 * std::pow (20000.0 / 30.0, (double) b / kDisp) / df), 0, K);
                const int e = std::clamp ((int) (30.0 * std::pow (20000.0 / 30.0, (double) (b + 1) / kDisp) / df), a, K);
                double m = 0; for (int k = a; k <= e; ++k) m = std::min (m, gNow[0][(size_t) k]);
                disp[(size_t) b].store ((float) m, std::memory_order_relaxed);
            }
        }
        // apply, back to time, overlap-add (sqrt-Hann both ways, hop N/4: the windows sum to 2)
        for (int c = 0; c < nc; ++c)
        {
            double* r = re.data() + c * N; double* m = im.data() + c * N;
            for (int k = 0; k <= K; ++k)
            {
                const double g = std::pow (10.0, gNow[(size_t) c][(size_t) k] / 20.0);
                r[k] *= g; m[k] *= g;
                if (k > 0 && k < K) { r[N - k] = r[k]; m[N - k] = -m[k]; }
            }
            for (int i = 0; i < N; ++i) m[i] = -m[i];
            fftRI (r, m, N);
            auto& o = out[(size_t) c];
            const double sc = 0.5 / N;
            for (int i = 0; i < N; ++i) o[(size_t) ((pos + i) % N)] += (float) (r[i] * sc * win[(size_t) i]);
        }
    }

    void VoiceSpectralTame::process (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                in[(size_t) c][(size_t) pos] = ch[c][i];
                ch[c][i] = out[(size_t) c][(size_t) pos];
                out[(size_t) c][(size_t) pos] = 0.0f;
            }
            pos = (pos + 1) % N;
            if (pos % H == 0) frame (nc);
        }
    }

    // ------------------------------------------------------------------ mud
    void VoiceMud::prepare (double sampleRate) { sr = sampleRate; design(); reset(); }

    void VoiceMud::design()
    {
        if (mudHz <= 0) return;
        bandPass (dLow, sr, mudHz, 1.2);
        bandPass (dPres, sr, 2000.0, 0.7);
    }

    void VoiceMud::reset()
    {
        for (auto* b : { &dLow, &dPres, &cut }) for (int c = 0; c < 2; ++c) b->z1[c] = b->z2[c] = 0;
        cut.b0 = 1; cut.b1 = cut.b2 = cut.a1 = cut.a2 = 0;
        eLow = ePres = g = 0; tick = 0;
    }

    void VoiceMud::learn (const float* x, int n, double rate)
    {
        mudHz = 0;
        // 43 ms frames: the 1/3-octave levels 150 - 600 Hz and the 1 - 4 kHz level
        const int N = 2048;
        if (n < N * 20) return;
        std::vector<std::complex<double>> b ((size_t) N);
        const double df = rate / N;
        std::vector<double> centres; for (double c = 150.0; c <= 600.0; c *= std::pow (2.0, 1.0 / 6.0)) centres.push_back (c);
        struct F { double tot, ratio; std::vector<double> lv; };
        std::vector<F> fr;
        auto bandP = [&] (double lo, double hi) { double s = 0; for (int k = std::max (1, (int) (lo / df)); k <= std::min (N / 2, (int) (hi / df)); ++k) s += std::norm (b[(size_t) k]); return s; };
        for (int i = 0; i + N <= n; i += N / 2)
        {
            double tot = 0;
            for (int k = 0; k < N; ++k) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * k / N); b[(size_t) k] = { x[i + k] * w, 0.0 }; tot += (double) x[i + k] * x[i + k]; }
            fft (b);
            F f; f.tot = tot;
            const double low = bandP (150.0, 600.0), pres = bandP (1000.0, 4000.0);
            f.ratio = 10.0 * std::log10 ((low + 1e-20) / (pres + 1e-20));
            for (double c : centres) f.lv.push_back (10.0 * std::log10 (bandP (c / std::pow (2.0, 1.0 / 6), c * std::pow (2.0, 1.0 / 6)) + 1e-20));
            fr.push_back (std::move (f));
        }
        double top = 0; for (auto& f : fr) top = std::max (top, f.tot);
        std::vector<const F*> act; for (auto& f : fr) if (f.tot > top * 3e-4) act.push_back (&f);
        if (act.size() < 30) return;
        std::vector<double> r; for (auto* f : act) r.push_back (f->ratio);
        std::sort (r.begin(), r.end());
        normDb = r[r.size() / 2];
        const double p80 = r[(size_t) (r.size() * 0.8)];
        // where the boom sits: the strongest 1/3 octave averaged over the boomiest fifth of the moments
        std::vector<double> s (centres.size(), 0.0); int cnt = 0;
        for (auto* f : act) if (f->ratio >= p80) { for (size_t j = 0; j < centres.size(); ++j) s[j] += std::pow (10.0, f->lv[j] / 10.0); ++cnt; }
        if (cnt == 0) return;
        mudHz = centres[(size_t) (std::max_element (s.begin(), s.end()) - s.begin())];
        // the normal balance, read with the same detectors the band uses (10 ms frames, the voiced ones, the median)
        {
            Bq lo, pr; bandPass (lo, rate, mudHz, 1.2); bandPass (pr, rate, 2000.0, 0.7);
            const int w = std::max (1, (int) (0.010 * rate));
            std::vector<double> rr, ee; double sl = 0, sp = 0, se = 0; int c = 0;
            for (int i = 0; i < n; ++i)
            {
                const double a = lo.run (x[i], 0), p = pr.run (x[i], 0); sl += a * a; sp += p * p; se += (double) x[i] * x[i];
                if (++c == w) { rr.push_back (10.0 * std::log10 ((sl + 1e-20) / (sp + 1e-20))); ee.push_back (se); sl = sp = se = 0; c = 0; }
            }
            const double t2 = *std::max_element (ee.begin(), ee.end());
            std::vector<double> a2; for (size_t i = 0; i < rr.size(); ++i) if (ee[i] > t2 * 3e-4) a2.push_back (rr[i]);
            if (a2.size() < 20) { mudHz = 0; return; }
            std::nth_element (a2.begin(), a2.begin() + (long) a2.size() / 2, a2.end());
            normDb = a2[a2.size() / 2];
        }
        design();
    }

    double VoiceMud::curveDb (double hz) const
    {
        const std::complex<double> z = std::polar (1.0, -2.0 * kPi * std::min (hz, 0.49 * sr) / sr);
        return 20.0 * std::log10 (std::abs ((cut.b0 + cut.b1 * z + cut.b2 * z * z) / (1.0 + cut.a1 * z + cut.a2 * z * z)) + 1e-12);
    }

    void VoiceMud::process (float* const* ch, int nc, int n)
    {
        if (mudHz <= 0) return;
        nc = std::min (nc, 2);
        const double att = 1.0 - std::exp (-1.0 / (0.010 * sr)), rel = 1.0 - std::exp (-1.0 / (0.100 * sr));
        const double gA = 1.0 - std::exp (-16.0 / (0.010 * sr)), gR = 1.0 - std::exp (-16.0 / (0.150 * sr));
        const double k = std::clamp (amount, 0.0, 150.0) / 100.0;
        for (int i = 0; i < n; ++i)
        {
            double m = 0; for (int c = 0; c < nc; ++c) m += ch[c][i]; m /= nc;
            const double a = dLow.run (m, 0), p = dPres.run (m, 0);
            eLow += (a * a - eLow) * (a * a > eLow ? att : rel);
            ePres += (p * p - ePres) * (p * p > ePres ? att : rel);
            if (++tick >= 16)
            {
                tick = 0;
                // over the voice's own normal balance (read with these detectors), 2 dB of slack before it acts
                const double over = ePres > 1e-14 ? 10.0 * std::log10 ((eLow + 1e-20) / ePres) - normDb - 1.0 : 0.0;
                const double target = -std::clamp (1.5 * over, 0.0, 8.0 * k);
                g += (target - g) * (target < g ? gA : gR);
                const double A = std::pow (10.0, g / 40.0), w = 2.0 * kPi * std::min (mudHz, 0.45 * sr) / sr, al = std::sin (w) / (2.0 * 1.2), a0 = 1.0 + al / A;
                cut.b0 = (1.0 + al * A) / a0; cut.b1 = -2.0 * std::cos (w) / a0; cut.b2 = (1.0 - al * A) / a0; cut.a1 = -2.0 * std::cos (w) / a0; cut.a2 = (1.0 - al / A) / a0;
            }
            for (int c = 0; c < nc; ++c) ch[c][i] = (float) cut.run (ch[c][i], c);
        }
    }
}
