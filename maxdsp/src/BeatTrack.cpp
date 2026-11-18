#include "maxdsp/BeatTrack.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace maxdsp::beat
{
    namespace
    {
        void fft (std::vector<std::complex<float>>& a)
        {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i)
            {
                size_t bit = n >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap (a[i], a[j]);
            }
            for (size_t len = 2; len <= n; len <<= 1)
            {
                const double ang = -6.283185307179586 / (double) len;
                const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
                for (size_t i = 0; i < n; i += len)
                {
                    std::complex<float> w (1.0f, 0.0f);
                    for (size_t k = 0; k < len / 2; ++k)
                    {
                        auto u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v; a[i + k + len / 2] = u - v;
                        w *= wl;
                    }
                }
            }
        }
    }

    Envelope onsetEnvelope (const float* x, size_t n, double sr)
    {
        Envelope e;
        const size_t N = sr > 60000 ? 4096 : 2048, hop = N / 4;
        e.fps = sr / (double) hop;
        e.offset = 0.5 * (double) N / sr;
        if (n < N) return e;
        const size_t bins = std::min (N / 2, (size_t) (8000.0 / sr * (double) N));
        std::vector<float> win (N), prev (bins, 0.0f), mag (bins);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * (float) std::cos (6.283185307179586 * (double) i / (double) N);
        std::vector<std::complex<float>> buf (N);
        std::vector<float> raw;
        for (size_t s = 0; s + N <= n; s += hop)
        {
            for (size_t i = 0; i < N; ++i) buf[i] = { x[s + i] * win[i], 0.0f };
            fft (buf);
            float flux = 0;
            // the low end (kick, bass: up to ~200 Hz) counts 4 times: the beat lives there; hats and offbeat chords
            // pulled the beats onto the offbeats before (a 105 BPM test loop: the beats landed 0.22 s after the kicks)
            const size_t lowBins = (size_t) (200.0 / sr * (double) N) + 1;
            for (size_t k = 1; k < bins; ++k)
            {
                mag[k] = std::log1p (100.0f * std::abs (buf[k]));
                flux += std::max (0.0f, mag[k] - prev[k]) * (k <= lowBins ? 4.0f : 1.0f);
            }
            prev = mag;
            raw.push_back (flux);
        }
        if (! raw.empty()) raw[0] = 0;
        // take the slow level out (a running mean over ~0.5 s), keep what rises, unit spread
        const int half = std::max (1, (int) std::lround (0.25 * e.fps));
        e.v.assign (raw.size(), 0.0f);
        std::vector<double> cum (raw.size() + 1, 0.0);
        for (size_t i = 0; i < raw.size(); ++i) cum[i + 1] = cum[i] + raw[i];
        for (size_t i = 0; i < raw.size(); ++i)
        {
            const size_t a = (size_t) std::max (0, (int) i - half), b = std::min (raw.size(), i + (size_t) half + 1);
            const double mean = (cum[b] - cum[a]) / (double) (b - a);
            e.v[i] = (float) std::max (0.0, raw[i] - mean);
        }
        double sq = 0; for (auto v : e.v) sq += (double) v * v;
        const double sd = std::sqrt (sq / std::max<size_t> (1, e.v.size()));
        if (sd > 0) for (auto& v : e.v) v = (float) (v / sd);
        return e;
    }

    double beatPeriod (const Envelope& e, double minSec, double maxSec, double preferSec)
    {
        const auto& v = e.v;
        if (v.size() < 16 || e.fps <= 0) return preferSec > 0 ? preferSec : 0.5;
        const int lo = std::max (2, (int) std::floor (minSec * e.fps)), hi = std::min ((int) v.size() / 2, (int) std::ceil (maxSec * e.fps));
        std::vector<double> ac ((size_t) hi + 2, 0.0);
        for (int lag = lo - 1; lag <= hi + 1 && lag < (int) v.size(); ++lag)
        {
            double s = 0;
            for (size_t i = (size_t) lag; i < v.size(); ++i) s += (double) v[i] * v[i - (size_t) lag];
            ac[(size_t) lag] = s / (double) (v.size() - (size_t) lag);
        }
        int best = lo; double bestScore = -1e30;
        for (int lag = lo; lag <= hi; ++lag)
        {
            double w = 1.0;
            {
                // no expected tempo given: 120 BPM, as the method's authors use (a weak pull)
                const double oct = std::log2 ((double) lag / e.fps / (preferSec > 0 ? preferSec : 0.5));
                w = std::exp (-0.5 * oct * oct / (0.6 * 0.6));     // a log-Gaussian around the expected beat
            }
            // a period also scores its own multiple (the bar) a little: the true beat beats its half and its double
            double sc = ac[(size_t) lag];
            if (2 * lag < (int) ac.size()) sc += 0.5 * ac[(size_t) (2 * lag)];
            sc *= w;
            if (sc > bestScore) { bestScore = sc; best = lag; }
        }
        double lag = best;
        if (best > lo && best < hi)
        {
            const double a = ac[(size_t) best - 1], b = ac[(size_t) best], c = ac[(size_t) best + 1], den = a - 2 * b + c;
            if (std::abs (den) > 1e-12) lag += std::clamp (0.5 * (a - c) / den, -1.0, 1.0);
        }
        return lag / e.fps;
    }

    std::vector<double> track (const Envelope& e, double periodSec, double tightness)
    {
        const auto& o = e.v;
        const int n = (int) o.size();
        std::vector<double> out;
        if (n < 4 || periodSec <= 0) return out;
        const double P = periodSec * e.fps;
        std::vector<double> score ((size_t) n);
        std::vector<int> back ((size_t) n, -1);
        for (int t = 0; t < n; ++t)
        {
            double best = 0; int arg = -1;
            const int a = t - (int) std::lround (2.0 * P), b = t - (int) std::lround (0.5 * P);
            for (int tau = std::max (0, a); tau <= b; ++tau)
            {
                const double r = std::log ((double) (t - tau) / P);
                const double c = score[(size_t) tau] - tightness * r * r;
                if (arg < 0 || c > best) { best = c; arg = tau; }
            }
            score[(size_t) t] = o[(size_t) t] + (arg >= 0 ? std::max (0.0, best) : 0.0);
            back[(size_t) t] = arg >= 0 && best > 0 ? arg : -1;
        }
        // the end: the best-scoring frame in the last period
        int t = n - 1; double bs = -1e30;
        for (int i = std::max (0, n - (int) std::lround (P)); i < n; ++i) if (score[(size_t) i] > bs) { bs = score[(size_t) i]; t = i; }
        while (t >= 0) { out.push_back (e.timeOf (t)); t = back[(size_t) t]; }
        std::reverse (out.begin(), out.end());
        return out;
    }

    double strongestOnset (const Envelope& e, double a, double b, float minStrength)
    {
        const int i0 = std::max (0, (int) std::ceil ((a - e.offset) * e.fps)), i1 = std::min ((int) e.v.size() - 1, (int) std::floor ((b - e.offset) * e.fps));
        int best = -1; float bv = minStrength;
        for (int i = i0; i <= i1; ++i) if (e.v[(size_t) i] > bv) { bv = e.v[(size_t) i]; best = i; }
        return best < 0 ? -1.0 : e.timeOf (best);
    }
}
