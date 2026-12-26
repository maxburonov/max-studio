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

    static Envelope onsetEnvelopeRaw (const float* x, size_t n, double sr)
    {
        Envelope e;
        const size_t N = sr > 60000 ? 4096 : 2048, hop = N / 4;
        e.fps = sr / (double) hop;
        // the time of a frame's onset: measured on isolated kicks, hats and tone bursts (2026-11-19, scratchpad cal.cpp), the
        // flux peaks when the attack is past the window's middle: 74 % in (2048) / 84 % (1024), not 50 % (with 50 % the lines
        // came 7.4 - 8.6 ms early, the DP's beats ~11 ms early)
        e.offset = 0.74 * (double) N / sr;
        if (n < N) return e;
        const size_t bins = std::min (N / 2, (size_t) (8000.0 / sr * (double) N));
        std::vector<float> win (N), prev (bins, 0.0f), mag (bins);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * (float) std::cos (6.283185307179586 * (double) i / (double) N);
        std::vector<std::complex<float>> buf (N);
        // two fluxes: the whole band (up to 8 kHz) and the low end (up to 200 Hz: kick, bass), each brought to the same
        // spread and added - so a kick counts as much as a hat although it has far fewer bins (before: the low end x4 of
        // the same sum; a 105 BPM test loop's beats landed on the offbeats without it, synthetic pure kicks under
        // broadband hats still lost)
        std::vector<float> rawAll, rawLow;
        const size_t lowBins = (size_t) (200.0 / sr * (double) N) + 1;
        for (size_t s = 0; s + N <= n; s += hop)
        {
            for (size_t i = 0; i < N; ++i) buf[i] = { x[s + i] * win[i], 0.0f };
            fft (buf);
            float all = 0, low = 0;
            for (size_t k = 1; k < bins; ++k)
            {
                mag[k] = std::log1p (100.0f * std::abs (buf[k]));
                const float d = std::max (0.0f, mag[k] - prev[k]);
                all += d; if (k <= lowBins) low += d;
            }
            prev = mag;
            rawAll.push_back (rawAll.empty() ? 0.0f : all); rawLow.push_back (rawLow.empty() ? 0.0f : low);
        }
        // take the slow level out (a running mean over ~0.5 s), keep what rises, unit spread
        const int half = std::max (1, (int) std::lround (0.25 * e.fps));
        auto norm = [half] (const std::vector<float>& raw)
        {
            std::vector<float> v (raw.size(), 0.0f);
            std::vector<double> cum (raw.size() + 1, 0.0);
            for (size_t i = 0; i < raw.size(); ++i) cum[i + 1] = cum[i] + raw[i];
            for (size_t i = 0; i < raw.size(); ++i)
            {
                const size_t a = (size_t) std::max (0, (int) i - half), b = std::min (raw.size(), i + (size_t) half + 1);
                v[i] = (float) std::max (0.0, raw[i] - (cum[b] - cum[a]) / (double) (b - a));
            }
            double sq = 0; for (auto a : v) sq += (double) a * a;
            const double sd = std::sqrt (sq / std::max<size_t> (1, v.size()));
            if (sd > 0) for (auto& a : v) a = (float) (a / sd);
            return v;
        };
        const auto A = norm (rawAll), L = norm (rawLow);
        e.v.resize (A.size());
        for (size_t i = 0; i < A.size(); ++i) e.v[i] = 0.5f * (A[i] + L[i]);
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
        return best < 0 ? -1.0 : std::max (0.0, e.timeOf (best));       // (2026-12-26, c8-2) a hit on sample 0 is found a little before it
    }
}

