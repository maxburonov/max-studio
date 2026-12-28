#include "maxdsp/GateModel.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; }

    void GateModel::prepare (double sampleRate) { sr = sampleRate > 0 ? sampleRate : 48000.0; design(); reset(); }
    void GateModel::set (const Params& np)
    {
        const bool redo = np.scHpHz != p.scHpHz || np.scLpHz != p.scLpHz || np.scOrder != p.scOrder;
        p = np;
        if (redo) design();
    }
    void GateModel::reset()
    {
        det = 0; gr = p.rangeDb; holdLeft = 0; envF = envS = 0; outGS = -1;   // starts closed (silence before the first sound)
        for (auto* f : { &hp, &lp, &hp2, &lp2 }) for (int c = 0; c < 2; ++c) { f->z1[c] = 0; f->z2[c] = 0; }
    }
    void GateModel::design()
    {
        auto rbj = [&] (double hz, bool high, double q)
        {
            Bq f;
            if (hz <= 0) return f;
            const double w = 2 * pi * std::clamp (hz, 1.0, sr * 0.45) / sr, c = std::cos (w), a = std::sin (w) / (2 * q), a0 = 1 + a;
            if (high) { f.b0 = (1 + c) / 2 / a0; f.b1 = -(1 + c) / a0; }
            else      { f.b0 = (1 - c) / 2 / a0; f.b1 = (1 - c) / a0; }
            f.b2 = f.b0; f.a1 = -2 * c / a0; f.a2 = (1 - a) / a0;
            return f;
        };
        const bool four = p.scOrder >= 4;   // 4th-order Butterworth = two sections, Q 0.5412 and 1.3066
        hp = rbj (p.scHpHz, true, four ? 0.5412 : 0.7071); lp = rbj (p.scLpHz, false, four ? 0.5412 : 0.7071);
        hp2 = four ? rbj (p.scHpHz, true, 1.3066) : Bq {}; lp2 = four ? rbj (p.scLpHz, false, 1.3066) : Bq {};
    }
    double GateModel::staticGr (const Params& p, double lvl)
    {
        const double under = p.thresholdDb - lvl, k = std::max (0.0, p.ratio - 1.0), knee = std::max (0.0, p.kneeDb);
        double g;
        if (knee < 0.05 || 2 * under > knee) g = under > 0 ? under * k : 0.0;
        else if (2 * under < -knee) g = 0.0;
        else { const double x = under + knee * 0.5; g = k * x * x / (2 * knee); }
        return std::min (std::max (0.0, p.rangeDb), g);
    }
    void GateModel::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0) return;
        const int nc = std::min (2, numChannels);
        for (int c = 0; c < nc; ++c) if (ch[c] != nullptr) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) ch[c][i] = 0.0f;
        if (! std::isfinite (det) || ! std::isfinite (gr) || ! std::isfinite (envF) || ! std::isfinite (envS)) reset();
        const double fall = std::exp (-1.0 / (std::max (0.01, p.detFallMs) * 0.001 * sr));
        const double aK = 1.0 - std::exp (-1.0 / (std::max (0.005, p.attackMs) * 0.001 * sr));
        const double rK = 1.0 - std::exp (-1.0 / (std::max (0.05, p.releaseMs) * 0.001 * sr));
        // linear release: the whole range in releaseMs
        const double rLin = std::max (1.0, p.rangeDb) / (std::max (0.05, p.releaseMs) * 0.001 * sr);
        const double tw = std::clamp (p.transWeight, 0.0, 1.0), fK = std::exp (-1.0 / (std::max (0.05, p.transFastMs) * 0.001 * sr)),
                     sK = std::exp (-1.0 / (std::max (0.5, p.transSlowMs) * 0.001 * sr));
        const bool four = p.scOrder >= 4;
        const double lin = std::clamp (p.releaseLin, 0.0, 1.0), holdN = p.holdMs * 0.001 * sr, outTo = std::pow (10.0, p.gainDb / 20.0), gK = 1.0 - std::exp (-1.0 / (0.02 * sr));
        double outG = glide && outGS >= 0 ? outGS : outTo;
        for (int i = 0; i < numSamples; ++i)
        {
            if (outG != outTo) outG = std::abs (outTo - outG) <= 1.0e-7 * outTo ? outTo : outG + (outTo - outG) * gK;
            double pk = 0;
            for (int c = 0; c < nc; ++c)
            {
                double d = ch[c][i];
                if (p.scHpHz > 0) { d = hp.run (d, c); if (four) d = hp2.run (d, c); }
                if (p.scLpHz > 0) { d = lp.run (d, c); if (four) d = lp2.run (d, c); }
                pk = std::max (pk, std::abs (d));
            }
            det = std::max (pk, det * fall);
            double lvl = 20.0 * std::log10 (det + 1e-12);
            if (tw > 0)
            {   // fast envelope (instant rise) over the slow one (rises with transSlowMs): how much a hit stands out
                envF = std::max (pk, envF * fK); envS = pk > envS ? envS + (pk - envS) * (1 - sK) : envS * sK;
                const double t = 20.0 * std::log10 ((envF + 1e-9) / (envS + 1e-9));
                lvl = (1 - tw) * lvl + tw * (p.thresholdDb + t - p.transOffsetDb);
            }
            const double target = staticGr (p, lvl);
            if (target < gr) { gr += (target - gr) * aK; holdLeft = holdN; }          // opening
            else if (holdLeft > 0) holdLeft -= 1;
            else if (target > gr)                                                       // closing
            {
                const double stepExp = (target - gr) * rK, stepLin = std::min (target - gr, rLin);
                gr += lin * stepLin + (1 - lin) * stepExp;
            }
            const double g = std::pow (10.0, -gr / 20.0) * outG;
            for (int c = 0; c < nc; ++c) ch[c][i] = (float) (ch[c][i] * g);
        }
        outGS = outG; grDb = (float) gr;
    }
}
