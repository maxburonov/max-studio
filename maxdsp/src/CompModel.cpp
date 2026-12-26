#include "maxdsp/CompModel.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;
        double gainReduction (double lvl, double thr, double ratio, double knee)
        {
            const double over = lvl - thr, k = 1.0 - 1.0 / std::max (1.0, ratio);
            if (knee < 0.1 || 2.0 * over > knee) return over > 0.0 ? over * k : 0.0;
            if (2.0 * over < -knee) return 0.0;
            const double x = over + knee * 0.5;
            return k * x * x / (2.0 * knee);
        }
    }

    void CompModel::prepare (double sampleRate) { sr = sampleRate > 0 ? sampleRate : 48000.0; design(); reset(); }
    void CompModel::set (const Params& np)
    {
        const bool redo = np.scHz != p.scHz || np.lowShelfDb != p.lowShelfDb || np.highShelfDb != p.highShelfDb;
        p = np;
        if (redo) design();
    }
    void CompModel::reset()
    {
        ms = grF = grS = longGr = memMs = memGr = 0; inGS = outGS = -1; dc[0] = dc[1] = dcIn[0] = dcIn[1] = 0; inSatAdaa[0].reset(); inSatAdaa[1].reset();
        // the filters' memory too (after a loud low tone, reset() used to leave its ringing: -40 dBFS out of silence)
        for (auto* f : { &hp, &lowSh, &highSh }) for (int c = 0; c < 2; ++c) { f->z1[c] = 0; f->z2[c] = 0; }
    }

    void CompModel::design()
    {
        auto keep = [] (Bq& f, Bq n) { n.z1[0] = f.z1[0]; n.z1[1] = f.z1[1]; n.z2[0] = f.z2[0]; n.z2[1] = f.z2[1]; f = n; };
        {   // sidechain high-pass (RBJ)
            Bq f;
            if (p.scHz > 0)
            {
                const double w = 2 * pi * std::min (p.scHz, sr * 0.45) / sr, c = std::cos (w), a = std::sin (w) / (2 * 0.7071), a0 = 1 + a;
                f.b0 = (1 + c) / 2 / a0; f.b1 = -(1 + c) / a0; f.b2 = f.b0; f.a1 = -2 * c / a0; f.a2 = (1 - a) / a0;
            }
            keep (hp, f);
        }
        auto shelf = [&] (double hz, double db, bool high)
        {
            Bq f;
            if (std::abs (db) < 1e-6) return f;
            const double A = std::pow (10.0, db / 40.0), w = 2 * pi * hz / sr, c = std::cos (w), s = std::sin (w), al = s / 2 * std::sqrt (2.0), sq = 2 * std::sqrt (A) * al;
            double b0, b1, b2, a0, a1, a2;
            if (! high) { b0 = A * ((A + 1) - (A - 1) * c + sq); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sq);
                          a0 = (A + 1) + (A - 1) * c + sq; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - sq; }
            else        { b0 = A * ((A + 1) + (A - 1) * c + sq); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sq);
                          a0 = (A + 1) - (A - 1) * c + sq; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - sq; }
            f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0; f.a1 = a1 / a0; f.a2 = a2 / a0;
            return f;
        };
        keep (lowSh, shelf (100.0, p.lowShelfDb, false));
        keep (highSh, shelf (8000.0, p.highShelfDb, true));
    }

    void CompModel::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0) return;
        const int nc = std::min (2, numChannels);
        // a sample that is not a number counts as silence, and a state that went bad is cleared (it never stays stuck)
        for (int c = 0; c < nc; ++c) if (ch[c] != nullptr) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) ch[c][i] = 0.0f;
        if (! std::isfinite (ms) || ! std::isfinite (grF) || ! std::isfinite (grS) || ! std::isfinite (longGr) || ! std::isfinite (memGr) || ! std::isfinite (memMs)) reset();
        auto coef = [&] (double msT) { return 1.0 - std::exp (-1.0 / (std::max (0.02, msT) * 0.001 * sr)); };
        const double aF = coef (p.attackMs), rF = coef (p.releaseMs);
        const bool slow = p.slowAttackMs > 0 && p.slowReleaseMs > 0;
        const double aS = slow ? coef (p.slowAttackMs) : 0, rS = slow ? coef (p.slowReleaseMs) : 0;
        const double rmsK = p.rmsMs > 0 ? coef (p.rmsMs) : 1.0, longK = coef (1500.0);
        const double inTo = std::pow (10.0, p.inputDb / 20.0), outTo = std::pow (10.0, (p.makeupDb + p.outputDb) / 20.0), mix = std::clamp (p.mix, 0.0, 1.0);
        const bool mem = p.memAmount > 0;
        const double memRmsK = coef (50.0), memA = coef (p.memAttackMs), memR = coef (p.memReleaseMs);
        double gr = 0;
        if (! glide || inGS < 0) { inGS = inTo; outGS = outTo; }
        double inG = inGS, outG = outGS; const double gK = coef (20.0);
        auto near = [gK] (double now, double to) { return std::abs (to - now) <= 1.0e-7 * to ? to : now + (to - now) * gK; };
        for (int i = 0; i < numSamples; ++i)
        {
            if (inG != inTo) inG = near (inG, inTo);
            if (outG != outTo) outG = near (outG, outTo);
            double x[2], det = 0;
            for (int c = 0; c < nc; ++c) { x[c] = ch[c][i] * inG;
                if (p.inSat > 0) { const double u = x[c] + p.inSatAsym * 0.1; x[c] = inSatAdaa[c] (p.inSat * u) / p.inSat - std::tanh (p.inSat * p.inSatAsym * 0.1) / p.inSat; } const double d = p.scHz > 0 ? hp.run (x[c], c) : x[c]; det = std::max (det, std::abs (d)); }
            double lvl = det;
            if (p.rmsMs > 0) { ms += (det * det - ms) * rmsK; lvl = std::sqrt (ms) * 1.41421356; if (p.rmsShare < 1.0) lvl = det + (lvl - det) * p.rmsShare; }
            const double g = gainReduction (20.0 * std::log10 (lvl + 1e-12), p.thresholdDb, p.ratio, p.kneeDb);
            // program-dependent release: after long reduction the release stretches (up to 4x)
            longGr += (grF - longGr) * longK;
            const double rel = rF / (1.0 + 3.0 * std::clamp (p.programRelease, 0.0, 1.0) * std::min (1.0, longGr / 6.0));
            grF += (g - grF) * (g > grF ? aF : rel);
            if (slow) grS += (g - grS) * (g > grS ? aS : rS);
            gr = slow ? std::max (grF, grS) : grF;
            if (mem)
            {   // long memory: rms over 50 ms -> a reduction that follows it over seconds, added to the fast / slow stages
                memMs += (det * det - memMs) * memRmsK;
                const double t = std::clamp ((10.0 * std::log10 (memMs * 2.0 + 1e-24) - p.memThresholdDb) * p.memAmount, 0.0, std::max (0.0, p.memMaxDb));
                memGr += (t - memGr) * (t > memGr ? memA : memR);
                gr += memGr;
            }
            const double gain = std::pow (10.0, -gr / 20.0);
            const double drive = std::min (1.0, 0.25 + gr / std::max (0.5, p.colourGrDb));
            const double a2 = p.h2 * 0.12 * drive, a3 = p.h3 * 0.08 * drive;
            for (int c = 0; c < nc; ++c)
            {
                double y = x[c] * gain;
                if (a2 != 0 || a3 != 0)
                {
                    y = y + a2 * y * y - a3 * y * y * y;
                    const double o = y - dcIn[c] + 0.9993 * dc[c]; dcIn[c] = y; dc[c] = o; y = o;
                }
                y = highSh.run (lowSh.run (y, c), c) * outG;
                const double dry = ch[c][i];
                ch[c][i] = (float) (dry + (y - dry) * mix);
            }
        }
        inGS = inG; outGS = outG; grDb = (float) gr;
        bool bad = ! std::isfinite (gr);
        for (int c = 0; c < nc && ! bad; ++c) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) { bad = true; break; }
        if (bad) { reset(); grDb = 0; for (int c = 0; c < nc; ++c) std::fill (ch[c], ch[c] + numSamples, 0.0f); }
    }
}