namespace maxdsp::beat
{
    static Envelope fineEnvelopeRaw (const float* x, size_t n, double sr, double maxHz)
    {
        Envelope e;
        const size_t N = sr > 60000 ? 2048 : 1024, hop = N / 8;
        e.fps = sr / (double) hop;
        // the time of a frame's onset: measured on isolated kicks, hats and tone bursts (2026-11-19, scratchpad cal.cpp), the
        // flux peaks when the attack is past the window's middle: 74 % in (2048) / 84 % (1024), not 50 % (with 50 % the lines
        // came 7.4 - 8.6 ms early, the DP's beats ~11 ms early)
        e.offset = 0.84 * (double) N / sr;
        if (n < N) return e;
        const size_t bins = std::max<size_t> (2, std::min (N / 2, (size_t) (maxHz / sr * (double) N) + 1));
        std::vector<float> win (N), prev (bins, 0.0f), mag (bins);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * (float) std::cos (6.283185307179586 * (double) i / (double) N);
        std::vector<std::complex<float>> buf (N);
        std::vector<float> raw;
        for (size_t s = 0; s + N <= n; s += hop)
        {
            for (size_t i = 0; i < N; ++i) buf[i] = { x[s + i] * win[i], 0.0f };
            fft (buf);
            float flux = 0;
            for (size_t k = 1; k < bins; ++k) { mag[k] = std::log1p (100.0f * std::abs (buf[k])); flux += std::max (0.0f, mag[k] - prev[k]); }
            prev = mag;
            raw.push_back (raw.empty() ? 0.0f : flux);
        }
        const int half = std::max (1, (int) std::lround (0.15 * e.fps));
        std::vector<double> cum (raw.size() + 1, 0.0);
        for (size_t i = 0; i < raw.size(); ++i) cum[i + 1] = cum[i] + raw[i];
        e.v.assign (raw.size(), 0.0f);
        for (size_t i = 0; i < raw.size(); ++i)
        {
            const size_t a = (size_t) std::max (0, (int) i - half), b = std::min (raw.size(), i + (size_t) half + 1);
            e.v[i] = (float) std::max (0.0, raw[i] - (cum[b] - cum[a]) / (double) (b - a));
        }
        return e;
    }

    float percentile (const Envelope& e, double q)
    {
        if (e.v.empty()) return 0;
        auto c = e.v;
        auto at = [&c] (double p) { const size_t k = std::min (c.size() - 1, (size_t) (std::clamp (p, 0.0, 1.0) * (double) (c.size() - 1)));
                                    std::nth_element (c.begin(), c.begin() + (long) k, c.end()); return c[k]; };
        const float v = at (q);
        // a sparse recording (hits with silence between): most frames are 0 and so would be the percentile - then a hit
        // is anything over 5 % of the loud ones (the 99.5th percentile)
        return std::max (v, 0.05f * at (0.995));
    }

    double foldPeriod (const Envelope& e, double approx, int group, double range, double* sharpOut)
    {
        if (e.v.empty() || approx <= 0) return approx;
        constexpr int nb = 192;
        double best = approx, bestS = -1;
        std::vector<double> h (nb);
        // steps of 0.01 % of the period: over 1 minute at 105 BPM that is ~6 ms of drift at the end
        const int steps = (int) std::ceil (range / 0.0001);
        for (int s = -steps; s <= steps; ++s)
        {
            const double P = approx * (1.0 + 0.0001 * s), B = P * group;
            std::fill (h.begin(), h.end(), 0.0);
            double sum = 0;
            for (size_t i = 0; i < e.v.size(); ++i)
            {
                if (e.v[i] <= 0) continue;
                const double t = e.timeOf ((double) i);
                const double ph = t / B - std::floor (t / B);
                h[(size_t) std::min (nb - 1, (int) (ph * nb))] += e.v[i]; sum += e.v[i];
            }
            if (sum <= 0) continue;
            const double mean = sum / nb; double sq = 0;
            for (auto v : h) sq += (v / mean) * (v / mean);
            const double sharp = sq / nb;
            if (sharp > bestS) { bestS = sharp; best = P; }
        }
        if (sharpOut != nullptr) *sharpOut = bestS;
        return best;
    }

