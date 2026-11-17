#include "maxdsp/VoiceTune.h"
#include <algorithm>

namespace maxdsp
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr int kHannN = 4096;
        constexpr int kDecRing = 8192;
    }

    unsigned VoiceTune::keyMask (int root, bool minor)
    {
        static const int maj[] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[] = { 0, 2, 3, 5, 7, 8, 10 };
        unsigned m = 0; for (int i = 0; i < 7; ++i) m |= 1u << (((minor ? mnr[i] : maj[i]) + root) % 12);
        return m;
    }

    void VoiceTune::prepare (double sampleRate)
    {
        sr = sampleRate;
        L = (int) std::lround (0.036 * sr);
        B = 1; while (B < 4 * L + 8192) B <<= 1;
        hop = std::max (64, (int) std::lround (256.0 * sr / 48000.0));
        for (auto& b : buf) b.assign ((size_t) B, 0.0f);
        for (auto& a : acc) a.assign ((size_t) B, 0.0f);
        dec.assign ((size_t) kDecRing, 0.0f);
        hann.resize (kHannN + 1);
        for (int k = 0; k <= kHannN; ++k) hann[(size_t) k] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * k / kHannN));
        // the detector's anti-alias low-pass: two 2nd-order Butterworths at 2.5 kHz, then every D-th sample
        const int D = std::max (1, (int) std::lround (sr / 12000.0));
        auto lp = [this] (Bq& b, double hz)
        {
            const double K = std::tan (kPi * hz / sr), q = 0.7071067811865476, a0 = 1.0 + K / q + K * K;
            b.b0 = K * K / a0; b.b1 = 2.0 * K * K / a0; b.b2 = K * K / a0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0;
        };
        lp (lp1, 2500.0); lp (lp2, 2500.0);
        W = std::max (64, (int) std::lround (0.030 * sr / D));
        yinD.assign ((size_t) (W + (int) (sr / D / 70.0) + 4), 0.0f);
        reset();
    }

    void VoiceTune::reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        for (auto& a : acc) std::fill (a.begin(), a.end(), 0.0f);
        std::fill (dec.begin(), dec.end(), 0.0f);
        lp1.z1 = lp1.z2 = lp2.z1 = lp2.z2 = 0; decPhase = 0; decN = 0; n = 0;
        f0 = 0; period = hop; voiced = false; centre = 0; lastTarget = -1; corr = 0; shiftCents = 0;
        mHead = 0; mCount = 0; lastMark = 0; ts = 0; wet = 0;
        sungN = 0; corrN = 0;
    }

    double VoiceTune::targetFor (double m)
    {
        // hysteresis: stay on the note held while the voice is within 0.6 semitone of it
        if (lastTarget >= 0 && std::abs (m - lastTarget) < 0.6 && (mask >> (((int) lastTarget % 12 + 12) % 12) & 1u)) return lastTarget;
        const int c = (int) std::lround (m); double best = c, bd = 1e9;
        for (int k = c - 7; k <= c + 7; ++k)
            if ((mask >> ((k % 12 + 12) % 12)) & 1u) { const double d = std::abs (k - m); if (d < bd) { bd = d; best = k; } }
        lastTarget = best;
        return best;
    }

    void VoiceTune::detect()
    {
        const int D = std::max (1, (int) std::lround (sr / 12000.0));
        const double dsr = sr / D, hopSec = hop / sr;
        const int tauMax = std::min ((int) (dsr / 70.0), (int) yinD.size() - W - 2), tauMin = std::max (2, (int) (dsr / 1000.0));
        const int N = W + tauMax;
        if (decN < N) return;
        // the window, newest last
        auto x = [this, N] (int j) { return dec[(size_t) ((decN - N + j) & (kDecRing - 1))]; };
        double e = 0; for (int j = 0; j < W; ++j) e += (double) x (j) * x (j);
        const double rms = std::sqrt (e / W);
        // YIN: the difference function, cumulative-mean normalised
        double run = 0; int best = -1; double bestV = 1e9;
        yinD[0] = 1.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double d = 0; for (int j = 0; j < W; ++j) { const double v = x (j) - x (j + tau); d += v * v; }
            run += d;
            const double cm = run > 0 ? d * tau / run : 1.0;
            yinD[(size_t) tau] = (float) cm;
        }
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (yinD[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < tauMax && yinD[(size_t) tau + 1] < yinD[(size_t) tau]) ++tau;
                best = tau; bestV = yinD[(size_t) tau]; break;
            }
        if (best < 0)   // no dip under the threshold: the deepest one, if it is clear enough
            for (int tau = tauMin; tau < tauMax; ++tau) if (yinD[(size_t) tau] < bestV) { bestV = yinD[(size_t) tau]; best = tau; }
        const bool v = best > 0 && bestV < 0.2 && rms > std::pow (10.0, -55.0 / 20.0);
        if (v)
        {
            double t = best;
            if (best > 1 && best + 1 <= tauMax)
            {
                const double a = yinD[(size_t) best - 1], b = yinD[(size_t) best], c = yinD[(size_t) best + 1], den = a - 2 * b + c;
                if (std::abs (den) > 1e-12) t += 0.5 * (a - c) / den;
            }
            f0 = dsr / t; period = std::clamp (sr / f0, 16.0, (double) L * 0.38);
            const double sung = 69.0 + 12.0 * std::log2 (f0 / 440.0);
            if (! voiced || std::abs (sung - centre) > 3.0) { centre = sung; lastTarget = -1; }
            centre += (sung - centre) * (1.0 - std::exp (-hopSec / 0.08));
            const double target = targetFor (centre);
            const double want = target - centre;
            corr += (want - corr) * (speedMs <= 0.5 ? 1.0 : 1.0 - std::exp (-hopSec / (speedMs * 0.001)));
            const double keep = keepVibrato ? 1.0 : std::clamp (humanize, 0.0, 100.0) / 100.0;
            const double shift = std::clamp (amount, 0.0, 100.0) / 100.0 * (corr - (1.0 - keep) * (sung - centre));
            shiftCents = shift * 100.0;
            sungN.store ((float) sung); corrN.store ((float) (sung + shift));
            const int pc = (((int) std::lround (sung)) % 12 + 12) % 12;
            pcs[(size_t) pc].store (pcs[(size_t) pc].load() + (float) hopSec);
        }
        else
        {
            shiftCents *= 0.7; corr *= 0.7;
            sungN.store (0); corrN.store (0);
        }
        voiced = v;
        const int h = hpos.load();
        hs[(size_t) (h % kHist)].store (v ? sungN.load() : 0.0f); hc[(size_t) (h % kHist)].store (v ? corrN.load() : 0.0f);
        hpos.store ((h + 1) % kHist);
    }

    void VoiceTune::process (float* const* ch, int numChannels, int numSamples)
    {
        nc = std::clamp (numChannels, 1, 2);
        const int D = std::max (1, (int) std::lround (sr / 12000.0));
        const long long M = B - 1;
        const double wetA = 1.0 - std::exp (-1.0 / (0.010 * sr));
        for (int i = 0; i < numSamples; ++i)
        {
            float mono = 0;
            for (int c = 0; c < nc; ++c) { buf[(size_t) c][(size_t) (n & M)] = ch[c][i]; mono += ch[c][i]; }
            mono /= (float) nc;
            const double y = lp2.run (lp1.run (mono));
            if (++decPhase >= D) { decPhase = 0; dec[(size_t) (decN & (kDecRing - 1))] = (float) y; ++decN; }
            ++n;
            if (n % hop == 0) detect();

            // analysis marks: one period apart, each on the biggest peak near where the period says
            auto addMark = [this] (double p, double per) { mPos[(size_t) mHead] = p; mPer[(size_t) mHead] = per; mHead = (mHead + 1) % kMarks; mCount = std::min (mCount + 1, kMarks); lastMark = p; };
            if (voiced)
            {
                const double P = period;
                if ((double) n - lastMark > 3 * P) addMark ((double) n - 2 * P, P);
                while ((double) (n - 1) > lastMark + 1.25 * P)
                {
                    const long long a = (long long) (lastMark + 0.75 * P), b = (long long) (lastMark + 1.25 * P);
                    auto sum = [this] (long long j) { float s = 0; for (int c = 0; c < nc; ++c) s += in (j, c); return s; };
                    long long bi = a; float bv = -1e9f;
                    for (long long j = a; j <= b; ++j) { const float s = sum (j); if (s > bv) { bv = s; bi = j; } }
                    // the peak to a fraction of a sample (parabola), so the grains line up exactly
                    const double y0 = sum (bi - 1), y1 = bv, y2 = sum (bi + 1), den = y0 - 2 * y1 + y2;
                    const double fr = std::abs (den) > 1e-12 ? std::clamp (0.5 * (y0 - y2) / den, -0.5, 0.5) : 0.0;
                    addMark ((double) bi + fr, P);
                }
            }
            else while (lastMark + hop <= (double) (n - 1)) addMark (lastMark + hop, (double) hop);

            // synthesis: grains laid at the corrected period, generated just before they are heard
            const long long t = n - 1 - L;
            if (t < 0) { for (int c = 0; c < nc; ++c) ch[c][i] = 0.0f; continue; }
            if (ts < (double) t) ts = (double) t;
            const double r = std::pow (2.0, shiftCents / 1200.0);
            int guard = 0;
            while (mCount > 0 && guard++ < 8)
            {
                // the mark nearest ts (marks are in time order; scan back from the newest)
                int k = (mHead - 1 + kMarks) % kMarks, bestK = k; double bd = std::abs (mPos[(size_t) k] - ts);
                for (int s = 1; s < mCount; ++s)
                {
                    const int q = (mHead - 1 - s + 2 * kMarks) % kMarks; const double d = std::abs (mPos[(size_t) q] - ts);
                    if (d < bd) { bd = d; bestK = q; }
                    if (mPos[(size_t) q] < ts - 4096) break;
                }
                const double P = mPer[(size_t) bestK];
                if (ts > (double) t + 1.0 + P) break;          // not yet
                double m = mPos[(size_t) bestK];
                const double rr = voiced ? r : 1.0;
                const double Ph = keepFormant ? P : P / rr;
                const int h = (int) std::ceil (Ph);
                const double sc = keepFormant ? 1.0 : rr;
                if (m + h * sc + 2 > (double) (n - 1)) m = (double) (n - 3) - h * sc;   // the input is not there yet: the latest it can be
                const long long o0 = (long long) std::ceil (ts - Ph), o1 = (long long) std::floor (ts + Ph);
                for (long long o = std::max (o0, t); o <= o1; ++o)
                {
                    const double jf = (double) o - ts, ph = (jf + Ph) / (2.0 * Ph); if (ph < 0 || ph >= 1) continue;
                    const float w = hann[(size_t) (ph * kHannN)];
                    for (int c = 0; c < nc; ++c) acc[(size_t) c][(size_t) (o & M)] += w * inF (m + jf * sc, c);
                }
                ts += std::max (16.0, P / rr);
            }
            wet += ((voiced && amount > 0.0 ? 1.0 : 0.0) - wet) * wetA;
            for (int c = 0; c < nc; ++c)
            {
                float& a = acc[(size_t) c][(size_t) (t & M)];
                const float d = in (t, c);
                ch[c][i] = (float) (d + (a - d) * wet);
                a = 0.0f;
            }
        }
    }
}
