#include "mspitch/analysis/Quality.h"
#include "pocketfft_hdronly.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace mspitch
{
    namespace
    {
        double percentile (std::vector<double> v, double q)
        {
            if (v.empty()) return 0.0;
            std::sort (v.begin(), v.end());
            const double pos = q * (double) (v.size() - 1);
            const size_t i = (size_t) pos;
            return i + 1 < v.size() ? v[i] + (v[i + 1] - v[i]) * (pos - (double) i) : v[i];
        }
        double voicedRmsDb (const Signal& s, const F0Track& t)
        {
            double sum = 0; long n = 0;
            const long hop = (long) std::lround (t.hopSeconds * s.sampleRate);
            for (size_t f = 0; f < t.frames.size(); ++f)
            {
                if (! t.frames[f].voiced) continue;
                const long c = (long) std::lround (t.frames[f].time * s.sampleRate);
                for (long i = std::max (0L, c - hop / 2); i < std::min ((long) s.samples.size(), c + hop / 2); ++i) { sum += (double) s.samples[(size_t) i] * s.samples[(size_t) i]; ++n; }
            }
            return n > 0 ? 10.0 * std::log10 (sum / (double) n + 1e-20) : -200.0;
        }
    }

    std::vector<double> averageEnvelopeDb (const Signal& s, const F0Track& track, int fftSize, double lifterSeconds)
    {
        const size_t N = (size_t) fftSize, bins = N / 2 + 1;
        std::vector<double> power (bins, 0.0), frame (N), win (N);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * (double) i / (double) N);
        std::vector<std::complex<double>> spec (bins);
        const pocketfft::shape_t shape { N };
        const pocketfft::stride_t sr { sizeof (double) }, sc { sizeof (std::complex<double>) };
        int count = 0;
        for (size_t f = 0; f < track.frames.size(); f += 4)                  // every 20 ms
        {
            if (! track.frames[f].voiced) continue;
            const long c = (long) std::lround (track.frames[f].time * s.sampleRate), start = c - (long) N / 2;
            if (start < 0 || start + (long) N > (long) s.samples.size()) continue;
            for (size_t i = 0; i < N; ++i) frame[i] = s.samples[(size_t) start + i] * win[i];
            pocketfft::r2c (shape, sr, sc, 0, pocketfft::FORWARD, frame.data(), spec.data(), 1.0);
            for (size_t b = 0; b < bins; ++b) power[b] += std::norm (spec[b]);
            ++count;
        }
        std::vector<double> db (bins, -200.0);
        if (count == 0) return db;
        // cepstral smoothing of the average log spectrum: keep the quefrencies below lifterSeconds
        std::vector<double> logp (bins);
        for (size_t b = 0; b < bins; ++b) logp[b] = std::log (power[b] / count + 1e-20);
        std::vector<std::complex<double>> lc (bins);
        for (size_t b = 0; b < bins; ++b) lc[b] = logp[b];
        std::vector<double> cep (N);
        pocketfft::c2r (shape, sc, sr, 0, pocketfft::BACKWARD, lc.data(), cep.data(), 1.0 / (double) N);
        const size_t keep = std::max<size_t> (2, (size_t) std::lround (lifterSeconds * s.sampleRate));
        for (size_t q = keep; q + keep <= N; ++q) cep[q] = 0.0;
        pocketfft::r2c (shape, sr, sc, 0, pocketfft::FORWARD, cep.data(), lc.data(), 1.0);
        for (size_t b = 0; b < bins; ++b) db[b] = lc[b].real() * 20.0 / std::log (10.0) * 0.5;   // ln power -> dB
        return db;
    }

    double envelopeDistanceDb (const std::vector<double>& a, const std::vector<double>& b, double sampleRate, int fftSize, double loHz, double hiHz)
    {
        const size_t b0 = (size_t) std::ceil (loHz * fftSize / sampleRate), b1 = std::min (a.size() - 1, (size_t) std::floor (hiHz * fftSize / sampleRate));
        if (a.size() != b.size() || b1 <= b0) return 0.0;
        double mean = 0;
        for (size_t i = b0; i <= b1; ++i) mean += a[i] - b[i];
        mean /= (double) (b1 - b0 + 1);
        double ss = 0;
        for (size_t i = b0; i <= b1; ++i) { const double d = a[i] - b[i] - mean; ss += d * d; }
        return std::sqrt (ss / (double) (b1 - b0 + 1));
    }

    double harmonicEnvelopeErrorDb (const Signal& s, const F0Track& track, const std::function<double (double)>& envelopeDb, double hiHz, int maxHarmonic)
    {
        const size_t N = 4096, bins = N / 2 + 1;
        std::vector<double> frame (N), win (N);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * (double) i / (double) N);
        std::vector<std::complex<double>> spec (bins);
        const pocketfft::shape_t shape { N };
        const pocketfft::stride_t sr { sizeof (double) }, sc { sizeof (std::complex<double>) };
        double ss = 0; long count = 0;
        for (size_t f = 6; f + 6 < track.frames.size(); f += 4)
        {
            bool steady = true;
            for (size_t g = f - 6; g <= f + 6; ++g) steady = steady && track.frames[g].voiced && std::abs (track.frames[g].cents - track.frames[f].cents) < 15.0;
            if (! steady) continue;
            const long c = (long) std::lround (track.frames[f].time * s.sampleRate), start = c - (long) N / 2;
            if (start < 0 || start + (long) N > (long) s.samples.size()) continue;
            for (size_t i = 0; i < N; ++i) frame[i] = s.samples[(size_t) start + i] * win[i];
            pocketfft::r2c (shape, sr, sc, 0, pocketfft::FORWARD, frame.data(), spec.data(), 1.0);
            const double f0 = track.frames[f].hz;
            std::vector<double> d;
            for (int h = 1; h * f0 <= hiHz && h <= maxHarmonic; ++h)
            {
                const double b = h * f0 * (double) N / s.sampleRate;
                double peak = 0;
                for (long k = (long) std::floor (b) - 2; k <= (long) std::ceil (b) + 2; ++k)
                    if (k > 0 && k < (long) bins) peak = std::max (peak, std::abs (spec[(size_t) k]));
                d.push_back (20.0 * std::log10 (peak + 1e-12) - envelopeDb (h * f0));
            }
            if (d.size() < 3) continue;
            double mean = 0; for (double x : d) mean += x; mean /= (double) d.size();
            for (double x : d) { ss += (x - mean) * (x - mean); ++count; }
        }
        return count > 0 ? std::sqrt (ss / (double) count) : 0.0;
    }

    double meanHnrDb (const Signal& s, const F0Track& t)
    {
        const long W = (long) std::lround (0.04 * s.sampleRate);
        double sum = 0; int n = 0;
        for (size_t f = 8; f + 8 < t.frames.size(); f += 2)
        {
            bool steady = true;
            for (size_t g = f - 8; g <= f + 8; ++g) steady = steady && t.frames[g].voiced;
            if (! steady) continue;
            const long T = (long) std::lround (s.sampleRate / t.frames[f].hz);
            const long a = (long) std::lround (t.frames[f].time * s.sampleRate) - W / 2;
            if (a < 0 || T < 4 || a + W + T + 4 >= (long) s.samples.size()) continue;
            // the best lag within +-2 samples of one period (the F0 is rounded); the peak then refined between
            // samples (a parabola through the best lag and its neighbours) - with whole-sample lags only, a period that
            // is not a whole number of samples counted as noise, more so the brighter the voice
            double rs[7] {};
            int bi = 1;
            for (long L = T - 3; L <= T + 3; ++L)
            {
                double xy = 0, xx = 0, yy = 0;
                for (long i = 0; i < W; ++i) { const double x = s.samples[(size_t) (a + i)], y = s.samples[(size_t) (a + i + L)]; xy += x * y; xx += x * x; yy += y * y; }
                rs[L - (T - 3)] = xy / std::sqrt (xx * yy + 1e-30);
            }
            for (int j = 1; j <= 5; ++j) if (rs[j] > rs[bi]) bi = j;
            double best = rs[bi];
            {
                const double y0 = rs[bi - 1], y1 = rs[bi], y2 = rs[bi + 1], den = y0 - 2.0 * y1 + y2;
                if (den < 0.0) { const double d = 0.5 * (y0 - y2) / den; best = y1 - 0.25 * (y0 - y2) * d; }
            }
            const double r = std::clamp (best, 1e-4, 0.9999);
            sum += std::min (40.0, 10.0 * std::log10 (r / (1.0 - r))); ++n;
        }
        return n > 0 ? sum / n : 0.0;
    }

    ShiftQuality measureShift (const Signal& in, const F0Track& t, const Signal& render, const std::vector<double>& shift, const PYinParams& params)
    {
        ShiftQuality q;
        const auto rt = PYin (params).analyse (render);
        std::vector<double> err;
        int inV = 0, kept = 0;
        const size_t n = std::min (t.frames.size(), rt.frames.size());
        auto steady = [&] (const F0Track& tr, size_t f)
        {
            for (long d = -6; d <= 6; ++d)
            {
                const long g = (long) f + d;
                if (g < 0 || g >= (long) tr.frames.size() || ! tr.frames[(size_t) g].voiced) return false;
            }
            return true;
        };
        for (size_t f = 0; f < n; ++f)
        {
            if (! t.frames[f].voiced) continue;
            ++inV;
            if (rt.frames[f].voiced) ++kept;
            if (! steady (t, f) || ! steady (rt, f)) continue;
            const double want = t.frames[f].cents + (f < shift.size() ? shift[f] : 0.0);
            err.push_back (std::abs (rt.frames[f].cents - want));
        }
        q.frames = (int) err.size();
        q.medianCents = percentile (err, 0.5);
        q.p95Cents = percentile (err, 0.95);
        q.voicedKept = inV > 0 ? (double) kept / inV : 0.0;
        q.levelDb = voicedRmsDb (render, rt) - voicedRmsDb (in, t);
        q.envelopeDb = envelopeDistanceDb (averageEnvelopeDb (render, rt), averageEnvelopeDb (in, t), in.sampleRate);
        return q;
    }
}