    std::vector<double> snap (const Envelope& e, const std::vector<double>& times, double w, float minStrength, int* snappedOut)
    {
        std::vector<double> out; out.reserve (times.size());
        int n = 0;
        for (auto t : times)
        {
            const double s = strongestOnset (e, t - w, t + w, minStrength);
            if (s >= 0) { out.push_back (s); ++n; } else out.push_back (t);
        }
        if (snappedOut != nullptr) *snappedOut = n;
        return out;
    }

    Beats placeBeats (const float* x, size_t n, double sr, double prefer)
    {
        Beats r;
        auto env = onsetEnvelope (x, n, sr);
        if (env.v.size() < 32) return r;
        const double P0 = beatPeriod (env, 60.0 / 200.0, 60.0 / 50.0, prefer);
        auto dp = track (env, P0, 1500.0);
        for (auto& t : dp) t = std::max (0.0, t);
        if (dp.size() < 4) { r.beats = dp; r.backbone = dp; r.periodSec = P0; return r; }
        // the straight line through the DP beats (least squares on the beat number)
        const double m = (double) dp.size();
        double sk = 0, st = 0, skk = 0, skt = 0;
        for (size_t k = 0; k < dp.size(); ++k) { sk += (double) k; st += dp[k]; skk += (double) k * (double) k; skt += (double) k * dp[k]; }
        const double per = (m * skt - sk * st) / (m * skk - sk * sk), off = (st - per * sk) / m;
        double worst = 0;
        for (size_t k = 0; k < dp.size(); ++k) worst = std::max (worst, std::abs (dp[k] - (off + per * (double) k)));
        auto fine = fineEnvelope (x, n, sr);
        r.steady = per > 0 && worst < 0.08 * per;
        if (r.steady)
        {
            const double P = foldPeriod (fine, per, 4, 0.03);
            // the phase: the DP beats' mean phase on that period (a circular mean: the beats sit either side)
            double cs = 0, sn = 0;
            for (auto b : dp) { const double a = 6.283185307179586 * b / P; cs += std::cos (a); sn += std::sin (a); }
            double ph = std::atan2 (sn, cs) / 6.283185307179586 * P; if (ph < 0) ph += P;
            const double dur = (double) n / sr;
            // from the first DP beat's place (no lines in the silence before the playing starts)
            double t = ph + P * std::floor ((dp.front() - ph) / P + 0.5);
            while (t < 0) t += P;
            for (; t < dur; t += P) r.backbone.push_back (t);
            r.periodSec = P;
        }
        else { r.backbone = dp; r.periodSec = per; }
        // a hit: over the 85th percentile of the envelope, within +-40 ms (or 14 % of a beat) of its line
        // (user 2026-11-19 02:37 "sezgirligini ozgina oshir": was the 90th percentile and +-35 ms / 12 %)
        const float thr = percentile (fine, hitPercentile);
        const double w = std::min (0.040, 0.14 * r.periodSec);
        // the DP can start a beat or two late (its first beats have no history; the user's loop: the first DP beat
        // at 0.604 s, the playing from 0.016 s): go back a beat at a time while a hit is there
        if (! r.backbone.empty())
        {
            const double P = r.steady ? r.periodSec : (r.backbone.size() > 1 ? r.backbone[1] - r.backbone[0] : r.periodSec);
            for (int guard = 0; guard < 64; ++guard)
            {
                const double t = r.backbone.front() - P;
                if (t < -w || strongestOnset (fine, t - w, t + w, thr) < 0) break;
                r.backbone.insert (r.backbone.begin(), std::max (0.0, t));
            }
        }
        r.beats = snap (fine, r.backbone, w, thr, &r.snapped);
        std::vector<double> sh;
        for (size_t i = 0; i < r.beats.size(); ++i) if (r.beats[i] != r.backbone[i]) sh.push_back (std::abs (r.beats[i] - r.backbone[i]) * 1000.0);
        if (! sh.empty()) { std::nth_element (sh.begin(), sh.begin() + (long) (sh.size() / 2), sh.end()); r.medianShiftMs = sh[sh.size() / 2]; }
        return r;
    }

