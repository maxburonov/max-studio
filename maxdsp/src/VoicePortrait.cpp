// Max Match (376): VoicePortrait - see the header for what each number means.
#include "maxdsp/VoicePortrait.h"
#include "maxdsp/MaxVoice.h"      // VoiceMatchEq (the tone grid), voicelearn::loudnessFirst
#include <algorithm>
#include <cmath>
#include <complex>

namespace maxdsp
{
    namespace
    {
        const double kPi = 3.14159265358979323846;

        struct Bq
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
            double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
            static Bq pass (bool high, double hz, double q, double sr)
            {
                const double w = 2 * kPi * std::min (hz, 0.45 * sr) / sr, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
                Bq f; f.b1 = (high ? -(1 + c) : (1 - c)) / a0; f.b0 = f.b2 = (high ? (1 + c) : (1 - c)) / 2 / a0;
                f.a1 = -2 * c / a0; f.a2 = (1 - al) / a0; return f;
            }
        };
        // 4th-order Butterworth = two sections
        struct Bw4 { Bq a, b; Bw4 (bool high, double hz, double sr) : a (Bq::pass (high, hz, 0.54119610, sr)), b (Bq::pass (high, hz, 1.30656296, sr)) {}
                     double run (double x) { return b.run (a.run (x)); } };

        // p in 0..1; v is reordered
        double percentile (std::vector<double>& v, double p)
        {
            if (v.empty()) return 0.0;
            const size_t k = (size_t) std::clamp ((long) std::lround (p * (double) (v.size() - 1)), 0L, (long) v.size() - 1);
            std::nth_element (v.begin(), v.begin() + (long) k, v.end()); return v[k];
        }
        double db10 (double power) { return 10.0 * std::log10 (power + 1e-12); }

        void fft (std::vector<std::complex<double>>& a, bool inverse)
        {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
            for (size_t len = 2; len <= n; len <<= 1)
            {
                const double ang = 2 * kPi / (double) len * (inverse ? 1 : -1); const std::complex<double> wl (std::cos (ang), std::sin (ang));
                for (size_t i = 0; i < n; i += len)
                {
                    std::complex<double> w (1, 0);
                    for (size_t k = 0; k < len / 2; ++k) { const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; }
                }
            }
        }

