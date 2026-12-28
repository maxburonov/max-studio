// Max Match (376): the chain and its fit - see the header.
#include "maxdsp/MaxMatch.h"
#include "maxdsp/MaxVoice.h"      // VoiceMatchEq::gridHz: the tone grid
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace maxdsp
{
    namespace
    {
        const double kPi = 3.14159265358979323846, kBellQ = 2.2;
        double toneGridHz (int i) { return VoiceMatchEq::gridHz (i); }
    }

    double MaxMatch::eqHz (int i) { return 63.0 * std::pow (2.0, 0.5 * i); }

    MaxMatch::Bq MaxMatch::bell (double hz, double db, double sr)
    {
        Bq b; const double f = std::min (hz, 0.45 * sr), A = std::pow (10.0, db / 40.0), w = 2 * kPi * f / sr, al = std::sin (w) / (2 * kBellQ), a0 = 1 + al / A;
        b.b0 = (1 + al * A) / a0; b.b1 = -2 * std::cos (w) / a0; b.b2 = (1 - al * A) / a0; b.a1 = b.b1; b.a2 = (1 - al / A) / a0; return b;
    }
    double MaxMatch::bellDb (const Bq& b, double hz, double sr)
    {
        const double w = 2 * kPi * hz / sr, c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        const double nr = b.b0 + b.b1 * c1 + b.b2 * c2, ni = -(b.b1 * s1 + b.b2 * s2), dr = 1 + b.a1 * c1 + b.a2 * c2, di = -(b.a1 * s1 + b.a2 * s2);
        return 10.0 * std::log10 ((nr * nr + ni * ni) / (dr * dr + di * di) + 1e-30);
    }

    std::array<double, MaxMatch::kEq> MaxMatch::solveEq (const std::array<double, kEq>& want, double sr)
    {
        // neighbouring bells overlap: the gains are moved until the sum of all bells is the wanted value at every centre
        std::array<double, kEq> g {}; std::array<bool, kEq> in {};
        for (int i = 0; i < kEq; ++i) in[(size_t) i] = eqHz (i) < 0.45 * sr;
        for (int it = 0; it < 60; ++it)
            for (int i = 0; i < kEq; ++i)
            {
                if (! in[(size_t) i]) continue;
                double sum = 0; for (int k = 0; k < kEq; ++k) if (in[(size_t) k] && g[(size_t) k] != 0.0) sum += bellDb (bell (eqHz (k), g[(size_t) k], sr), eqHz (i), sr);
                g[(size_t) i] = std::clamp (g[(size_t) i] + 0.6 * (std::clamp (want[(size_t) i], -12.0, 12.0) - sum), -12.0, 12.0);
            }
        return g;
    }

    std::string MaxMatch::Settings::toText() const
    {
        std::ostringstream o; o.precision (6);
        o << "v=1;valid=" << (valid ? 1 : 0) << ";eq=";
        for (int i = 0; i < kEq; ++i) o << (i ? "," : "") << eqDb[(size_t) i];
        o << ";compOn=" << (compOn ? 1 : 0) << ";compThr=" << compThrDb << ";peakOn=" << (peakOn ? 1 : 0) << ";peak=" << peakDb
          << ";deess=" << deessPct << ";deessNormal=" << deessNormalDb << ";echoMs=" << echoMs << ";echoDb=" << echoDb << ";echoFb=" << echoFbPct
          << ";room=" << room << ";revDecay=" << revDecay << ";revPre=" << revPreMs << ";revDb=" << revDb << ";side=" << sideDb << ";out=" << outDb << ";";
        return o.str();
    }
    MaxMatch::Settings MaxMatch::Settings::fromText (const std::string& s)
    {
        Settings r; size_t pos = 0;
        auto num = [] (const std::string& v, double fallback) { char* e = nullptr; const double d = std::strtod (v.c_str(), &e); return e != v.c_str() && std::isfinite (d) ? d : fallback; };
        while (pos < s.size())
        {
            const size_t semi = s.find (';', pos); if (semi == std::string::npos) break;
            const std::string kv = s.substr (pos, semi - pos); pos = semi + 1;
            const size_t eqs = kv.find ('='); if (eqs == std::string::npos) continue;
            const std::string k = kv.substr (0, eqs), v = kv.substr (eqs + 1);
            if (k == "valid") r.valid = num (v, 0) != 0;
            else if (k == "eq") { size_t p = 0; for (int i = 0; i < kEq && p <= v.size(); ++i) { const size_t c = std::min (v.find (',', p), v.size()); r.eqDb[(size_t) i] = std::clamp (num (v.substr (p, c - p), 0), -12.0, 12.0); p = c + 1; } }
            else if (k == "compOn") r.compOn = num (v, 0) != 0;
            else if (k == "compThr") r.compThrDb = std::clamp (num (v, 0), -80.0, 20.0);
            else if (k == "peakOn") r.peakOn = num (v, 0) != 0;
            else if (k == "peak") r.peakDb = std::clamp (num (v, 0), -80.0, 20.0);
            else if (k == "deess") r.deessPct = std::clamp (num (v, 0), 0.0, 150.0);
            else if (k == "deessNormal") r.deessNormalDb = std::clamp (num (v, -12), -60.0, 0.0);
            else if (k == "echoMs") r.echoMs = std::clamp (num (v, 0), 0.0, 2000.0);
            else if (k == "echoDb") r.echoDb = std::clamp (num (v, -100), -100.0, 6.0);
            else if (k == "echoFb") r.echoFbPct = std::clamp (num (v, 0), 0.0, 90.0);
            else if (k == "room") r.room = std::clamp ((int) num (v, 1), 0, 3);
            else if (k == "revDecay") r.revDecay = std::clamp (num (v, 1.5), 0.2, 12.0);
            else if (k == "revPre") r.revPreMs = std::clamp (num (v, 20), 0.0, 250.0);
            else if (k == "revDb") r.revDb = std::clamp (num (v, -100), -100.0, 12.0);
            else if (k == "side") r.sideDb = std::clamp (num (v, 0), -24.0, 24.0);
            else if (k == "out") r.outDb = std::clamp (num (v, 0), -36.0, 36.0);
        }
        return r;
    }

    void MaxMatch::prepare (double sampleRate)
    {
        sr = sampleRate; comp.prepare (sr); des.prepare (sr); space.prepare (sr);
        dly.assign ((size_t) (2.05 * sr) + 8, 0.0f);
        const double q = 0.7071067811865476;
        auto pass = [&] (bool high, double hz)
        {
            Bq b; const double K = std::tan (kPi * std::min (hz, 0.45 * sr) / sr), a0 = 1.0 + K / q + K * K;
            if (high) { b.b0 = 1.0 / a0; b.b1 = -2.0 / a0; b.b2 = 1.0 / a0; } else { b.b0 = K * K / a0; b.b1 = 2.0 * K * K / a0; b.b2 = K * K / a0; }
            b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0; return b;
        };
        dHp = pass (true, 200.0); dLp = pass (false, 7000.0);
        set (st); reset();
    }

    void MaxMatch::set (const Settings& s)
    {
        st = s;
        for (int i = 0; i < kEq; ++i)
        {
            const bool use = std::abs (st.eqDb[(size_t) i]) > 0.01 && eqHz (i) < 0.45 * sr;
            const Bq b = use ? bell (eqHz (i), st.eqDb[(size_t) i], sr) : Bq();
            auto& d = eq[(size_t) i]; d.b0 = b.b0; d.b1 = b.b1; d.b2 = b.b2; d.a1 = b.a1; d.a2 = b.a2;      // (the state kept)
            eqUsed[(size_t) i] = use;
        }
        CompModel::Params p; p.thresholdDb = st.compThrDb; p.ratio = 4.0; p.kneeDb = 8.0; p.attackMs = 5.0; p.releaseMs = 140.0; p.rmsMs = 5.0;
        comp.set (p);
        des.setNormal (st.deessNormalDb); des.setAmount (st.deessPct);
        space.setEcho (VoiceSpace::Note::quarter, false, 0.0, -100.0); space.setDuck (0.0);
        space.setReverb ((VoiceSpace::Room) std::clamp (st.room, 0, 3), st.revDecay, st.revPreMs, st.revDb);
    }

    void MaxMatch::reset()
    {
        for (auto& b : eq) b.clear();
        comp.reset(); des.reset(); space.reset(); pkG = 1.0;
        std::fill (dly.begin(), dly.end(), 0.0f); dPos = 0; dHp.clear(); dLp.clear();
    }

    double MaxMatch::eqCurveDb (double hz) const
    {
        double d = 0; for (int i = 0; i < kEq; ++i) if (eqUsed[(size_t) i]) d += bellDb (eq[(size_t) i], hz, sr);
        return d;
    }

    void MaxMatch::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0 || dly.empty()) return;
        const int nc = std::min (numChannels, 2);
        const bool echoOn = st.echoMs > 0.0 && st.echoDb > -80.0, revOn = st.revDb > -80.0;
        const double echoG = echoOn ? std::pow (10.0, st.echoDb / 20.0) : 0.0, fb = std::clamp (st.echoFbPct, 0.0, 90.0) / 100.0;
        const int dLen = (int) dly.size(), dSamples = std::clamp ((int) std::lround (st.echoMs * 0.001 * sr), 1, dLen - 2);
        const double pkCeil = std::pow (10.0, st.peakDb / 20.0), pkAtt = 1.0 - std::exp (-1.0 / (0.0001 * sr)), pkRel = 1.0 - std::exp (-1.0 / (0.015 * sr));
        const double side = std::pow (10.0, st.sideDb / 20.0), out = std::pow (10.0, st.outDb / 20.0);
        std::array<float, 256> wet {};
        for (int start = 0; start < numSamples; start += 256)
        {
            const int n = std::min (256, numSamples - start);
            float* c2[2] = { ch[0] + start, nc > 1 ? ch[1] + start : nullptr };
            for (int i = 0; i < kEq; ++i)
                if (eqUsed[(size_t) i]) for (int c = 0; c < nc; ++c) for (int k = 0; k < n; ++k) c2[c][k] = (float) eq[(size_t) i].run (c2[c][k], c);
            if (st.compOn) comp.process (c2, nc, n);
            if (st.peakOn)
                for (int k = 0; k < n; ++k)
                {
                    const double a = std::max (std::abs ((double) c2[0][k]), nc > 1 ? std::abs ((double) c2[1][k]) : 0.0), want = a > pkCeil ? pkCeil / a : 1.0;
                    pkG += (want - pkG) * (want < pkG ? pkAtt : pkRel);
                    for (int c = 0; c < nc; ++c) c2[c][k] = (float) (c2[c][k] * pkG);
                }
            if (st.deessPct > 0.0) des.process (c2, nc, n);
            // the delay and the reverb both hear the treated voice and are added beside it
            if (echoOn)
                for (int k = 0; k < n; ++k)
                {
                    const double m = nc > 1 ? 0.5 * ((double) c2[0][k] + c2[1][k]) : c2[0][k];
                    int rp = dPos - dSamples; if (rp < 0) rp += dLen;
                    const double back = dly[(size_t) rp];
                    dly[(size_t) dPos] = (float) (dLp.run (dHp.run (m, 0), 0) + fb * dLp.run (dHp.run (back, 1), 1));
                    dPos = (dPos + 1) % dLen; wet[(size_t) k] = (float) (echoG * back);
                }
            if (revOn) space.process (c2, nc, n);
            for (int k = 0; k < n; ++k)
            {
                double l = c2[0][k] + (echoOn ? wet[(size_t) k] : 0.0f), r = nc > 1 ? c2[1][k] + (echoOn ? wet[(size_t) k] : 0.0f) : l;
                if (nc > 1 && side != 1.0) { const double m = 0.5 * (l + r), s = 0.5 * (l - r) * side; l = m + s; r = m - s; }
                c2[0][k] = (float) (l * out); if (nc > 1) c2[1][k] = (float) (r * out);
            }
        }
    }

    double MaxMatch::toneDifference (const VoicePortrait& a, const VoicePortrait& b)
    {
        if ((int) a.toneDb.size() != VoicePortrait::kToneN || (int) b.toneDb.size() != VoicePortrait::kToneN) return 0.0;
        double s = 0; int n = 0;
        for (int i = 0; i < VoicePortrait::kToneN; ++i) { const double f = toneGridHz (i); if (f >= 100.0 && f <= 12000.0) { const double d = a.toneDb[(size_t) i] - b.toneDb[(size_t) i]; s += d * d; ++n; } }
        return n > 0 ? std::sqrt (s / n) : 0.0;
    }

    MaxMatch::Fit MaxMatch::fit (const float* left, const float* right, int numSamples, double rate, const VoicePortrait& target,
                                 const std::function<bool (double)>& progress)
    {
        Fit f; f.target = target;
        if (left == nullptr || numSamples <= 0 || rate < 16000.0 || ! target.valid || (int) target.toneDb.size() != VoicePortrait::kToneN) return f;
        const bool stereoIn = right != nullptr && right != left;

        // ---- the part of the take to fit on: the 60 s with the most sound ----
        int from = 0, n = numSamples; const int maxN = (int) (60.0 * rate);
        if (numSamples > maxN)
        {
            const int hop = (int) rate; std::vector<double> e; for (int s = 0; s + hop <= numSamples; s += hop) { double a = 0; for (int i = s; i < s + hop; ++i) a += (double) left[i] * left[i]; e.push_back (a); }
            double best = -1, run = 0; int bestAt = 0;
            for (int i = 0; i < (int) e.size(); ++i) { run += e[(size_t) i]; if (i >= 60) run -= e[(size_t) (i - 60)]; if (i >= 59 && run > best) { best = run; bestAt = i - 59; } }
            from = bestAt * hop; n = maxN;
        }
        std::vector<float> inL (left + from, left + from + n), inR (stereoIn ? std::vector<float> (right + from, right + from + n) : inL), L ((size_t) n), R ((size_t) n);

        f.before = VoicePortrait::measure (inL.data(), stereoIn ? inR.data() : nullptr, n, rate);
        if (! f.before.valid) { f.notes.push_back ("Too little singing in this vocal to measure it."); return f; }
        f.toneBeforeDb = toneDifference (target, f.before);

        Settings s; s.valid = true; bool stopped = false; const double planned = 96.0;
        // our vocal through the chain as it is set now, measured the same way as the reference
        double work = 0;
        auto step = [&] (double cost) { work += cost; if (progress && ! progress (std::min (0.99, work / planned))) stopped = true; };
        auto render = [&]
        {
            MaxMatch m; m.prepare (rate); m.set (s);
            L = inL; R = inR; float* ch[2] = { L.data(), R.data() };
            for (int i = 0; i < n; i += 4096) { const int k = std::min (4096, n - i); m.process (ch, 2, k); ch[0] += k; ch[1] += k; }
            ++f.runs; step (0.7);
        };
        auto run = [&] (int parts) { render(); step (0.3); return VoicePortrait::measure (L.data(), R.data(), n, rate, parts); };
        // x between lo and hi so that value (x) meets the target; rising: value grows with x
        auto search = [&] (double lo, double hi, int steps, bool rising, double wanted, double& x, const std::function<double (const VoicePortrait&)>& value, int parts)
        {
            for (int i = 0; i < steps && ! stopped; ++i)
            {
                x = 0.5 * (lo + hi); const double v = value (run (parts));
                if ((v > wanted) == rising) hi = x; else lo = x;
            }
            x = 0.5 * (lo + hi);
        };
        // the tone: the bells' wanted values follow what is still missing on the chain's own output
        std::array<double, kEq> want {}, limited {};
        auto toneStep = [&] (const VoicePortrait& now, double share)
        {
            if ((int) now.toneDb.size() != VoicePortrait::kToneN) return;
            limited.fill (0.0);
            for (int b = 0; b < kEq; ++b)
            {
                double sum = 0, w = 0;
                for (int i = 0; i < VoicePortrait::kToneN; ++i)
                {
                    const double d = std::log2 (toneGridHz (i) / eqHz (b)) / 0.25, g = std::exp (-0.5 * d * d);      // +-1/4 octave
                    sum += g * (target.toneDb[(size_t) i] - now.toneDb[(size_t) i]); w += g;
                }
                // how far a band may go. Under 100 Hz a separated stem holds what is left of the bass and the kick: never boosted.
                // 100 - 400 Hz follows the singer's own notes (a lower voice has more there): boosted a little only. Over 12 kHz
                // a stem or an mp3 may simply end: +-6 dB
                const double hz = eqHz (b), up = hz < 100.0 ? 0.0 : hz < 200.0 ? 3.0 : hz < 400.0 ? 6.0 : hz > 12000.0 ? 6.0 : 12.0, down = hz > 12000.0 ? -6.0 : -12.0;
                const double asked = want[(size_t) b] + share * sum / w;
                if (asked > up + 0.01 || asked < down - 0.01) limited[(size_t) b] = asked;
                want[(size_t) b] = std::clamp (asked, down, up);
            }
            s.eqDb = solveEq (want, rate);
        };

        // ---- round 1: each part in the chain's order ----
        toneStep (f.before, 1.0);
        VoicePortrait now = run (VoicePortrait::core);
        auto fitComp = [&] (int steps)
        {
            s.compOn = false; now = run (VoicePortrait::core);
            if (now.spreadDb <= target.spreadDb + 0.3) return;
            s.compOn = true;
            search (now.levelDb - 36.0, now.levelDb + 20.0, steps, true, target.spreadDb, s.compThrDb, [] (const VoicePortrait& p) { return p.spreadDb; }, VoicePortrait::core);
        };
        auto fitPeak = [&] (int steps)
        {
            s.peakOn = false; now = run (VoicePortrait::core);
            if (now.peakDb <= target.peakDb + 2.0) return;
            s.peakOn = true;
            search (now.levelDb + target.peakDb - 10.0, now.levelDb + now.peakDb, steps, true, target.peakDb, s.peakDb, [] (const VoicePortrait& p) { return p.peakDb; }, VoicePortrait::core);
        };
        auto fitDeEss = [&] (int steps)
        {
            s.deessPct = 0.0; now = run (VoicePortrait::core);
            if (now.sibilanceDb <= target.sibilanceDb + 0.5) return;
            // the voice's normal top-band ratio, learnt on the chain's own output before the de-esser (the mid of L / R)
            std::vector<float> mono ((size_t) n); for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (L[(size_t) i] + R[(size_t) i]);
            VoiceDeEsser d; d.prepare (rate); d.learn (mono.data(), n, rate); const double normal = d.normal();
            // one control: the amount up to 150 %, then the normal ratio taken down up to 12 dB (the de-esser acts earlier)
            double u = 0;
            auto put = [&] (double v) { s.deessPct = 150.0 * std::min (1.0, 2.0 * v); s.deessNormalDb = normal - 12.0 * std::max (0.0, 2.0 * v - 1.0); };
            double lo = 0, hi = 1;
            for (int i = 0; i < steps && ! stopped; ++i) { u = 0.5 * (lo + hi); put (u); if (run (VoicePortrait::core).sibilanceDb > target.sibilanceDb) lo = u; else hi = u; }
            put (0.5 * (lo + hi));
        };
        auto fitEcho = [&] (int steps)
        {
            s.echoMs = 0; s.echoDb = -100; s.echoFbPct = 0;
            if (target.echoMs <= 0.0) return;
            s.echoMs = target.echoMs;
            s.echoFbPct = target.echoFeedbackDb > -60.0 ? std::clamp (100.0 * std::pow (10.0, target.echoFeedbackDb / 20.0), 0.0, 70.0) : 0.0;
            search (-40.0, 0.0, steps, true, target.echoDb, s.echoDb, [&] (const VoicePortrait& p) { return std::abs (p.echoMs - target.echoMs) < 3.0 ? p.echoDb : -100.0; }, VoicePortrait::echo);
        };
        // the tail is matched as a curve: the level after a phrase end on our result against the reference's (10 ms steps from
        // 100 ms on, over the time both have, nothing under -60 dB counted). A delay's repeats sit in both curves alike.
        // The reverb is added beside the voice, so one run gives its sound alone for a decay; its level is then only a mix.
        auto common = [&] (const VoicePortrait& p) { return (int) std::min ({ target.tailCurve.size(), p.tailCurve.size(), (size_t) 150 }); };
        auto tailError = [&] (const VoicePortrait& p, bool rms)          // rms: the curves' distance; else ours over the reference's (mean)
        {
            const int K = common (p); if (p.ends < 3 || K < 30) return rms ? 1000.0 : -60.0;
            double a = 0; for (int k = 10; k < K; ++k) { const double d = std::max (-60.0f, p.tailCurve[(size_t) k]) - std::max (-60.0f, target.tailCurve[(size_t) k]); a += rms ? d * d : d; }
            return rms ? std::sqrt (a / (K - 10)) : a / (K - 10);
        };
        const bool wantTail = target.ends >= 3 && (int) target.tailCurve.size() >= 30;
        std::vector<float> aL, aR, wL, wR;
        // the reverb's level for the decay set in s (searched between lo and hi dB): returns the curves' distance at the best level
        auto fitTailLevel = [&] (double lo, double hi, int steps, double& levelDb)
        {
            s.revDb = -100.0; render(); aL = L; aR = R;
            s.revDb = 0.0; render(); wL = L; wR = R;
            for (int i = 0; i < n; ++i) { wL[(size_t) i] -= aL[(size_t) i]; wR[(size_t) i] -= aR[(size_t) i]; }
            auto at = [&] (double db)
            {
                const float g = (float) std::pow (10.0, db / 20.0);
                for (int i = 0; i < n; ++i) { L[(size_t) i] = aL[(size_t) i] + g * wL[(size_t) i]; R[(size_t) i] = aR[(size_t) i] + g * wR[(size_t) i]; }
                step (0.3); return tailError (VoicePortrait::measure (L.data(), R.data(), n, rate, VoicePortrait::core), true);
            };
            const double gr = 0.6180339887; double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo), e1 = at (x1), e2 = at (x2);
            for (int i = 2; i < steps && ! stopped; ++i)
            {
                if (e1 < e2) { hi = x2; x2 = x1; e2 = e1; x1 = hi - gr * (hi - lo); e1 = at (x1); }
                else         { lo = x1; x1 = x2; e1 = e2; x2 = lo + gr * (hi - lo); e2 = at (x2); }
            }
            levelDb = e1 < e2 ? x1 : x2; return std::min (e1, e2);
        };
        auto roomFor = [] (double decay) { return decay < 0.7 ? 0 : decay < 1.6 ? 1 : 2; };
        auto fitTail = [&]
        {
            s.revDb = -100.0; now = run (VoicePortrait::core);
            if (! wantTail || now.ends < 3 || common (now) < 30) return false;
            if (tailError (now, false) > -1.5) return false;                // the reference's tail is no louder than ours as it is
            double best = 1.0e9, bestDecay = 1.2, bestDb = -100.0;
            for (double decay : { 0.3, 0.45, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6 })
            {
                if (stopped) break;
                s.revDecay = decay; s.room = roomFor (decay); double db = -100.0;
                const double e = fitTailLevel (-40.0, 3.0, 8, db);
                if (e < best) { best = e; bestDecay = decay; bestDb = db; }
            }
            s.revDecay = bestDecay; s.room = roomFor (bestDecay); s.revDb = bestDb;
            if (bestDb < -38.0) { s.revDb = -100.0; return false; }           // (the best is "none")
            return true;
        };

        fitComp (7); fitPeak (6); fitDeEss (6); fitEcho (6);
        const bool tailOn = fitTail();
        // ---- round 2: everything is on now, each part once more on the whole chain's output ----
        if (! stopped) toneStep (run (VoicePortrait::tone), 0.9);
        if (! stopped) fitComp (6);
        if (! stopped) fitPeak (5);
        if (s.echoMs > 0.0 && ! stopped) { const double c = s.echoDb; search (c - 4.0, c + 4.0, 4, true, target.echoDb, s.echoDb, [&] (const VoicePortrait& p) { return std::abs (p.echoMs - target.echoMs) < 3.0 ? p.echoDb : -100.0; }, VoicePortrait::echo); }
        if (tailOn && ! stopped) { double db = s.revDb; fitTailLevel (db - 4.0, db + 4.0, 5, db); s.revDb = db; }
        if (! stopped) toneStep (run (VoicePortrait::tone), 0.9);

        // ---- width, loudness, the result ----
        now = run (VoicePortrait::core);
        if (target.widthDb > -60.0 && now.widthDb > -90.0) s.sideDb = std::clamp (target.widthDb - now.widthDb, -12.0, 12.0);
        if (now.loudnessLufs > -70.0 && f.before.loudnessLufs > -70.0) s.outDb = std::clamp (f.before.loudnessLufs - now.loudnessLufs, -24.0, 24.0);
        f.after = run (VoicePortrait::all);
        if (stopped) return f;
        f.toneAfterDb = toneDifference (target, f.after);
        f.settings = s;

        // ---- what was not matched, in words ----
        auto num = [] (double v) { char b[32]; std::snprintf (b, sizeof b, "%.1f", v); return std::string (b); };
        if (target.spreadDb > f.before.spreadDb + 1.0) f.notes.push_back ("This vocal is already more even than the reference (" + num (f.before.spreadDb) + " dB against " + num (target.spreadDb) + " dB): it is not made less even.");
        if (target.sibilanceDb > f.after.sibilanceDb + 1.5) f.notes.push_back ("The reference has more \"s\" than this vocal (" + num (target.sibilanceDb - f.after.sibilanceDb) + " dB): it is not added.");
        if (wantTail && f.before.ends < 3) f.notes.push_back ("The reference has a reverb, but this vocal has too few phrase ends to measure a tail on: the reverb is left off.");
        if (! wantTail && target.ends < 3) f.notes.push_back ("The reference has too few clear phrase ends: its reverb could not be measured.");
        if (target.widthDb <= -60.0) f.notes.push_back ("The reference is mono (or its two sides are the same): there is no width to match.");
        if (target.widthDb > -60.0 && f.after.widthDb < -90.0) f.notes.push_back ("The reference is wide, but nothing in this chain's result is on the sides (no reverb): the width is not matched.");
        if (target.echoMs > 0.0 && std::abs (f.after.echoMs - target.echoMs) > 3.0) f.notes.push_back ("The reference's delay (" + num (target.echoMs) + " ms) was set but does not measure the same on the result.");
        for (int i = 0; i < kEq; ++i)
            if (limited[(size_t) i] != 0.0 && eqHz (i) >= 100.0)
                f.notes.push_back ("Tone around " + num (eqHz (i)) + " Hz: the reference differs by " + num (limited[(size_t) i]) + " dB, only " + num (want[(size_t) i]) + " dB is applied"
                                   + (eqHz (i) < 400.0 ? " (this low, the difference is mostly the singer's own notes)." : eqHz (i) > 12000.0 ? " (this high, a stem or an mp3 may simply end)." : "."));
        return f;
    }
}