    int lowEndDownbeat (const float* x, size_t n, double sr, const std::vector<double>& beats, int group, std::vector<double>* strengthOut)
    {
        group = std::max (1, group);
        std::vector<double> s ((size_t) group, 0.0);
        auto low = fineEnvelope (x, n, sr, 150.0);
        for (size_t k = 0; k < beats.size(); ++k)
        {
            const int i0 = std::max (0, (int) std::floor ((beats[k] - 0.03 - low.offset) * low.fps));
            const int i1 = std::min ((int) low.v.size() - 1, (int) std::ceil ((beats[k] + 0.03 - low.offset) * low.fps));
            float mx = 0; for (int i = i0; i <= i1; ++i) mx = std::max (mx, low.v[(size_t) i]);
            s[k % (size_t) group] += mx;
        }
        if (strengthOut != nullptr) *strengthOut = s;
        return (int) (std::max_element (s.begin(), s.end()) - s.begin());
    }

    std::vector<double> subdivide (const Envelope& e, const std::vector<double>& beats, int parts, double w, float minStrength)
    {
        std::vector<double> out;
        if (beats.empty()) return out;
        parts = std::max (1, parts);
        for (size_t k = 0; k + 1 < beats.size(); ++k)
        {
            out.push_back (beats[k]);
            const double d = (beats[k + 1] - beats[k]) / parts;
            const double ww = std::min (w, 0.45 * d);      // (a limping 6/8 eighth: ~40 ms off the even split at 105)
            for (int j = 1; j < parts; ++j)
            {
                // the strongest hit near the even split, the nearer ones counting more (strength x (1 - 0.5 (d / window)^2)):
                // a louder sound at the window's edge does not win over the hit right there
                const double t = beats[k] + d * j;
                const int i0 = std::max (0, (int) std::ceil ((t - ww - e.offset) * e.fps)), i1 = std::min ((int) e.v.size() - 1, (int) std::floor ((t + ww - e.offset) * e.fps));
                int best = -1; double bs = 0;
                for (int i = i0; i <= i1; ++i)
                {
                    if (e.v[(size_t) i] <= minStrength) continue;
                    const double dd = (e.timeOf ((double) i) - t) / ww, sc = e.v[(size_t) i] * (1.0 - 0.5 * dd * dd);
                    if (sc > bs) { bs = sc; best = i; }
                }
                out.push_back (best >= 0 ? e.timeOf ((double) best) : t);
            }
        }
        out.push_back (beats.back());
        return out;
    }
}

namespace maxdsp::beat
{
    // a window's worth of silence before the audio: a loop that starts right on its first hit (sample 0) has a frame
    // whose window rises into that hit, so the hit is found (before: no frame could see it - the first beat was lost)
    template <typename F> static Envelope padded (const float* x, size_t n, double sr, size_t N, F&& raw)
    {
        std::vector<float> p (N + n, 0.0f);
        std::copy (x, x + n, p.begin() + (long) N);
        auto e = raw (p.data(), p.size());
        e.offset -= (double) N / sr;
        return e;
    }
    Envelope onsetEnvelope (const float* x, size_t n, double sr)
    {
        const size_t N = sr > 60000 ? 4096 : 2048;
        return padded (x, n, sr, N, [sr] (const float* p, size_t m) { return onsetEnvelopeRaw (p, m, sr); });
    }
    Envelope fineEnvelope (const float* x, size_t n, double sr, double maxHz)
    {
        const size_t N = sr > 60000 ? 2048 : 1024;
        return padded (x, n, sr, N, [sr, maxHz] (const float* p, size_t m) { return fineEnvelopeRaw (p, m, sr, maxHz); });
    }
}
