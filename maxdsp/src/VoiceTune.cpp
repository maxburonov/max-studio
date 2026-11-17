#include "maxdsp/VoiceTune.h"
#ifdef TUNE_DEBUG
#include <cstdio>
#endif
#include <algorithm>

namespace maxdsp
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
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
        Pmax = (int) std::ceil (sr / 75.0);
        // room for half a period each way, a crossfade, and 7 ms more: the pitch of a moment is known only once the
        // detector's window has passed it (without it the correction came a few ms late: 7.0 cents off -> 3.8 measured)
        L = (int) std::ceil (0.5 * Pmax + 0.006 * sr + 0.5 * Pmax + 64 + 0.007 * sr);
        centsA = 1.0 - std::exp (-1.0 / (0.002 * sr));
        B = 1; while (B < 4 * L + 8192) B <<= 1;
        hop = std::max (64, (int) std::lround (256.0 * sr / 48000.0));
        for (auto& b : buf) b.assign ((size_t) B, 0.0f);
        dec.assign ((size_t) kDecRing, 0.0f);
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

    VoiceTune::Ctl VoiceTune::ctlAt (double q) const
    {
        // the newest decision made for a time at or before q (the oldest one if q is earlier than all)
        Ctl best { 0, false, 0.0 }; bool found = false;
        for (int s = 0; s < ctlCount; ++s)
        {
            const auto& c = ctl[(size_t) ((ctlHead - 1 - s + 2 * kCtl) % kCtl)];
            best = c; if ((double) c.when <= q) { found = true; break; }
        }
        return found || ctlCount > 0 ? best : Ctl { 0, false, 0.0 };
    }

    void VoiceTune::reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        std::fill (dec.begin(), dec.end(), 0.0f);
        lp1.z1 = lp1.z2 = lp2.z1 = lp2.z2 = 0; decPhase = 0; decN = 0; n = 0;
        f0 = 0; period = hop; voiced = false; onRun = offRun = jumpRun = 0; ctlHead = ctlCount = 0; centre = 0; recN = recHead = 0; awayRun = slideRun = 0; lastTarget = -1; corr = 0; shiftCents = 0;
        rp = -1; rp2 = 0; fade = -1; cents = 0; prevSung = 0;
        sungN = 0; corrN = 0;
    }

    double VoiceTune::targetFor (double m) const
    {
        const int c = (int) std::lround (m); double best = c, bd = 1e9;
        for (int k = c - 7; k <= c + 7; ++k)
            if ((mask >> ((k % 12 + 12) % 12)) & 1u) { const double d = std::abs (k - m); if (d < bd) { bd = d; best = k; } }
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
        const bool raw = best > 0 && bestV < (voiced ? 0.3 : 0.18) && rms > std::pow (10.0, -55.0 / 20.0);
        // voicing with hysteresis (2 hops to start, 3 to stop): a voice that flickers in and out makes clicks
        if (raw) { ++onRun; offRun = 0; } else { ++offRun; onRun = 0; }
        const bool v = voiced ? offRun < 3 : onRun >= 2;
        double tNew = best;
        if (raw && best > 1 && best + 1 <= tauMax)
        {
            const double a = yinD[(size_t) best - 1], b = yinD[(size_t) best], c = yinD[(size_t) best + 1], den = a - 2 * b + c;
            if (std::abs (den) > 1e-12) tNew += 0.5 * (a - c) / den;
        }
        // an octave jump for a hop or two is the detector, not the voice: the last pitch is held until it lasts 3 hops
        if (raw && voiced && f0 > 0)
        {
            const double ratio = (dsr / tNew) / f0;
            if (ratio > 1.7 || ratio < 0.59) { if (++jumpRun < 3) tNew = dsr / f0; } else jumpRun = 0;
        }
        if (v && (raw || f0 > 0))
        {
            const double t = raw ? tNew : dsr / f0;
            f0 = dsr / t; period = std::clamp (sr / f0, 16.0, (double) L * 0.38);
            const double sung = 69.0 + 12.0 * std::log2 (f0 / 440.0);
            // the note's centre: the middle between the highest and lowest pitch of the note's last 250 ms (one vibrato
            // cycle down to 4 Hz) - vibrato rides around it whole whatever its rate, and it does not swing with it
            auto middle = [this, hopSec]
            {
                const int span = std::clamp ((int) std::lround (0.25 / hopSec), 1, recN);
                double lo = 1e9, hi = -1e9;
                for (int k = 0; k < span; ++k) { const double v2 = rec[(size_t) ((recHead - k + kRec) % kRec)]; lo = std::min (lo, v2); hi = std::max (hi, v2); }
                return 0.5 * (lo + hi);
            };
            if (! voiced) recN = 0;
            rec[(size_t) (recHead = (recHead + 1) % kRec)] = sung; recN = std::min (recN + 1, kRec);
            centre = middle();
            // the note: the scale note nearest the sung pitch - a new one once the voice is more than 0.52 semitone off
            // the held note for 10 ms (or a semitone at once); a note picked from a smoothed pitch stayed on the old
            // note through a glide and pulled the voice to the wrong note
            const double nearest = targetFor (sung);
            bool newNote = ! voiced || lastTarget < 0;
            if (! newNote && nearest != lastTarget)
            {
                const double off = std::abs (sung - lastTarget);
                awayRun = off > 0.52 ? awayRun + 1 : 0;
                // (and the note's own middle is off too: a vibrato around a sharp note swings past 0.52 at its peaks,
                // but its middle stays)
                newNote = off > 1.0 || (awayRun * hopSec >= 0.01 && std::abs (centre - lastTarget) > 0.35);
            }
            else awayRun = 0;
            if (newNote)
            {
                lastTarget = nearest; awayRun = 0; noteAge = 0;
                recN = 0; rec[(size_t) (recHead = (recHead + 1) % kRec)] = sung; recN = 1; centre = sung;
            }
            const double target = lastTarget;
            const double want = target - centre;
            // a fast slide between notes is the singer's own move: the correction holds still through it (no target
            // flipping half-way), then pulls to the new note with Speed
            // (a slide: the pitch moving > 25 semitones / s for 3 hops on end - vibrato moves ~14 and turns back)
            slideRun = prevSung > 0 && std::abs (sung - prevSung) / hopSec > 25.0 ? slideRun + 1 : 0;
            const bool sliding = slideRun >= 3;
            prevSung = sung;
            if (! sliding) corr += (want - corr) * (speedMs <= 0.5 ? 1.0 : 1.0 - std::exp (-hopSec / (speedMs * 0.001)));
            // what stays of the movement around the centre: Humanize; with Vibrato on all of it - but only once the note
            // has settled (80 - 200 ms in): a note's entry (the scoop up to it) is corrected like the rest, else the
            // notes' starts came out as out of tune as sung
            noteAge += hopSec;
            const double hk = std::clamp (humanize, 0.0, 100.0) / 100.0;
            const double keep = keepVibrato ? hk + (1.0 - hk) * std::clamp ((noteAge - 0.08) / 0.12, 0.0, 1.0) : hk;
            const double shift = std::clamp (amount, 0.0, 100.0) / 100.0 * (corr - (1.0 - keep) * (sung - centre));
            shiftCents = shift * 100.0;
#ifdef TUNE_DEBUG
            std::fprintf (stderr, "%lld %.3f %.3f %.3f %.3f %d\n", n, sung, centre, target, corr, (int) sliding);
#endif
            sungN.store ((float) sung); corrN.store ((float) (sung + shift));
            const int pc = (((int) std::lround (sung)) % 12 + 12) % 12;
            pcs[(size_t) pc].store (pcs[(size_t) pc].load() + (float) hopSec);
        }
        else
        {
            shiftCents *= 0.7; corr *= 0.7; prevSung = 0;
            sungN.store (0); corrN.store (0);
        }
        voiced = v;
        const int h = hpos.load();
        hs[(size_t) (h % kHist)].store (v ? sungN.load() : 0.0f); hc[(size_t) (h % kHist)].store (v ? corrN.load() : 0.0f);
        hpos.store ((h + 1) % kHist);
        // the decision belongs to the middle of what the window compared (x[0 .. W + lag]), not to "now": kept on a timeline that the
        // synthesis (which runs L samples behind) reads at its own time - so a note's end is not shifted past its end
        const long long when = n - (long long) std::lround (D * (tauMax + 0.5 * (W - std::max (best, 0))));
        ctl[(size_t) ctlHead] = { when, v, shiftCents }; ctlHead = (ctlHead + 1) % kCtl; ctlCount = std::min (ctlCount + 1, kCtl);
    }

    void VoiceTune::process (float* const* ch, int numChannels, int numSamples)
    {
        nc = std::clamp (numChannels, 1, 2);
        const int D = std::max (1, (int) std::lround (sr / 12000.0));
        const long long M = B - 1;
        for (int i = 0; i < numSamples; ++i)
        {
            float mono = 0;
            for (int c = 0; c < nc; ++c) { buf[(size_t) c][(size_t) (n & M)] = ch[c][i]; mono += ch[c][i]; }
            mono /= (float) nc;
            const double y = lp2.run (lp1.run (mono));
            if (++decPhase >= D) { decPhase = 0; dec[(size_t) (decN & (kDecRing - 1))] = (float) y; ++decN; }
            ++n;
            if (n % hop == 0) detect();

            // the output: the input read back at the corrected rate (a cubic-interpolated variable-rate read of the
            // delay line); when the read drifts half a period from its place, it jumps one period (a cycle repeated
            // or left out) where the waveform repeats best, crossfaded - the classic pitch corrector (Auto-Tune's own
            // method: a rate converter driven by the detected pitch, cycles spliced at the exact period)
            const double t = (double) (n - 1 - L);
            if (t < 0) { for (int c = 0; c < nc; ++c) ch[c][i] = 0.0f; continue; }
            if (rp < 0) rp = t;
            const Ctl cOut = ctlAt (t);
            const double wantCents = cOut.voiced ? cOut.cents : 0.0;
            cents += (wantCents - cents) * centsA;
            const double r = std::pow (2.0, cents / 1200.0);
            const double P = std::clamp (voiced ? period : 0.01 * sr, 32.0, (double) Pmax);
            const double delay = (double) (n - 1) - rp;
            if (fade < 0 && (delay < L - 0.5 * P || delay > L + 0.5 * P))
            {
                // the other head: one period back (repeat, the read had run ahead) or forward (leave one out); the exact
                // length where the waveform matches best (+-25 % of the period)
                const double dir = delay < L ? -1.0 : 1.0;
                const int Wc = (int) std::min (P, 256.0), j0 = (int) (0.75 * P), j1 = (int) std::ceil (1.25 * P);
                double best = -1e30; int bj = (int) std::lround (P);
                for (int j = j0; j <= j1; ++j)
                {
                    const double q = rp + dir * j;
                    if (q + Wc + 4 > (double) (n - 1) || q < (double) (n - 1) - (B - 64)) continue;
                    double c = 0, e = 1e-20;
                    for (int k = 0; k < Wc; k += 2) { float u = 0, v = 0; for (int cc = 0; cc < nc; ++cc) { u += inF (rp + k, cc); v += inF (q + k, cc); } c += u * v; e += (double) v * v; }
                    c /= std::sqrt (e); if (c > best) { best = c; bj = j; }
                }
                rp2 = rp + dir * bj; fade = 0; fadeLen = std::max (32, (int) std::min (P, 0.006 * sr));
            }
            for (int c = 0; c < nc; ++c)
            {
                float v = inF (rp, c);
                if (fade >= 0) { const float a2 = (float) (fade + 1) / (float) (fadeLen + 1); v = v * (1.0f - a2) + inF (rp2, c) * a2; }
                ch[c][i] = v;
            }
            rp += r;
            if (fade >= 0) { rp2 += r; if (++fade >= fadeLen) { rp = rp2; fade = -1; } }
        }
    }
}
