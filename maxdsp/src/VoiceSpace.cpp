#include "maxdsp/VoiceSpace.h"
#include <algorithm>

namespace maxdsp
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        // the 8 lines' lengths for the hall (ms, mutually prime-ish so the modes spread)
        constexpr double kLineMs[8] = { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
        constexpr double kOutL[8] = { 1, -1, 1, -1, 1, 1, -1, -1 }, kOutR[8] = { 1, 1, -1, -1, 1, -1, 1, -1 }, kIn[8] = { 1, -1, 1, 1, -1, 1, -1, -1 };
        inline float tap (const std::vector<float>& b, int pos, double d)
        {
            const int L = (int) b.size(); double p = pos - d; while (p < 0) p += L;
            const int a = (int) p; const double f = p - a;
            return (float) (b[(size_t) (a % L)] * (1.0 - f) + b[(size_t) ((a + 1) % L)] * f);
        }
    }

    VoiceSpace::Bq VoiceSpace::hp (double sr, double hz)
    {
        Bq b; const double K = std::tan (kPi * std::clamp (hz, 10.0, 0.45 * sr) / sr), q = 0.7071067811865476, a0 = 1.0 + K / q + K * K;
        b.b0 = 1.0 / a0; b.b1 = -2.0 / a0; b.b2 = 1.0 / a0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0; return b;
    }
    VoiceSpace::Bq VoiceSpace::lp (double sr, double hz)
    {
        Bq b; const double K = std::tan (kPi * std::clamp (hz, 10.0, 0.45 * sr) / sr), q = 0.7071067811865476, a0 = 1.0 + K / q + K * K;
        b.b0 = K * K / a0; b.b1 = 2.0 * K * K / a0; b.b2 = K * K / a0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0; return b;
    }

    void VoiceSpace::prepare (double sampleRate)
    {
        sr = sampleRate;
        eL.assign ((size_t) (2.2 * sr) + 8, 0.0f); eR.assign (eL.size(), 0.0f);
        pre.assign ((size_t) (0.26 * sr) + 8, 0.0f);
        for (auto& l : line) l.assign ((size_t) (0.16 * sr) + 16, 0.0f);
        designEchoFilter();
        rInHp = hp (sr, revLo); rInLp = lp (sr, std::min (revHi, 0.45 * sr));
        designReverb();
        reset();
    }

    void VoiceSpace::setEchoFilter (double lowHz, double highHz)
    {
        lowHz = std::clamp (lowHz, 20.0, 5000.0); highHz = std::clamp (highHz, std::max (lowHz * 1.5, 1000.0), 20000.0);
        if (std::abs (lowHz - echoLo) < 1e-6 && std::abs (highHz - echoHi) < 1e-6) return;
        echoLo = lowHz; echoHi = highHz; designEchoFilter();
    }
    void VoiceSpace::setReverbFilter (double lowHz, double highHz)
    {
        lowHz = std::clamp (lowHz, 20.0, 5000.0); highHz = std::clamp (highHz, std::max (lowHz * 1.5, 1000.0), 20000.0);
        if (std::abs (lowHz - revLo) < 1e-6 && std::abs (highHz - revHi) < 1e-6) return;
        revLo = lowHz; revHi = highHz;
        auto put = [] (Bq& d, const Bq& c) { d.b0 = c.b0; d.b1 = c.b1; d.b2 = c.b2; d.a1 = c.a1; d.a2 = c.a2; };
        put (rInHp, hp (sr, revLo)); put (rInLp, lp (sr, std::min (revHi, 0.45 * sr)));
    }
    void VoiceSpace::designEchoFilter()
    {
        auto put = [] (Bq& d, const Bq& c) { d.b0 = c.b0; d.b1 = c.b1; d.b2 = c.b2; d.a1 = c.a1; d.a2 = c.a2; };   // the state kept
        const Bq h = hp (sr, echoLo), l = lp (sr, std::min (echoHi, 0.45 * sr));
        for (int c = 0; c < 2; ++c) { put (eHp[c], h); put (eLp[c], l); }
        put (eInHp, h); put (eInLp, l);
    }

    void VoiceSpace::reset()
    {
        std::fill (eL.begin(), eL.end(), 0.0f); std::fill (eR.begin(), eR.end(), 0.0f); ePos = 0; eTime = echoSeconds() * sr;
        std::fill (pre.begin(), pre.end(), 0.0f); prePos = 0;
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        lPos.fill (0); lpz.fill (0.0); lfo = 0; env = 0; duckG = 1.0;
        for (Bq* b : { &eHp[0], &eHp[1], &eLp[0], &eLp[1], &eInHp, &eInLp, &rInHp, &rInLp }) b->clear();
    }

    void VoiceSpace::setReverb (Room r, double decaySec, double preDelayMs, double levelDb)
    {
        const bool redesign = r != room || std::abs (decaySec - decay) > 1e-9;
        room = r; decay = std::clamp (decaySec, 0.2, 12.0); preMs = std::clamp (preDelayMs, 0.0, 250.0); revDb = levelDb;
        if (redesign) designReverb();
    }

    void VoiceSpace::designReverb()
    {
        // room: small and bright-ish; plate: dense and bright; hall: the default; lush: big, darker, more motion
        static const double size[4] = { 0.38, 0.55, 1.0, 1.35 }, top[4] = { 6000.0, 9500.0, 7000.0, 5200.0 }, mod[4] = { 0.10, 0.15, 0.30, 0.80 };
        const int r = (int) room;
        dampCoef = std::exp (-2.0 * kPi * top[r] / sr);
        // the level: Reverb 0 dB = the reverb as loud as a steady voice (measured at 1.8 s per room; longer decays build more)
        static const double lvl[4] = { -0.9, 0.2, 2.5, 3.7 };
        roomGain = std::pow (10.0, lvl[r] / 20.0);
        // Decay is the mid-frequency RT60: the damping's own loss at 1 kHz is given back per pass
        const double w = 2.0 * kPi * 1000.0 / sr, re = 1.0 - dampCoef * std::cos (w), im = dampCoef * std::sin (w);
        const double h1k = (1.0 - dampCoef) / std::sqrt (re * re + im * im);
        for (int i = 0; i < N; ++i)
        {
            len[(size_t) i] = kLineMs[i] * 0.001 * size[r] * sr;
            gain[(size_t) i] = std::min (0.9995, std::pow (10.0, -3.0 * len[(size_t) i] / (decay * sr)) / h1k);
        }
        modDepth = mod[r] * 0.001 * sr;
    }

    double VoiceSpace::echoSeconds() const
    {
        const double beat = 60.0 / (synced ? tempo : 120.0);
        const double f = note == Note::quarter ? 1.0 : note == Note::eighthDotted ? 0.75 : 0.5;
        return std::min (2.0, beat * f);
    }

    void VoiceSpace::process (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        const double gE = echoDb <= -79.0 ? 0.0 : std::pow (10.0, echoDb / 20.0), gR = revDb <= -79.0 ? 0.0 : std::pow (10.0, revDb / 20.0);
        const double fbG = std::clamp (fb, 0.0, 100.0) / 100.0 * 0.95;
        const double T = std::clamp (echoSeconds() * sr, 1.0, (double) eL.size() - 4.0);
        const double pd = std::max (1.0, preMs * 0.001 * sr);
        const double atk = 1.0 - std::exp (-1.0 / (0.005 * sr)), rel = std::exp (-1.0 / (0.15 * sr)), dsm = 1.0 - std::exp (-1.0 / (0.03 * sr));
        const double lfoInc = 2.0 * kPi * 0.23 / sr, inj = 0.35, outS = 0.5;
        const int LL = (int) line[0].size();
        double pkE = 0, pkR = 0;
        for (int i = 0; i < n; ++i)
        {
            const double l = ch[0][i], r = nc > 1 ? ch[1][i] : l, m = 0.5 * (l + r);
            // duck: the wet comes down while the voice is loud (-40 .. -20 dBFS: 0 .. full)
            const double a = std::abs (m); env = a > env ? env + (a - env) * atk : env * rel;
            const double vDb = 20.0 * std::log10 (env + 1e-9);
            const double want = std::pow (10.0, -12.0 * std::clamp (duck, 0.0, 100.0) / 100.0 * std::clamp ((vDb + 40.0) / 20.0, 0.0, 1.0) / 20.0);
            duckG += (want - duckG) * dsm;
            // echo (ping-pong)
            eTime += (T - eTime) * 0.0005;
            const double rl = tap (eL, ePos, eTime), rr = tap (eR, ePos, eTime);
            eL[(size_t) ePos] = (float) (eInLp.run (eInHp.run (m)) + fbG * eLp[1].run (eHp[1].run (rr)));
            eR[(size_t) ePos] = (float) (fbG * eLp[0].run (eHp[0].run (rl)));
            ePos = (ePos + 1) % (int) eL.size();
            // reverb
            pre[(size_t) prePos] = (float) rInLp.run (rInHp.run (m));
            const double u = tap (pre, prePos, pd) * inj;
            prePos = (prePos + 1) % (int) pre.size();
            lfo += lfoInc; if (lfo > 2 * kPi) lfo -= 2 * kPi;
            std::array<double, N> y {}, d {};
            double sum = 0;
            for (int k = 0; k < N; ++k)
            {
                double dl = len[(size_t) k];
                if (k == 1 || k == 4 || k == 6) dl += modDepth * (1.0 + std::sin (lfo + k * 1.7));
                y[(size_t) k] = tap (line[(size_t) k], lPos[(size_t) k], dl);
                lpz[(size_t) k] = (1.0 - dampCoef) * y[(size_t) k] + dampCoef * lpz[(size_t) k];
                d[(size_t) k] = lpz[(size_t) k]; sum += d[(size_t) k];
            }
            sum *= 2.0 / N;
            double oL = 0, oR = 0;
            for (int k = 0; k < N; ++k)
            {
                line[(size_t) k][(size_t) lPos[(size_t) k]] = (float) (u * kIn[k] + gain[(size_t) k] * (d[(size_t) k] - sum));
                lPos[(size_t) k] = (lPos[(size_t) k] + 1) % LL;
                oL += y[(size_t) k] * kOutL[k]; oR += y[(size_t) k] * kOutR[k];
            }
            const double wE = gE * duckG, wR = gR * duckG * outS * roomGain;
            const double eOutL = rl * wE, eOutR = rr * wE, rOutL = oL * wR, rOutR = oR * wR;
            pkE = std::max (pkE, std::max (std::abs (eOutL), std::abs (eOutR)));
            pkR = std::max (pkR, std::max (std::abs (rOutL), std::abs (rOutR)));
            if (nc > 1) { ch[0][i] = (float) (l + eOutL + rOutL); ch[1][i] = (float) (r + eOutR + rOutR); }
            else ch[0][i] = (float) (l + 0.5 * (eOutL + eOutR) + 0.5 * (rOutL + rOutR));
        }
        echoNow.store ((float) (20.0 * std::log10 (pkE + 1e-9)), std::memory_order_relaxed);
        revNow.store ((float) (20.0 * std::log10 (pkR + 1e-9)), std::memory_order_relaxed);
        duckNow.store ((float) (20.0 * std::log10 (duckG)), std::memory_order_relaxed);
    }
}