        // ---- the repeat (delay): a sharp peak in the autocorrelation of the 1 - 2.5 kHz band, both channels ----
        void measureEcho (VoicePortrait& p, const float* L, const float* R, int n, double sr)
        {
            const int D = std::max (1, (int) std::lround (sr / 8000.0)); const double fs = sr / D;
            const int M = 32768, F = 65536, maxLag = (int) (2.0 * fs), nd = n / D;
            if (nd < (int) (4.0 * fs) || maxLag >= M) return;
            std::vector<double> acc ((size_t) F, 0.0); std::vector<double> cnt ((size_t) maxLag + 1, 0.0);
            std::vector<std::complex<double>> buf ((size_t) F); std::vector<float> d ((size_t) nd);
            const int numCh = (R != nullptr && R != L) ? 2 : 1;
            for (int c = 0; c < numCh; ++c)
            {
                const float* x = c == 0 ? L : R; Bw4 hp (true, 1000.0, sr), lp (false, 2500.0, sr);
                for (int i = 0; i < nd * D; ++i) { const double y = lp.run (hp.run (x[i])); if (i % D == 0) d[(size_t) (i / D)] = (float) y; }
                for (int s = 0; s < nd; s += M / 2)
                {
                    const int len = std::min (M, nd - s); if (len <= maxLag / 2) break;
                    for (int i = 0; i < F; ++i) buf[(size_t) i] = { i < len ? (double) d[(size_t) (s + i)] : 0.0, 0.0 };
                    fft (buf, false);
                    for (int i = 0; i < F; ++i) acc[(size_t) i] += std::norm (buf[(size_t) i]);
                    for (int l = 0; l <= maxLag; ++l) cnt[(size_t) l] += std::max (0, len - l);
                }
            }
            for (int i = 0; i < F; ++i) buf[(size_t) i] = { acc[(size_t) i], 0.0 };
            fft (buf, true);
            const double r0 = buf[0].real() / std::max (1.0, cnt[0]); if (! (r0 > 1e-14)) return;
            std::vector<double> rho ((size_t) maxLag + 1, 0.0);
            for (int l = 0; l <= maxLag; ++l) if (cnt[(size_t) l] > 0) rho[(size_t) l] = buf[(size_t) l].real() / cnt[(size_t) l] / r0;
            // what stands over the neighbourhood (+-30 ms): a voice's own long-lag correlation is broad or wavy, a repeat is one sharp peak
            const int w = (int) (0.030 * fs), lo = (int) (0.060 * fs), hi = std::min ((int) (1.0 * fs), maxLag - w);
            std::vector<double> ex ((size_t) maxLag + 1, 0.0), win, mags;
            for (int l = lo - w > 0 ? lo : w; l <= maxLag - w; ++l)
            {
                win.assign (rho.begin() + (l - w), rho.begin() + (l + w + 1));
                ex[(size_t) l] = rho[(size_t) l] - percentile (win, 0.5);
            }
            for (int l = lo; l <= hi; ++l) mags.push_back (std::abs (ex[(size_t) l]));
            const double mad = percentile (mags, 0.5), need = std::max (0.01, 8.0 * mad);
            // the strongest peak that stands alone: a held note gives a whole comb of peaks one pitch period apart (as high as
            // each other), a repeat gives one - at least twice whatever else is within +-30 ms (its own +-1.5 ms left out)
            const int own = std::max (2, (int) (0.0015 * fs));
            std::vector<int> peaks;
            for (int l = lo; l <= hi; ++l) if (ex[(size_t) l] >= need && ex[(size_t) l] > ex[(size_t) (l - 1)] && ex[(size_t) l] >= ex[(size_t) (l + 1)]) peaks.push_back (l);
            std::sort (peaks.begin(), peaks.end(), [&] (int a, int b) { return ex[(size_t) a] > ex[(size_t) b]; });
            int best = 0; double bestV = 0;
            for (size_t k = 0; k < peaks.size() && k < 20 && best == 0; ++k)
            {
                const int l = peaks[k]; double other = 0;
                for (int j = std::max (1, l - w); j <= std::min (maxLag, l + w); ++j) if (std::abs (j - l) > own) other = std::max (other, ex[(size_t) j]);
                if (ex[(size_t) l] >= 2.0 * other) { best = l; bestV = ex[(size_t) l]; }
            }
            if (best == 0) return;
            // y = x + g x(t - T): rho (T) = g / (1 + g^2)
            const double e = std::min (bestV, 0.5), g = e >= 0.5 ? 1.0 : (1.0 - std::sqrt (1.0 - 4.0 * e * e)) / (2.0 * e);
            p.echoMs = 1000.0 * best / fs; p.echoDb = 20.0 * std::log10 (std::max (g, 1e-5));
            if (2 * best + 2 <= maxLag - w)
            {
                double e2 = 0; for (int l = 2 * best - 2; l <= 2 * best + 2; ++l) e2 = std::max (e2, ex[(size_t) l]);
                if (e2 > std::max (0.005, 4.0 * mad)) p.echoFeedbackDb = 20.0 * std::log10 (std::clamp (e2 / bestV, 1e-3, 1.0));
            }
        }
    }

    VoicePortrait VoicePortrait::measure (const float* L, const float* R, int n, double sr, int parts)
    {
        VoicePortrait p;
        if (L == nullptr || n <= 0 || sr < 16000.0 || n < (int) sr) return p;
        const bool stereo = R != nullptr && R != L;
        const int hop = (int) std::lround (sr * 0.01), nh = n / hop, nf = nh / 5;      // 10 ms hops, 50 ms frames
        if (nf < 20) return p;

        // ---- per hop: the power (both channels), the 300 Hz - 3 kHz and 5 - 10 kHz bands of the mid, mid and side ----
        std::vector<double> pw ((size_t) nh), mb ((size_t) nh), hb ((size_t) nh), mm ((size_t) nh), ss ((size_t) nh);
        std::vector<float> mono ((size_t) n);
        {
            Bw4 mHp (true, 300.0, sr), mLp (false, 3000.0, sr), hHp (true, 5000.0, sr), hLp (false, 10000.0, sr);
            for (int h = 0; h < nh; ++h)
            {
                double a = 0, b = 0, c = 0, m2 = 0, s2 = 0;
                for (int i = h * hop; i < (h + 1) * hop; ++i)
                {
                    const double l = L[i], r = stereo ? R[i] : L[i], m = 0.5 * (l + r), s = 0.5 * (l - r);
                    mono[(size_t) i] = (float) m;
                    a += 0.5 * (l * l + r * r); m2 += m * m; s2 += s * s;
                    const double x = mLp.run (mHp.run (m)), y = hLp.run (hHp.run (m)); b += x * x; c += y * y;
                }
                pw[(size_t) h] = a / hop; mb[(size_t) h] = b / hop; hb[(size_t) h] = c / hop; mm[(size_t) h] = m2 / hop; ss[(size_t) h] = s2 / hop;
            }
            for (int i = nh * hop; i < n; ++i) mono[(size_t) i] = (float) (0.5 * (L[i] + (stereo ? R[i] : L[i])));
        }

        // ---- the singing: 50 ms frames within 30 dB of the loud ones ----
        std::vector<double> fdb ((size_t) nf), tmp;
        for (int j = 0; j < nf; ++j) { double a = 0; for (int k = 0; k < 5; ++k) a += pw[(size_t) (j * 5 + k)]; fdb[(size_t) j] = db10 (a / 5); }
        for (double v : fdb) if (v > -70.0) tmp.push_back (v);
        if (tmp.size() < 20) return p;
        const double top = percentile (tmp, 0.95), gate = top - 30.0;
        std::vector<char> sing ((size_t) nf, 0), body ((size_t) nf, 0); int numSing = 0;
        for (int j = 0; j < nf; ++j) if (fdb[(size_t) j] >= gate) { sing[(size_t) j] = 1; ++numSing; }
        if (numSing < 20) return p;
        p.seconds = numSing * 0.05;
        // the body of the singing: the frames within 18 dB of the loud ones that are not dying away (3 dB or more under the
        // frame 150 ms before) - so a reverb's tail and a delay's repeats do not count as quiet singing
        tmp.clear(); double sum = 0; int numBody = 0;
        for (int j = 0; j < nf; ++j)
            if (fdb[(size_t) j] >= top - 18.0 && (j < 3 || fdb[(size_t) j] > fdb[(size_t) (j - 3)] - 3.0))
            { body[(size_t) j] = 1; tmp.push_back (fdb[(size_t) j]); sum += std::pow (10.0, fdb[(size_t) j] / 10); ++numBody; }
        if (numBody < 10) return p;
        p.levelDb = db10 (sum / numBody);
        const double p50 = percentile (tmp, 0.50); p.spreadDb = percentile (tmp, 0.95) - p50;

        // ---- fast peaks: the 99.99th percentile of |sample| in the body of the singing (0.1 dB bins) ----
        {
            std::vector<long> hist (1400, 0); long total = 0;      // -120 .. +20 dBFS
            for (int j = 0; j < nf; ++j)
            {
                if (! body[(size_t) j]) continue;
                for (int i = j * 5 * hop; i < (j + 1) * 5 * hop; ++i)
                {
                    const double a = std::max (std::abs ((double) L[i]), stereo ? std::abs ((double) R[i]) : 0.0);
                    ++hist[(size_t) std::clamp ((int) std::floor ((20.0 * std::log10 (a + 1e-9) + 120.0) * 10.0), 0, 1399)]; ++total;
                }
            }
            long left = (long) std::ceil (total * 1e-4); int b = 1399; while (b > 0 && (left -= hist[(size_t) b]) > 0) --b;
            p.peakDb = (b + 0.5) / 10.0 - 120.0 - p.levelDb;
        }

        // ---- "s", width ----
        {
            // "s": the 5 - 10 kHz band's 10 ms powers, squared before the mean - so its few loud moments (the "s") count and the
            // steady brightness of the voice hardly does; no threshold, so it moves smoothly when a de-esser does
            double m = 0, mid = 0, side = 0, h2 = 0; int k = 0;
            for (int h = 0; h < nf * 5; ++h)
                if (sing[(size_t) (h / 5)]) { h2 += hb[(size_t) h] * hb[(size_t) h]; m += mb[(size_t) h]; mid += mm[(size_t) h]; side += ss[(size_t) h]; ++k; }
            p.sibilanceDb = 5.0 * std::log10 (h2 / k + 1e-24) - db10 (m / k);
            if (stereo && side > 1e-12 * std::max (mid, 1e-12)) p.widthDb = std::max (-100.0, 10.0 * std::log10 (side / std::max (mid, 1e-20)));
        }

        // ---- the tail after a phrase ends ----
        {
            // an end: the level falls 6 dB under the 100 ms that came before it (taken 80 ms back) and no new sound starts for
            // 300 ms. A new sound: the level is back within 6 dB of what it was, or 12 dB over the lowest point since (a delay's
            // repeat is neither, unless it is that loud: it stays in the tail, on the reference and on our result alike)
            const double floorDb = -90.0, needDb = p50 - 6.0; const int maxK = 200, minK = 30;
            std::vector<double> d ((size_t) nh), sm ((size_t) nh);
            for (int h = 0; h < nh; ++h) d[(size_t) h] = std::max (floorDb, db10 (pw[(size_t) h]));
            for (int h = 0; h < nh; ++h) { double a = 0; int c = 0; for (int k = -1; k <= 1; ++k) if (h + k >= 0 && h + k < nh) { a += pw[(size_t) (h + k)]; ++c; } sm[(size_t) h] = std::max (floorDb, db10 (a / c)); }
            std::vector<std::vector<double>> curves, absCurves;
            for (int i = 18; i + minK < nh; ++i)
            {
                double a = 0; for (int k = i - 18; k < i - 8; ++k) a += pw[(size_t) k];
                const double pre = db10 (a / 10);
                if (pre < needDb || d[(size_t) i] > pre - 6.0 || d[(size_t) (i - 1)] <= pre - 6.0) continue;
                int len = 1; double low = sm[(size_t) i];
                while (len < maxK && i + len < nh) { const double v = sm[(size_t) (i + len)]; if (v > pre - 6.0 || v > low + 12.0) break; low = std::min (low, v); ++len; }
                if (len < minK) continue;
                std::vector<double> c ((size_t) len), ab ((size_t) len);
                for (int k = 0; k < len; ++k) { ab[(size_t) k] = d[(size_t) (i + k)]; c[(size_t) k] = ab[(size_t) k] - pre; }
                curves.push_back (std::move (c)); absCurves.push_back (std::move (ab)); i += len - 1;
            }
            p.ends = (int) curves.size();
            if (p.ends >= 3)
            {
                const size_t need = (size_t) std::max (3, (p.ends + 1) / 2);
                std::vector<double> med, medAbs;
                for (int k = 0; k < maxK; ++k)
                {
                    std::vector<double> v, va;
                    for (size_t e = 0; e < curves.size(); ++e) if ((int) curves[e].size() > k) { v.push_back (curves[e][(size_t) k]); va.push_back (absCurves[e][(size_t) k]); }
                    if (v.size() < need) break;
                    med.push_back (percentile (v, 0.5)); medAbs.push_back (percentile (va, 0.5));
                }
                p.tailCurve.assign (med.begin(), med.end());
                double t = 0; for (int k = 10; k < 20; ++k) t += med[(size_t) k];
                p.tailDb = std::clamp (t / 10.0, -60.0, 0.0);
                // the decay: a line through the tail from 100 ms on, down to 30 dB lower or to the floor
                double sx = 0, sy = 0, sxx = 0, sxy = 0; int c = 0;
                for (int k = 10; k < (int) med.size(); ++k)
                {
                    if (med[(size_t) k] < med[10] - 30.0 || medAbs[(size_t) k] < -80.0) break;
                    sx += k; sy += med[(size_t) k]; sxx += (double) k * k; sxy += k * med[(size_t) k]; ++c;
                }
                if (c >= 12)
                {
                    const double slope = (c * sxy - sx * sy) / (c * sxx - sx * sx) / 0.01;      // dB per second
                    p.decaySec = slope < -6.0 ? std::clamp (60.0 / -slope, 0.05, 10.0) : 10.0;
                }
            }
        }

        if (parts & echo) measureEcho (p, L, stereo ? R : nullptr, n, sr);
        p.loudnessLufs = voicelearn::loudnessFirst (mono.data(), n, sr, 1.0e9);
        if (! (parts & tone)) { p.valid = true; return p; }

        // ---- tone (the Match EQ's learner: frames above -50 dBFS, its grid) ----
        VoiceMatchEq m; m.prepare (sr); m.learnStart (VoiceMatchEq::Learn::voice, sr); m.learnFeed (mono.data(), n);
        if (! m.learnStop()) return p;
        p.toneDb = m.voiceDb();
        p.valid = (int) p.toneDb.size() == kToneN;
        return p;
    }
}
