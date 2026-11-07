#include "mspitch/analysis/Sibilants.h"
#include "pocketfft_hdronly.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace mspitch
{
    SibilantTrack detectSibilants (const Signal& s, const F0Track& t, const SibilantParams& p)
    {
        SibilantTrack out;
        const size_t nf = t.frames.size();
        out.score.assign (nf, -100.0f);
        out.sibilant.assign (nf, false);
        if (nf == 0 || s.samples.empty()) return out;
        const double sr = s.sampleRate;
        size_t N = 512; while ((double) N < 0.023 * sr) N *= 2;       // ~ 23 ms window (1024 at 44.1 kHz)
        const size_t bins = N / 2 + 1;
        std::vector<double> win (N), x (N);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * (double) i / (double) N);
        std::vector<std::complex<double>> X (bins);
        const pocketfft::shape_t shape { N };
        const pocketfft::stride_t st { sizeof (double) }, sc { sizeof (std::complex<double>) };
        const double hzPerBin = sr / (double) N;
        const size_t lo0 = (size_t) std::ceil (80.0 / hzPerBin), lo1 = (size_t) (p.splitHz / hzPerBin), hi1 = std::min (bins - 1, (size_t) (std::min (12000.0, sr * 0.45) / hzPerBin));
        if (hi1 <= lo1 + 1 || lo1 <= lo0 + 1) return out;           // (a sample rate too low for the bands)
        std::vector<bool> pass (nf, false);
        std::vector<double> cent (nf, 0.0), lev (nf, -200.0);
        for (size_t f = 0; f < nf; ++f)
        {
            const long c = (long) std::lround (t.frames[f].time * sr), a = c - (long) N / 2;
            double e = 0;
            for (size_t i = 0; i < N; ++i)
            {
                const long k = a + (long) i;
                const double v = k >= 0 && k < (long) s.samples.size() ? s.samples[(size_t) k] : 0.0;
                x[i] = v * win[i]; e += v * v;
            }
            const double rmsDb = 10.0 * std::log10 (e / (double) N + 1e-20);
            pocketfft::r2c (shape, st, sc, 0, pocketfft::FORWARD, x.data(), X.data(), 1.0);
            double el = 0, eh = 0, wc = 0;
            for (size_t b = lo0; b < lo1; ++b) el += std::norm (X[b]);
            for (size_t b = lo1; b <= hi1; ++b) { eh += std::norm (X[b]); wc += std::norm (X[b]) * (double) b * hzPerBin; }
            const double ratioDb = 10.0 * std::log10 ((eh / (double) (hi1 - lo1 + 1) + 1e-20) / (el / (double) (lo1 - lo0) + 1e-20));
            out.score[f] = (float) ratioDb;
            cent[f] = eh > 0 ? wc / eh : 0.0;
            lev[f] = rmsDb;
            pass[f] = ratioDb >= p.minRatioDb && rmsDb >= p.minLevelDb && t.frames[f].voicedProb <= p.maxVoicedProb;
        }
        // segments: bridge short gaps, drop short pieces
        const int bridge = (int) std::lround (p.bridgeSeconds / t.hopSeconds), minLen = std::max (1, (int) std::lround (p.minSeconds / t.hopSeconds));
        for (int f = 0; f < (int) nf; )
        {
            if (! pass[(size_t) f]) { ++f; continue; }
            int g = f, last = f;
            while (g < (int) nf)
            {
                if (pass[(size_t) g]) { last = g; ++g; continue; }
                int k = g; while (k < (int) nf && ! pass[(size_t) k] && k - last <= bridge) ++k;
                if (k < (int) nf && pass[(size_t) k] && k - last <= bridge) { g = k; continue; }
                break;
            }
            if (last - f + 1 >= minLen)
            {
                Sibilant sb;
                sb.firstFrame = f; sb.lastFrame = last;
                sb.start = t.frames[(size_t) f].time - t.hopSeconds * 0.5; sb.end = t.frames[(size_t) last].time + t.hopSeconds * 0.5;
                double cs = 0, ls = 0;
                for (int q = f; q <= last; ++q) { cs += cent[(size_t) q]; ls += std::pow (10.0, lev[(size_t) q] / 10.0); out.sibilant[(size_t) q] = true; }
                sb.centroidHz = cs / (last - f + 1);
                sb.levelDb = 10.0 * std::log10 (ls / (last - f + 1) + 1e-20);
                out.segments.push_back (sb);
            }
            f = last + 1;
        }
        return out;
    }

    SibilantMetrics evaluateSibilants (const SibilantTrack& found, const std::vector<bool>& truth, double hop)
    {
        SibilantMetrics m;
        const size_t n = std::min (found.sibilant.size(), truth.size());
        double tp = 0, fp = 0, fn = 0;
        for (size_t f = 0; f < n; ++f)
        {
            if (found.sibilant[f] && truth[f]) ++tp;
            else if (found.sibilant[f]) ++fp;
            else if (truth[f]) ++fn;
        }
        m.framePrecision = tp + fp > 0 ? tp / (tp + fp) : 1.0;
        m.frameRecall = tp + fn > 0 ? tp / (tp + fn) : 1.0;
        // true segments
        std::vector<std::pair<int, int>> ts;
        for (size_t f = 0; f < n; ++f)
            if (truth[f] && (f == 0 || ! truth[f - 1])) { size_t g = f; while (g + 1 < n && truth[g + 1]) ++g; ts.push_back ({ (int) f, (int) g }); }
        m.truthSegments = (int) ts.size(); m.foundSegments = (int) found.segments.size();
        int hit = 0, good = 0;
        std::vector<double> on, off;
        for (auto& [a, b] : ts)
            for (auto& s : found.segments)
                if (s.firstFrame <= b && s.lastFrame >= a)
                { ++hit; on.push_back (std::abs (s.firstFrame - a) * hop * 1000.0); off.push_back (std::abs (s.lastFrame - b) * hop * 1000.0); break; }
        for (auto& s : found.segments)
            for (auto& [a, b] : ts) if (s.firstFrame <= b && s.lastFrame >= a) { ++good; break; }
        m.segmentRecall = ts.empty() ? 1.0 : (double) hit / (double) ts.size();
        m.segmentPrecision = found.segments.empty() ? 1.0 : (double) good / (double) found.segments.size();
        auto med = [] (std::vector<double> v) { if (v.empty()) return 0.0; std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
        m.onsetMedianMs = med (on); m.offsetMedianMs = med (off);
        return m;
    }
}
