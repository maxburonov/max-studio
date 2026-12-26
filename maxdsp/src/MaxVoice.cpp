#include "maxdsp/MaxVoice.h"
#include "maxdsp/Finite.h"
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
        // the measured target, brighter on top (user 2026-11-17 21:55: the reference sounds brighter, its upper mids
        // clearer): what our chain left under the reference's renders, by band, on 19 voices (better.md "The top, by
        // band", 0.1.41: 2-4.5k 1.6, 4.5-8k 1.3, 8-12k 2.9, 12-16k 6.4 dB) is added to the target there
        std::vector<float> t (kTarget, kTarget + kTargetN);
        static const double px[] = { 1500, 3000, 6000, 10000, 14000, 16000 }, py[] = { 0, 1.6, 1.3, 2.9, 6.4, 6.4 };
        for (int i = 0; i < kTargetN; ++i)
        {
            const double f = gridHz (i); if (f <= px[0]) continue;
            int k = 0; while (k < 4 && f > px[k + 1]) ++k;
            const double a = std::log (f / px[k]) / std::log (px[k + 1] / px[k]);
            t[(size_t) i] += (float) (py[k] + (py[k + 1] - py[k]) * std::clamp (a, 0.0, 1.0));
        }
        return t;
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

    // ------------------------------------------------------------------ stage 3 chain
    std::string MaxVoice::Learnt::toText() const
    {
        if (! valid) return {};
        std::string s = "v6 " + std::to_string (trimDb) + " " + std::to_string (lowCutHz) + " " + std::to_string (deessNormalDb) + " "
                      + std::to_string (outGainDb) + " " + std::to_string (peakDb) + " " + std::to_string (mudHz) + " " + std::to_string (mudNormDb)
                      + " " + std::to_string (numCuts);
        for (int i = 0; i < numCuts; ++i) s += " " + std::to_string (cuts[(size_t) i].hz) + " " + std::to_string (cuts[(size_t) i].db) + " " + std::to_string (cuts[(size_t) i].q)
                                             + " " + std::to_string (cuts[(size_t) i].normDb);
        return s;
    }

    MaxVoice::Learnt MaxVoice::Learnt::fromText (const std::string& s)
    {
        Learnt l;
        std::vector<double> v; std::string tok;
        for (size_t i = 0; i <= s.size(); ++i)
        {
            if (i == s.size() || s[i] == ' ') { if (! tok.empty() && tok[0] != 'v') v.push_back (std::atof (tok.c_str())); tok.clear(); }
            else tok += s[i];
        }
        const bool v6 = s.rfind ("v6", 0) == 0, v5 = v6 || s.rfind ("v5", 0) == 0, v4 = v5 || s.rfind ("v4", 0) == 0;
        if ((! v4 && s.rfind ("v3", 0) != 0) || v.size() < 5) return l;
        if (v6) { if (v.size() < 8) return l; l.mudHz = std::clamp (v[5], 0.0, 1000.0); l.mudNormDb = v[6]; v.erase (v.begin() + 5, v.begin() + 7); }
        if (v5) { if (v.size() < 6) return l; l.peakDb = std::clamp (v[4], -60.0, 0.0); v.erase (v.begin() + 4); }   // then as v4
        const size_t per = v4 ? 4 : 3;
        l.trimDb = std::clamp (v[0], -40.0, 40.0); l.lowCutHz = std::clamp (v[1], 20.0, 400.0); l.deessNormalDb = v[2]; l.outGainDb = std::clamp (v[3], -40.0, 40.0);
        l.numCuts = std::clamp ((int) v[4], 0, VoiceResonances::kMax);
        if (v.size() < 5 + per * (size_t) l.numCuts) { l.numCuts = 0; }
        for (int i = 0; i < l.numCuts; ++i)
            l.cuts[(size_t) i] = { v[5 + per * (size_t) i], v[6 + per * (size_t) i], v[7 + per * (size_t) i], v4 ? v[8 + per * (size_t) i] : 0.0 };
        l.valid = true;
        return l;
    }

    void MaxVoice::prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        comp.prepare (sr); match.prepare (sr); eq.prepare (sr); tone.prepare (sr); res.prepare (sr); spec.prepare (sr); mud.prepare (sr); des.prepare (sr); color.prepare (sr); space.prepare (sr); tune.prepare (sr);
        mono.assign ((size_t) std::max (maxBlock, 1), 0.0f);
        dbuf.assign ((size_t) (0.08 * sr) + 4, 0.0f); dpos = 0; designSide();
        for (int c = 0; c < 2; ++c) { dlyBuf[c].assign ((size_t) (spec.latency() + std::max (maxBlock, 1) + 8), 0.0f); pre[c].assign ((size_t) std::max (maxBlock, 1), 0.0f); }
        for (auto& x : xf) x.assign ((size_t) std::max (maxBlock, 1), 0.0f);
        dlyPos = 0; designUserEq();
        setLearnt (learntNow);
        updateTone();
        setIntensity (intensity);
        reset();
    }

    void MaxVoice::reset()
    {
        comp.reset(); match.reset(); eq.reset(); tone.reset(); res.reset(); spec.reset(); mud.reset(); des.reset(); color.reset(); space.reset(); tune.reset(); pkEnv = pkGr = 0;
        fades.fill (-1.0); for (auto& b : dryAp) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0;
        std::fill (dbuf.begin(), dbuf.end(), 0.0f); dpos = 0; ginS = goutS = -1;
        for (int c = 0; c < 2; ++c) sideHp.z1[c] = sideHp.z2[c] = dblHp.z1[c] = dblHp.z2[c] = 0;
        for (int c = 0; c < 2; ++c) air.z1[c] = air.z2[c] = bodyB.z1[c] = bodyB.z2[c] = presB.z1[c] = presB.z2[c] = 0;
        for (auto& d : dlyBuf) std::fill (d.begin(), d.end(), 0.0f); dlyPos = 0;
    }

    void MaxVoice::setLearnt (const Learnt& l)
    {
        learntNow = l;
        eq.set (! std::isnan (uLowCut) ? uLowCut : l.valid ? l.lowCutHz : 100.0, 1000.0, 3.0, 0.0);
        res.setCuts (l.cuts, l.valid ? l.numCuts : 0);
        des.setNormal (l.valid ? deessNormalAt (tFocus) : -6.0);
        mud.set (l.valid ? l.mudHz : 0.0, l.mudNormDb);
    }

    void MaxVoice::updateTone()
    {
        if (match.learnt()) tone.learn (match.voiceDb(), match.targetDb(), &VoiceMatchEq::gridHz);
        else tone.clear();
    }

    void MaxVoice::designAir()
    {
        // high shelf at 5 kHz (RBJ, S = 0.7)
        const double A = std::pow (10.0, airDb / 40.0), w = 2 * M_PI * std::clamp (airHz, 1000.0, 0.45 * sr) / sr, cs = std::cos (w);
        const double al = std::sin (w) / 2 * std::sqrt ((A + 1 / A) * (1 / 0.7 - 1) + 2), sa = 2 * std::sqrt (A) * al, a0 = (A + 1) - (A - 1) * cs + sa;
        air.b0 = A * ((A + 1) + (A - 1) * cs + sa) / a0; air.b1 = -2 * A * ((A - 1) + (A + 1) * cs) / a0; air.b2 = A * ((A + 1) + (A - 1) * cs - sa) / a0;
        air.a1 = 2 * ((A - 1) - (A + 1) * cs) / a0; air.a2 = ((A + 1) - (A - 1) * cs - sa) / a0;
    }

    void MaxVoice::designSide()
    {
        // 2nd-order Butterworth high-passes: the side under "mono below", the doubled voice under 250 Hz (its focus)
        auto hp = [this] (Bq& b, double hz)
        {
            const double K = std::tan (M_PI * std::clamp (hz, 20.0, 0.45 * sr) / sr), q = 0.7071067811865476, a0 = 1.0 + K / q + K * K;
            b.b0 = 1.0 / a0; b.b1 = -2.0 / a0; b.b2 = 1.0 / a0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0;
        };
        hp (sideHp, monoHz_); hp (dblHp, std::max (250.0, monoHz_));
    }

    double MaxVoice::airCurveDb (double hz) const
    {
        const std::complex<double> z = std::polar (1.0, -2 * M_PI * std::min (hz, 0.49 * sr) / sr);
        return 20.0 * std::log10 (std::abs ((air.b0 + air.b1 * z + air.b2 * z * z) / (1.0 + air.a1 * z + air.a2 * z * z)) + 1e-12);
    }

    double MaxVoice::eqCurve (double hz) const
    {
        // the learnt low cut (two 4th-order Butterworths) and the air shelf, for the display
        const double fc = 0.9515 * (! std::isnan (uLowCut) ? uLowCut : learntNow.valid ? learntNow.lowCutHz : 100.0), r = std::pow (std::max (hz, 1.0) / fc, 8.0);
        double d = 20.0 * std::log10 (r / (1.0 + r) + 1e-12);
        const std::complex<double> z = std::polar (1.0, -2 * M_PI * std::min (hz, 0.49 * sr) / sr);
        auto mag = [&] (const Bq& b) { return 20.0 * std::log10 (std::abs ((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z)) + 1e-12); };
        if (airOn) d += mag (air);
        if (uBody != 0.0 || uPres != 0.0) d += mag (bodyB) + mag (presB);
        return d;
    }

    void MaxVoice::setIntensity (double pct)
    {
        intensity = std::clamp (pct, 0.0, 150.0);
        const auto mac = macroAt (intensity);
        // DYNAMICS: the compressor fitted on the reference's Compress module (Compress Amount 50 = "opto"); the amount
        // scales its slope; fast: quicker, harder; parallel: steeper, mixed in at half
        auto p = useCustom ? custom : voicelearn::compress (0.0);
        if (! useCustom && dStyle == 0) { p.attackMs = 0.5; p.releaseMs = 60.0; p.kneeDb = 6.0; p.programRelease = 0.0; }
        const double amount = std::isnan (dAmount) ? mac.compress : dAmount;
        const double k = std::clamp (amount / 50.0, 0.0, 1.9) * (dStyle == 2 ? 1.6 : 1.0);
        const double slope = (1.0 - 1.0 / p.ratio) * k;
        p.ratio = std::isnan (dRatio) ? 1.0 / std::max (0.02, 1.0 - std::min (slope, 0.98)) : std::max (1.0, dRatio);
        if (! std::isnan (dThr)) p.thresholdDb = dThr;
        if (! std::isnan (dAtk)) p.attackMs = dAtk;
        if (! std::isnan (dRel)) p.releaseMs = dRel;
        p.makeupDb += dMakeup;
        const double mixNow = std::isnan (dMix) ? (dStyle == 2 ? 50.0 : 100.0) : dMix;
        p.mix = std::clamp (mixNow, 0.0, 100.0) / 100.0;
        comp.set (p);
        now.compress = amount; now.mix = mixNow; now.thr = p.thresholdDb; now.ratio = p.ratio; now.attack = p.attackMs; now.release = p.releaseMs;
        if (matchUser < 0) { match.setAmount (mac.match); tone.setAmount (mac.match / 70.0 * 100.0); }
        airDb = std::isnan (airUser) ? (5.0 + (tameMode == TameMode::spectral ? 2.0 : 0.0)) * mac.air / 70.0 : airUser; designAir();   // the spectral mode takes ~2 dB off the top: given back
        spEchoNow = std::isnan (spEcho) ? kEchoAutoDb + 20.0 * std::log10 (std::max (mac.delay, 0.01) / 5.0) : spEcho;
        spRevNow = std::isnan (spRev) ? kReverbAutoDb + 20.0 * std::log10 (std::max (mac.reverb, 0.01) / 5.0) : spRev;
        space.setEcho (spNote, spSync, spFb, spEchoNow); space.setReverb (spRoom, spDecay, spPre, spRevNow);
        color.setDrive (std::isnan (colorDrive) ? mac.drive : colorDrive);   // the macro's Saturate Drive: 20 at 50 %
        // TAME
        const double tame = std::clamp (intensity / 50.0 * 100.0, 0.0, 150.0);
        const double sm = std::isnan (tSmooth) ? tame : tSmooth, de = std::isnan (tDeess) ? tame : tDeess;
        tameAmt = sm; res.setAmount (sm); spec.setAmount (sm); des.setAmount (de);
        spec.setSelectivity (4.5 - 4.0 * std::clamp (tSens, 0.0, 100.0) / 100.0); spec.setDepth (std::clamp (tRange, 0.0, 24.0));
        spec.setRelease (tSpeed == 0 ? 40.0 : tSpeed == 2 ? 200.0 : 80.0); spec.setHarsh (std::clamp (tHarsh, 0.0, 6.0));
        des.setSplit (tFocus); des.setWide (tWide); des.setNormal (learntNow.valid ? deessNormalAt (tFocus) : -6.0);
        now.smooth = sm; now.deess = de;
        // TONE
        const double mudAmt = std::isnan (uMud) ? tame : std::clamp (-uMud / 8.0 * 100.0, 0.0, 150.0);
        mud.setAmount (mudAmt); now.mud = -8.0 * mudAmt / 100.0;
        now.lowCut = ! std::isnan (uLowCut) ? uLowCut : learntNow.valid ? learntNow.lowCutHz : 100.0;
        eq.set (now.lowCut, 1000.0, 3.0, 0.0);
        tone.setSmooth (uSmooth); designUserEq();
    }

    void MaxVoice::setTameUser (double smoothPct, double deessPct, double sensPct, double rangeDb, int speed, double harshDb,
                                double focusHz, bool wideDeess, bool d)
    {
        tSmooth = smoothPct; tDeess = deessPct; tSens = sensPct; tRange = rangeDb; tSpeed = speed; tHarsh = harshDb;
        tFocus = std::clamp (focusHz, 2000.0, 12000.0); tWide = wideDeess; delta = d; setIntensity (intensity);
    }
    void MaxVoice::setDynUser (int style, double amountPct, double mixPct, double thrDb, double ratio, double attackMs,
                               double releaseMs, double makeupDb)
    {
        dStyle = std::clamp (style, 0, 2); dAmount = amountPct; dMix = mixPct; dThr = thrDb; dRatio = ratio; dAtk = attackMs;
        dRel = releaseMs; dMakeup = makeupDb; setIntensity (intensity);
    }
    void MaxVoice::setToneUser (double lowCutHz, double mudDb, double bodyDb, double presenceDb, double smoothPct)
    {
        uLowCut = lowCutHz; uMud = mudDb; uBody = bodyDb; uPres = presenceDb; uSmooth = smoothPct; setIntensity (intensity);
    }
    void MaxVoice::designUserEq()
    {
        auto bellQ = [this] (Bq& b, double hz, double db, double q)
        {
            const double A = std::pow (10.0, db / 40.0), w = 2 * M_PI * std::min (hz, 0.45 * sr) / sr, al = std::sin (w) / (2 * q), a0 = 1 + al / A;
            b.b0 = (1 + al * A) / a0; b.b1 = -2 * std::cos (w) / a0; b.b2 = (1 - al * A) / a0; b.a1 = -2 * std::cos (w) / a0; b.a2 = (1 - al / A) / a0;
        };
        bellQ (bodyB, 220.0, std::clamp (uBody, -12.0, 12.0), 0.7); bellQ (presB, 3500.0, std::clamp (uPres, -12.0, 12.0), 0.9);
    }
    double MaxVoice::deessNormalAt (double split) const
    {
        // the learnt normal ratio (at 4.5 kHz) moved by how much of the voice's long-term energy lies above the new split
        if (std::abs (split - 4500.0) < 1.0 || ! match.learnt()) return learntNow.deessNormalDb;
        const auto& v = match.voiceDb(); if ((int) v.size() != VoiceMatchEq::kGridN) return learntNow.deessNormalDb;
        auto above = [&] (double s) { double e = 0; for (int i = 0; i < VoiceMatchEq::kGridN; ++i) { const double f = VoiceMatchEq::gridHz (i); if (f >= s) e += std::pow (10.0, v[(size_t) i] / 10.0) * f; } return e; };
        const double a = above (4500.0), b = above (split);
        return a > 0 && b > 0 ? learntNow.deessNormalDb + 10.0 * std::log10 (b / a) : learntNow.deessNormalDb;
    }

    template <typename Reset, typename Run> void MaxVoice::card (int i, bool on, float* const* ch, int nc, int n, Reset&& clean, Run&& run)
    {
        auto& f = fades[(size_t) i]; const double to = on ? 1.0 : 0.0;
        if (! softSw || f < 0.0 || n > (int) xf[0].size()) f = to;
        if (f == to) { if (on) run(); return; }
        if (f <= 0.0) clean();
        for (int c = 0; c < nc; ++c) std::copy (ch[c], ch[c] + n, xf[c].begin());
        run();
        const double step = (on ? 1.0 : -1.0) / (0.02 * sr), from = f;
        for (int k = 0; k < n; ++k)
        {
            f = std::clamp (from + step * (k + 1), 0.0, 1.0);
            const float w = (float) (f * f * (3.0 - 2.0 * f));
            for (int c = 0; c < nc; ++c) { const float x = xf[c][(size_t) k]; ch[c][k] = x + (ch[c][k] - x) * w; }
        }
    }

    void MaxVoice::alignDry (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        auto design = [this] (Bq& b, double fc, double q)
        {
            const double K = std::tan (M_PI * fc / sr), a0 = 1.0 + K / q + K * K;
            b.b0 = b.a2 = (1.0 - K / q + K * K) / a0; b.b1 = b.a1 = 2.0 * (K * K - 1.0) / a0; b.b2 = 1.0;
        };
        // (the corners as VoiceEq and VoiceDeEsser make them)
        const double fc = std::clamp (0.9515 * now.lowCut, 10.0, 0.45 * sr);
        design (dryAp[0], fc, 0.5411961001461970); design (dryAp[1], fc, 1.3065629648763766);
        design (dryAp[2], std::clamp (tFocus, 1000.0, 0.4 * sr), 0.7071067811865476);
        auto run = [&] (int a, int b) { for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) { double v = ch[c][i]; for (int k = a; k < b; ++k) v = dryAp[k].run (v, c); ch[c][i] = (float) v; } };
        auto clean = [&] (int a, int b) { for (int k = a; k < b; ++k) for (int c = 0; c < 2; ++c) dryAp[k].z1[c] = dryAp[k].z2[c] = 0; };
        card (fDryTone, toneOn, ch, nc, n, [&] { clean (0, 2); }, [&] { run (0, 2); });
        card (fDryTame, tameOn, ch, nc, n, [&] { clean (2, 3); }, [&] { run (2, 3); });
    }

    void MaxVoice::process (float* const* ch, int nc, int n)
    {
        const bool lv = learntNow.valid;
        const float gin = (float) std::pow (10.0, (inDb + (lv ? learntNow.trimDb : 0.0)) / 20.0);
        const float gout = (float) std::pow (10.0, (outDb + (lv ? learntNow.outGainDb : 0.0)) / 20.0);
        const float guser = (float) std::pow (10.0, inDb / 20.0);
        nc = std::min (nc, 2);
        silenceBadSamples (ch, nc, n);
        const float gin0 = ginS < 0 ? gin : ginS, gout0 = goutS < 0 ? gout : goutS; ginS = gin; goutS = gout;
        auto level = [&] (float from, float to)
        {
            for (int c = 0; c < nc; ++c)
                if (from == to) for (int i = 0; i < n; ++i) ch[c][i] *= to;
                else for (int i = 0; i < n; ++i) ch[c][i] *= from + (to - from) * (float) (i + 1) / (float) n;
        };
        if (learning && n <= (int) mono.size())                   // the voice as it comes in (after the input trim)
        {
            for (int i = 0; i < n; ++i) mono[(size_t) i] = guser * (nc > 1 ? 0.5f * (ch[0][i] + ch[1][i]) : ch[0][i]);
            match.learnFeed (mono.data(), n);
        }
        if (tuneOn) tune.process (ch, nc, n);                                 // TUNE first: the voice as sung
        level (gin0, gin);
        card (fTone, toneOn, ch, nc, n, [&] { eq.reset(); tone.reset(); mud.reset(); for (int c = 0; c < 2; ++c) bodyB.z1[c] = bodyB.z2[c] = presB.z1[c] = presB.z2[c] = 0; }, [&]
        {
            eq.process (ch, nc, n); tone.process (ch, nc, n); mud.process (ch, nc, n);
            if (uBody != 0.0 || uPres != 0.0)
                for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) ch[c][i] = (float) presB.run (bodyB.run (ch[c][i], c), c);
        });
        const bool dl = delta && deltaAllowed && tameOn && n <= (int) pre[0].size();
        // (2026-12-26, dsp-26) a stage that was off starts clean: its lines still held the sound of the moment it was switched off
        const bool spaceRuns = ! dl && spaceOn && (cardsAlone || toneOn || dynOn), dblRuns = ! dl && nc == 2 && ! dbuf.empty() && airOn && (cardsAlone || toneOn || dynOn);
        if (dl && ! dlWas) for (auto& d : dlyBuf) std::fill (d.begin(), d.end(), 0.0f);
        if (spaceRuns && ! spaceWas && startsAt (fSpace)) space.reset();
        if (dblRuns && ! dblWas && startsAt (fWidth)) { std::fill (dbuf.begin(), dbuf.end(), 0.0f); for (auto* f : { &sideHp, &dblHp }) for (int c = 0; c < 2; ++c) f->z1[c] = f->z2[c] = 0; }
        if (airOn && ! airWas && startsAt (fShelf)) air.z1[0] = air.z1[1] = air.z2[0] = air.z2[1] = 0;
        airWas = airOn; dlWas = dl; spaceWas = spaceRuns; dblWas = dblRuns;
        if (dl) for (int c = 0; c < nc; ++c) std::copy (ch[c], ch[c] + n, pre[c].begin());
        card (fRes, tameOn, ch, nc, n, [&] { res.reset(); }, [&] { res.process (ch, nc, n); });                                  // the learnt resonances (static / dynamic)
        if (tameMode == TameMode::spectral) { spec.setAmount (tameOn ? tameAmt : 0.0); spec.process (ch, nc, n); }   // runs either way: the same latency
        if (dl)   // delta listen: what Tame takes away (the voice before it, delayed by Tame's latency, minus after it)
        {
            const int L = (int) dlyBuf[0].size(), lat = tameMode == TameMode::spectral ? spec.latency() : 0;
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < nc; ++c)
                {
                    dlyBuf[c][(size_t) dlyPos] = pre[c][(size_t) i];
                    const float d = dlyBuf[c][(size_t) ((dlyPos - lat + L) % L)];
                    ch[c][i] = d - ch[c][i];
                }
                dlyPos = (dlyPos + 1) % L;
            }
            for (int k : { fDyn, fColor, fShelf, fDeEss, fPeak, fWidth, fSpace }) fades[(size_t) k] = -1.0;      // (not run while listening)
            level (gout0, gout);
            if (! goodOrSilent (ch, nc, n)) reset();
            return;
        }
        card (fDyn, dynOn, ch, nc, n, [&] { comp.reset(); }, [&] { comp.process (ch, nc, n); });
        grDb.store (dynOn ? comp.grDb.load() : 0.0f);
        const bool alone = cardsAlone || toneOn || dynOn;
        card (fColor, colorOn && alone, ch, nc, n, [&] { color.reset(); }, [&] { color.process (ch, nc, n); });                              // COLOR: harmonics, after the compressor
        card (fShelf, airOn, ch, nc, n, [] {}, [&] { for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) ch[c][i] = (float) air.run (ch[c][i], c); });
        card (fDeEss, tameOn, ch, nc, n, [&] { des.reset(); }, [&] { des.process (ch, nc, n); });
        card (fPeak, dynOn && lv && learntNow.peakDb < 0.0, ch, nc, n, [&] { pkEnv = pkGr = 0; }, [&]
        {
            const double thr = learntNow.peakDb, knee = 3.0;
            const double a = 1.0 - std::exp (-1.0 / (0.0003 * sr)), r = 1.0 - std::exp (-1.0 / (0.015 * sr));
            for (int i = 0; i < n; ++i)
            {
                double pk = 0; for (int c = 0; c < nc; ++c) pk = std::max (pk, (double) std::abs (ch[c][i]));
                pkEnv = std::max (pk, pkEnv * (1.0 - r));                                  // peak hold with release
                const double lvl = 20.0 * std::log10 (pkEnv + 1e-12), over = lvl - thr;
                const double want = over <= -knee ? 0.0 : over >= knee ? over : (over + knee) * (over + knee) / (4.0 * knee);
                pkGr += (want - pkGr) * (want > pkGr ? a : r);
                const float g = (float) std::pow (10.0, -pkGr / 20.0);
                for (int c = 0; c < nc; ++c) ch[c][i] *= g;
            }
        });
        // AIR: width and the mono-safe doubler (stereo only)
        card (fWidth, dblRuns, ch, nc, n, [] {}, [&]
        {
            const int L = (int) dbuf.size(); const bool coming = dblRuns && rise (fWidth, 0) < 1.0;
            const double w = std::clamp (widthPct_, 0.0, 200.0) / 100.0, dg = std::clamp (doublerPct_, 0.0, 100.0) / 100.0 * 0.11;
            const double base1 = std::clamp (spreadMs_, 2.0, 40.0) * 0.001 * sr, base2 = base1 * 1.37, dep = 0.0006 * sr;
            const double i1 = 2 * M_PI * 0.31 / sr, i2 = 2 * M_PI * 0.43 / sr;
            auto tap = [&] (double d) { double p = dpos - d; while (p < 0) p += L; const int a = (int) p; const double f = p - a; return dbuf[(size_t) (a % L)] * (1.0 - f) + dbuf[(size_t) ((a + 1) % L)] * f; };
            for (int i = 0; i < n; ++i)
            {
                const double l = ch[0][i], r = ch[1][i], m = 0.5 * (l + r);
                double s = 0.5 * (l - r) * w;
                dbuf[(size_t) dpos] = (float) (coming ? m * rise (fWidth, i) : m);
                if (dg > 0)
                {
                    lfo1 += i1; lfo2 += i2; if (lfo1 > 2 * M_PI) lfo1 -= 2 * M_PI; if (lfo2 > 2 * M_PI) lfo2 -= 2 * M_PI;
                    const double d1 = tap (base1 + dep * std::sin (lfo1)), d2 = tap (base2 + dep * std::sin (lfo2 + 1.0));
                    s += dg * dblHp.run (0.5 * (d1 - d2), 0);
                }
                s = sideHp.run (s, 0);
                dpos = (dpos + 1) % L;
                ch[0][i] = (float) (m + s); ch[1][i] = (float) (m - s);
            }
        });
        card (fSpace, spaceRuns, ch, nc, n, [] {}, [&]
        {
            const bool coming = rise (fSpace, 0) < 1.0;
            if (coming) for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) ch[c][i] *= (float) rise (fSpace, i);
            space.process (ch, nc, n);
            if (coming) for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) ch[c][i] += xf[c][(size_t) i] * (float) (1.0 - rise (fSpace, i));
        });           // SPACE: echo and reverb, in parallel
        level (gout0, gout);
        if (! goodOrSilent (ch, nc, n)) reset();
    }

    double MaxVoice::kEchoAutoDb = -14.0, MaxVoice::kReverbAutoDb = -12.0;   // SPACE at Intensity 50 % (tools may change them; see better.md)
    double MaxVoice::kOutLufs = -16.0;   // the voice out (user 2026-11-17: the reference sounds stronger; its loud voices end at -12 .. -15, ours were all at -18)
    double MaxVoice::kPeakOverLoudness = 8.0;   // measured: denser than the reference (peak over loudness 10.8 vs 11.2 dB), its loudness range kept over it (2.5 vs 2.3)

    MaxVoice::Learnt MaxVoice::learnTake (const float* x, int n, double rate, double p10, double intensityPct,
                                          const std::vector<float>& refDb, std::vector<float>& voiceDbOut)
    {
        Learnt l;
        if (x == nullptr || n < (int) (rate * 1.0) || rate <= 0) return l;
        const double lufs = voicelearn::loudnessFirst (x, n, rate, 1e9);
        if (lufs <= -70.0) return l;
        l.valid = true; l.trimDb = voicelearn::inputGainDb (lufs); l.lowCutHz = voicelearn::lowCutHz (p10);
        l.deessNormalDb = -6.0; l.outGainDb = 0.0;
        const int B = 4096;
        MaxVoice t; t.prepare (rate, B); t.setLearnt (l); t.setIntensity (intensityPct);
        auto runPart = [&] (std::vector<float>& y, bool toneStage, bool all)
        {
            t.reset();
            for (int i = 0; i < n; i += B)
            {
                const int k = std::min (B, n - i); float* ch[1] = { y.data() + i };
                if (all) { t.process (ch, 1, k); continue; }
                const float g = (float) std::pow (10.0, l.trimDb / 20.0);
                for (int j = 0; j < k; ++j) ch[0][j] *= g;
                t.eq.process (ch, 1, k);
                if (toneStage) t.tone.process (ch, 1, k);
            }
        };
        // 1. the voice spectrum, after the level and the low cut
        std::vector<float> y (x, x + n);
        runPart (y, false, false);
        t.match.learnStart (VoiceMatchEq::Learn::voice, rate);
        t.match.learnFeed (y.data(), n);
        if (! t.match.learnStop()) { l.valid = false; return l; }
        voiceDbOut = t.match.voiceDb();
        if ((int) refDb.size() == VoiceMatchEq::kGridN) t.match.setReferenceSpectrum (refDb);
        t.updateTone(); t.setIntensity (intensityPct);
        // 2. the resonances, on the voice after the tone match
        y.assign (x, x + n); runPart (y, true, false);
        l.numCuts = t.res.learn (y.data(), n, rate); t.res.learnNormals (y.data(), n, rate); l.cuts = t.res.cuts();
        t.mud.learn (y.data(), n, rate); l.mudHz = t.mud.hz(); l.mudNormDb = t.mud.normal();
        t.setLearnt (l); t.setIntensity (intensityPct);
        // 3. the de-esser's normal ratio, on the chain's own output with the de-esser not acting
        t.des.setAmount (0.0);
        y.assign (x, x + n); runPart (y, true, true);
        t.des.learn (y.data(), n, rate); l.deessNormalDb = t.des.normal();
        // 4. the peak stage's ceiling: kPeakOverLoudness dB over the chain's own loudness
        t.setLearnt (l); t.setIntensity (intensityPct);
        y.assign (x, x + n); runPart (y, true, true);
        {
            const double l0 = voicelearn::loudnessFirst (y.data(), n, rate, 1e9);
            if (l0 > -70.0) l.peakDb = std::min (-0.1, l0 + kPeakOverLoudness);
        }
        // 5. the output level: one target for every voice
        t.setLearnt (l); t.setIntensity (intensityPct);
        y.assign (x, x + n); runPart (y, true, true);
        const double lo = voicelearn::loudnessFirst (y.data(), n, rate, 1e9);
        l.outGainDb = lo > -70.0 ? std::clamp (kOutLufs - lo, -24.0, 24.0) : 0.0;
        return l;
    }
}
