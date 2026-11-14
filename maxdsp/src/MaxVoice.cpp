#include "maxdsp/MaxVoice.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace maxdsp
{
#include "MaxVoiceData.inc"


    // ---------------------------------------------------------------- Match EQ
    namespace
    {
        void fftInPlace (std::complex<double>* a, int n)
        {
            for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
            for (int len = 2; len <= n; len <<= 1)
            {
                const double ang = -2.0 * M_PI / len; const std::complex<double> wl (std::cos (ang), std::sin (ang));
                for (int i = 0; i < n; i += len)
                {
                    std::complex<double> w (1.0, 0.0);
                    for (int k = 0; k < len / 2; ++k) { const auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; }
                }
            }
        }
    }

    void VoiceMatchEq::prepare (double sampleRate)
    {
        sr = sampleRate;
        fifo.assign (N, 0.0f); win.resize (N); buf.resize (N); pow.assign (N / 2 + 1, 0.0); ltasDb.assign (kGridN, 0.0f);
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * M_PI * i / N));
        design(); reset();
    }

    void VoiceMatchEq::reset() { for (auto& b : live) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0; }

    double VoiceMatchEq::gridHz (int i) { return kGridLo * std::pow (kGridHi / kGridLo, (double) i / (kGridN - 1)); }

    void VoiceMatchEq::learnStart (Learn what, double sourceRate) { mode = what; learnRate = sourceRate > 0 ? sourceRate : sr; std::fill (pow.begin(), pow.end(), 0.0); fill = 0; frames = 0; }

    void VoiceMatchEq::learnFeed (const float* x, int n)
    {
        if ((int) fifo.size() < N) return;       // not prepared: nothing to learn into (it read out of range)
        for (int i = 0; i < n; ++i)
        {
            fifo[(size_t) fill++] = x[i];
            if (fill < N) continue;
            double e = 0; for (int k = 0; k < N; ++k) e += (double) fifo[(size_t) k] * fifo[(size_t) k];
            if (10 * std::log10 (e / N + 1e-20) > -50.0)          // voice only: frames above -50 dBFS rms
            {
                for (int k = 0; k < N; ++k) buf[(size_t) k] = { (double) fifo[(size_t) k] * win[(size_t) k], 0.0 };
                fftInPlace (buf.data(), N);
                for (int k = 0; k <= N / 2; ++k) pow[(size_t) k] += std::norm (buf[(size_t) k]);
                ++frames;
            }
            std::copy (fifo.begin() + N / 2, fifo.end(), fifo.begin()); fill = N / 2;   // hop N/2
        }
    }

    std::vector<float> VoiceMatchEq::spectrumNow() const
    {
        // long-term spectrum of what was heard on the grid (1/6-octave bands), dB re 1 kHz
        const double binHz = learnRate / N; std::vector<float> l ((size_t) kGridN);
        for (int i = 0; i < kGridN; ++i)
        {
            const double f = gridHz (i); int a = (int) std::floor (f * std::pow (2.0, -1.0 / 12) / binHz), b = (int) std::ceil (f * std::pow (2.0, 1.0 / 12) / binHz);
            a = std::clamp (a, 1, N / 2); b = std::clamp (b, a, N / 2); double s = 0; for (int k = a; k <= b; ++k) s += pow[(size_t) k];
            l[(size_t) i] = (float) (10 * std::log10 (s / (b - a + 1) + 1e-30));
        }
        int k1 = 0; while (k1 < kGridN - 1 && gridHz (k1 + 1) <= 1000.0) ++k1;
        const double t = (1000.0 - gridHz (k1)) / (gridHz (k1 + 1) - gridHz (k1)), ref = l[(size_t) k1] + (l[(size_t) k1 + 1] - l[(size_t) k1]) * t;
        for (auto& v : l) v = (float) (v - ref);
        return l;
    }

    bool VoiceMatchEq::learnStop()
    {
        if (frames < 20) return false;                           // under ~1 s of voice
        auto l = spectrumNow();
        if (mode == Learn::reference)
        {
            // the reference becomes the target, 1/3-octave smoothed like the measured one
            std::vector<float> s ((size_t) kGridN);
            for (int i = 0; i < kGridN; ++i)
            {
                double sw = 0, sv = 0; const double li = std::log2 (gridHz (i));
                for (int j = 0; j < kGridN; ++j) { const double d = (std::log2 (gridHz (j)) - li) / (1.0 / 3 / 2.355), w = std::exp (-0.5 * d * d); sw += w; sv += w * l[(size_t) j]; }
                s[(size_t) i] = (float) (sv / sw);
            }
            refDb = s; hasRef = true;
        }
        else ltasDb = l, hasLearnt = true;
        if (hasLearnt) computeBands();
        return true;
    }

    void VoiceMatchEq::clearReference() { hasRef = false; refDb.clear(); if (hasLearnt) computeBands(); }
    void VoiceMatchEq::setVoiceSpectrum (const std::vector<float>& db)
    { if ((int) db.size() != kGridN) return; ltasDb = db; hasLearnt = true; computeBands(); }
    void VoiceMatchEq::setReferenceSpectrum (const std::vector<float>& db)
    { if ((int) db.size() != kGridN) return; refDb = db; hasRef = true; if (hasLearnt) computeBands(); }

    std::vector<float> VoiceMatchEq::targetDb() const
    {
        if (hasRef) return refDb;
        return std::vector<float> (kTarget, kTarget + kTargetN);
    }

    void VoiceMatchEq::computeBands()
    {
        const auto T = targetDb();
        std::vector<double> dif ((size_t) kGridN);
        for (int i = 0; i < kGridN; ++i) dif[(size_t) i] = T[(size_t) i] - ltasDb[(size_t) i];
        auto meanAround = [&] (double hz)
        {
            double s = 0; int c = 0;
            for (int i = 0; i < kGridN; ++i) { const double f = gridHz (i); if (f > hz / std::sqrt (2.0) && f < hz * std::sqrt (2.0)) { s += dif[(size_t) i]; ++c; } }
            return c ? s / c : 0.0;
        };
        double bestHz = 500, best = -1e9;
        for (int i = 0; i < kGridN; ++i) { const double f = gridHz (i); if (f >= 250 && f <= 1600 && -dif[(size_t) i] > best) { best = -dif[(size_t) i]; bestHz = f; } }
        // the measured target: the scales fitted on the reference's renders; a reference vocal: matched in full (ours)
        const double sc[3] = { hasRef ? 1.0 : kMatchScale[0], hasRef ? 1.0 : kMatchScale[1], hasRef ? 1.0 : kMatchScale[2] };
        bands[0] = { 300.0,  std::clamp (sc[0] * meanAround (300.0),  -9.0, 9.0), 0.707 };
        bands[1] = { bestHz, std::clamp (sc[1] * meanAround (bestHz), -9.0, 9.0), 0.9 };
        bands[2] = { 9400.0, std::clamp (sc[2] * meanAround (9400.0), -9.0, 9.0), 0.707 };
        design();
    }

    double VoiceMatchEq::curveDb (double hz) const
    {
        if (! hasLearnt) return 0.0;
        // RBJ magnitudes at hz of the three bands at 100 %
        double tot = 0;
        for (int t = 0; t < 3; ++t)
        {
            const Band& b = bands[t]; const double A = std::pow (10.0, b.db / 40.0), w0 = 2 * M_PI * std::min (b.hz, sr * 0.45) / sr, c = std::cos (w0), al = std::sin (w0) / (2 * b.q);
            double b0, b1, b2, a0, a1, a2;
            if (t == 1) { b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; }
            else
            {
                const double s = 2 * std::sqrt (A) * al;
                if (t == 0) { b0 = A * ((A + 1) - (A - 1) * c + s); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - s); a0 = (A + 1) + (A - 1) * c + s; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - s; }
                else        { b0 = A * ((A + 1) + (A - 1) * c + s); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - s); a0 = (A + 1) - (A - 1) * c + s; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - s; }
            }
            const std::complex<double> z = std::polar (1.0, -2 * M_PI * hz / sr);
            const auto num = b0 + b1 * z + b2 * z * z, den = a0 + a1 * z + a2 * z * z;
            tot += 20 * std::log10 (std::abs (num / den) + 1e-12);
        }
        return tot;
    }

    void VoiceMatchEq::setAmount (double pct) { amount = std::clamp (pct, 0.0, 100.0); design(); }

    void VoiceMatchEq::design()
    {
        auto rbj = [this] (int type, const Band& b, double scale)
        {
            Bq q; const double A = std::pow (10.0, b.db * scale / 40.0), w0 = 2 * M_PI * std::min (b.hz, sr * 0.45) / sr, c = std::cos (w0), al = std::sin (w0) / (2 * b.q);
            double b0, b1, b2, a0, a1, a2;
            if (type == 1) { b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; }
            else
            {
                const double s = 2 * std::sqrt (A) * al;
                if (type == 0) { b0 = A * ((A + 1) - (A - 1) * c + s); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - s); a0 = (A + 1) + (A - 1) * c + s; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - s; }
                else           { b0 = A * ((A + 1) + (A - 1) * c + s); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - s); a0 = (A + 1) - (A - 1) * c + s; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - s; }
            }
            q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0; return q;
        };
        const double k = hasLearnt ? amount / 100.0 : 0.0;
        for (int i = 0; i < 3; ++i) pending[i] = rbj (i, bands[i], k);
        fresh.store (true);
    }

    void VoiceMatchEq::process (float* const* ch, int nc, int n)
    {
        if (fresh.exchange (false))
            for (int i = 0; i < 3; ++i)   // new coefficients, the filter state kept (no click for small changes)
            { auto z1 = live[i].z1, z2 = live[i].z2; double s1[2] = { z1[0], z1[1] }, s2[2] = { z2[0], z2[1] }; live[i] = pending[i];
              for (int c = 0; c < 2; ++c) { live[i].z1[c] = s1[c]; live[i].z2[c] = s2[c]; } }
        for (int c = 0; c < std::min (nc, 2); ++c)
            for (int i = 0; i < n; ++i)
            { double x = ch[c][i]; for (auto& b : live) x = b.run (x, c); ch[c][i] = (float) x; }
    }

    MaxVoice::Macro MaxVoice::macroAt (double pct)
    {
        // measured: Intensity 0 / 25 / 50 / 100 / 150 % (Lab run 2, the reference's own parameters after each render)
        static const double x[5] = { 0, 25, 50, 100, 150 };
        static const Macro m[5] = { { 19, 4, 38, 4, 2, 2, 41 }, { 34, 12, 54, 7, 3, 3, 56 }, { 50, 20, 70, 10, 5, 5, 70 },
                                    { 77, 38, 90, 17, 8, 8, 94 }, { 100, 59, 90, 25, 10, 10, 100 } };
        pct = std::clamp (pct, 0.0, 150.0);
        int i = 0; while (i < 3 && pct > x[i + 1]) ++i;
        const double t = (pct - x[i]) / (x[i + 1] - x[i]);
        auto L = [t] (double a, double b) { return a + (b - a) * t; };
        const Macro& a = m[i]; const Macro& b = m[i + 1];
        return { L (a.compress, b.compress), L (a.drive, b.drive), L (a.air, b.air), L (a.width, b.width),
                 L (a.delay, b.delay), L (a.reverb, b.reverb), L (a.match, b.match) };
    }

    CompModel::Params MaxVoice::fittedDynamics()
    {
        // tools/maxvoice/fit.sh: null-test fit after the tone FIR, reference = Instinct default (Lab run 1).
        // Order: inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup
        // null (Lab run 1, default): levels -20.0 dB, sweep -18 dBFS -16.1 dB, attrel -8.1 dB under the reference render;
        // level steps rms error 0.85 dB
        static const double v[17] = { -3.651, -30.41, 9.72, 25.37, 0.2179, 223.2, 52.3, 508.9, 0.4005, 12.81, 30.11,
                                      1.021, 0.4921, 17.84, 0.5276, 0.06678, 23.25 };
        CompModel::Params p;
        p.inputDb = v[0]; p.thresholdDb = v[1]; p.ratio = v[2]; p.kneeDb = v[3]; p.attackMs = v[4]; p.releaseMs = v[5];
        p.slowAttackMs = v[6]; p.slowReleaseMs = v[7]; p.programRelease = v[8]; p.rmsMs = v[9]; p.scHz = v[10];
        p.h2 = v[11]; p.h3 = v[12]; p.colourGrDb = v[13]; p.lowShelfDb = v[14]; p.highShelfDb = v[15]; p.makeupDb = v[16];
        return p;
    }

    void MaxVoice::prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        std::vector<float> h (kVoiceFir, kVoiceFir + sizeof (kVoiceFir) / sizeof (float));
        firPeak = kVoiceFirPeak;
        if (std::abs (sr - 48000.0) > 1.0)
        {
            h = FirConvolver::resample48k (h, sr, kVoiceFirPeak);
            firPeak = (int) std::lround (kVoiceFirPeak * sr / 48000.0);
        }
        fir.prepare (h, 128);
        std::vector<float> d ((size_t) firPeak + 1, 0.0f); d[(size_t) firPeak] = 1.0f; dry.prepare (d, 128);
        comp.prepare (sr);
        match.prepare (sr); mono.assign ((size_t) std::max (maxBlock, 1), 0.0f);
        setIntensity (intensity);
        reset();
    }

    void MaxVoice::reset() { fir.reset(); dry.reset(); comp.reset(); match.reset(); }

    void MaxVoice::setIntensity (double pct)
    {
        intensity = std::clamp (pct, 0.0, 150.0);
        // the dynamics were fitted at the default (Compress Amount 50). The amount scales the slope above the
        // threshold (not measured per amount yet: Lab run with Compress Amount steps is the next measurement)
        auto p = useCustom ? custom : fittedDynamics();
        const double k = std::clamp (macroAt (intensity).compress / 50.0, 0.0, 1.9);
        const double slope = (1.0 - 1.0 / p.ratio) * k;
        p.ratio = 1.0 / std::max (0.02, 1.0 - std::min (slope, 0.98));
        comp.set (p);
        if (matchUser < 0) match.setAmount (macroAt (intensity).match);
    }

    int MaxVoice::latency() const { return firPeak + fir.latency(); }

    void MaxVoice::process (float* const* ch, int nc, int n)
    {
        const float gin = (float) std::pow (10.0, inDb / 20.0), gout = (float) std::pow (10.0, outDb / 20.0);
        nc = std::min (nc, 2);
        if (learning && n <= (int) mono.size())                   // the voice as it comes in (after the input trim)
        {
            for (int i = 0; i < n; ++i) mono[(size_t) i] = gin * (nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i]);
            match.learnFeed (mono.data(), n);
        }
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i] * gin;
                const float y = fir.process (x, c), d = dry.process (x, c);   // both run: same latency either way
                ch[c][i] = toneOn ? y : d;
            }
        match.process (ch, nc, n);
        if (dynOn) { comp.process (ch, nc, n); grDb.store (comp.grDb.load()); }
        else grDb.store (0.0f);
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i) ch[c][i] *= gout;
    }
}
