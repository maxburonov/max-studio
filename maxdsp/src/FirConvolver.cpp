#include "maxdsp/FirConvolver.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; }

    void FirConvolver::Fft::init (int size)
    {
        n = size; rev.assign ((size_t) n, 0); tw.resize ((size_t) n / 2);
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0f, (float) (-2.0 * pi * i / n));
    }
    void FirConvolver::Fft::run (std::complex<float>* a, bool inverse) const
    {
        for (int i = 0; i < n; ++i) if (i < rev[(size_t) i]) std::swap (a[i], a[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    std::complex<float> w = tw[(size_t) (j * step)]; if (inverse) w = std::conj (w);
                    const std::complex<float> u = a[i + j], v = a[i + j + half] * w;
                    a[i + j] = u + v; a[i + j + half] = u - v;
                }
        }
        if (inverse) { const float s = 1.0f / (float) n; for (int i = 0; i < n; ++i) a[i] *= s; }
    }

    void FirConvolver::prepare (const std::vector<float>& h, int block)
    {
        B = std::max (16, block); N = 2 * B; bins = N / 2 + 1; fft.init (N);
        P = std::max (1, (int) ((h.size() + (size_t) B - 1) / (size_t) B));
        K.assign ((size_t) P * (size_t) bins, {});
        std::vector<std::complex<float>> tmp ((size_t) N);
        for (int p = 0; p < P; ++p)
        {
            std::fill (tmp.begin(), tmp.end(), std::complex<float> {});
            for (int i = 0; i < B; ++i) { const size_t k = (size_t) (p * B + i); if (k < h.size()) tmp[(size_t) i] = h[k]; }
            fft.run (tmp.data(), false);
            std::copy (tmp.begin(), tmp.begin() + bins, K.begin() + (ptrdiff_t) p * bins);
        }
        for (auto& ch : c)
        {
            ch.fdl.assign ((size_t) P * (size_t) bins, {}); ch.buf.assign ((size_t) N, {});
            ch.in.assign ((size_t) B, 0.0f); ch.last.assign ((size_t) B, 0.0f); ch.out.assign ((size_t) B, 0.0f);
        }
        reset();
    }

    void FirConvolver::reset()
    {
        for (auto& ch : c)
        {
            std::fill (ch.fdl.begin(), ch.fdl.end(), std::complex<float> {});
            std::fill (ch.in.begin(), ch.in.end(), 0.0f); std::fill (ch.last.begin(), ch.last.end(), 0.0f); std::fill (ch.out.begin(), ch.out.end(), 0.0f);
            ch.head = 0; ch.pos = 0;
        }
    }

    void FirConvolver::runBlock (Chan& ch)
    {
        for (int i = 0; i < B; ++i) { ch.buf[(size_t) i] = ch.last[(size_t) i]; ch.buf[(size_t) (B + i)] = ch.in[(size_t) i]; }
        std::copy (ch.in.begin(), ch.in.end(), ch.last.begin());
        fft.run (ch.buf.data(), false);
        std::copy (ch.buf.begin(), ch.buf.begin() + bins, ch.fdl.begin() + (ptrdiff_t) ch.head * bins);
        std::fill (ch.buf.begin(), ch.buf.end(), std::complex<float> {});
        for (int p = 0; p < P; ++p)
        {
            const int slot = ((ch.head - p) % P + P) % P;
            const std::complex<float>* X = ch.fdl.data() + (ptrdiff_t) slot * bins;
            const std::complex<float>* Kp = K.data() + (ptrdiff_t) p * bins;
            for (int k = 0; k < bins; ++k) ch.buf[(size_t) k] += X[k] * Kp[k];
        }
        for (int k = 1; k < N / 2; ++k) ch.buf[(size_t) (N - k)] = std::conj (ch.buf[(size_t) k]);
        fft.run (ch.buf.data(), true);
        for (int i = 0; i < B; ++i) ch.out[(size_t) i] = ch.buf[(size_t) (B + i)].real();
        ch.head = (ch.head + 1) % P;
    }

    float FirConvolver::process (float x, int chIdx)
    {
        Chan& ch = c[chIdx & 1];
        const float y = ch.out[(size_t) ch.pos];
        ch.in[(size_t) ch.pos] = x;
        if (++ch.pos == B) { ch.pos = 0; runBlock (ch); }
        return y;
    }

    std::vector<float> FirConvolver::resample48k (const std::vector<float>& h48, double sr, int peak)
    {
        const double r = sr / 48000.0;
        if (std::abs (r - 1.0) < 1e-9) return h48;
        const double cut = std::min (1.0, r);
        const int n = (int) std::ceil ((double) h48.size() * r);
        std::vector<float> h ((size_t) n, 0.0f);
        const int preOut = (int) std::lround (peak * r);
        for (int i = 0; i < n; ++i)
        {
            const double t = (i - preOut) / r + peak; const int k0 = (int) std::floor (t); double s = 0;
            for (int j = k0 - 15; j <= k0 + 16; ++j)
            {
                if (j < 0 || j >= (int) h48.size()) continue;
                const double x = t - j, wv = 0.42 + 0.5 * std::cos (pi * x / 16.5) + 0.08 * std::cos (2 * pi * x / 16.5);
                const double sn = std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * cut * x) / (pi * cut * x);
                s += h48[(size_t) j] * cut * sn * (std::abs (x) < 16.5 ? wv : 0.0);
            }
            h[(size_t) i] = (float) (s / r);
        }
        return h;
    }
}
