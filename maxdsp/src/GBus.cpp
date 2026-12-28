#include "maxdsp/GBus.h"
#include "maxdsp/Finite.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace maxdsp
{
    namespace
    {
        double coef (double ms, double sr) { return ms <= 0.0 ? 1.0 : 1.0 - std::exp (-1000.0 / (ms * sr)); }
    }

    // fitted by null tests to the Plugin Lab renders (57 settings: every knob across its range; tools/gbusfit, docs/gbus.md)
    GBus::Fit GBus::fitted()
    {
        Fit f;
        f.detOffsetDb = 21.640; f.asym = 0.01; f.logDet = 1.0; f.floorDb = -240.0;
        f.atkMs = { 0.2204, 0.4443, 1.1228, 2.8832, 8.9377, 22.839 };
        f.relMs = { 36.495, 49.734, 84.959, 133.96 };
        f.autoFastMs = 38.577; f.autoSlowAtkMs = 26.211; f.autoSlowMs = 7006.5; f.autoMix = 0.78285;
        f.slope = { { { 0.0, 0.25091, 0.40182, 0.46385, 0.56529, 0.62183, 0.65970, 0.80097 },
                      { 0.0, 0.67906, 0.68169, 0.75470, 0.76408, 0.80032, 0.95495, 0.82762 },
                      { 0.0, 0.0, 0.0, 0.90844, 0.87781, 0.87686, 0.96120, 0.90 } } };   // 10:1 above 36 dB over: not measured, nominal 0.9
        f.ratioThrDb = { 3.0060, 13.071, 3.4652 };
        f.grAtkMs = { 0.00079, 0.00087, 0.00213, 0.21377, 0.00233, 0.00058 };
        f.grRelMs = 0.85973;
        return f;
    }

    void GBus::prepare (double sampleRate) { sr = sampleRate > 0 ? sampleRate : 48000.0; coeffs(); reset(); }
    void GBus::setKnobs (const Knobs& k) { knobs = k; knobs.attack = std::clamp (k.attack, 0, numAttack - 1);
                                           knobs.release = std::clamp (k.release, 0, numRelease - 1); knobs.ratio = std::clamp (k.ratio, 0, numRatio - 1); coeffs(); }
    void GBus::setFit (const Fit& f) { fit = f; coeffs(); }
    void GBus::reset() { v1 = v2 = (logDet ? fit.floorDb : 0.0); grS = 0; fadeDb = 0.0; mkS = knobs.makeupDb; fresh = true; inS = -1; }   // a fade starts from where it is pressed

    void GBus::coeffs()
    {
        const bool autoRel = knobs.release == numRelease - 1;
        c1a = coef (fit.atkMs[(size_t) knobs.attack], sr);
        c1r = coef (autoRel ? fit.autoFastMs : fit.relMs[(size_t) knobs.release], sr);
        c2a = coef (fit.autoSlowAtkMs, sr); c2r = coef (fit.autoSlowMs, sr);
        logDet = fit.logDet > 0.5;
        mix = autoRel ? std::max (0.0, fit.autoMix) : 0.0;
        cga = coef (fit.grAtkMs[(size_t) knobs.attack], sr); cgr = coef (fit.grRelMs, sr);
        fadeStep = 80.0 / (std::max (0.1, knobs.fadeSeconds) * sr);
        const auto& s = fit.slope[(size_t) knobs.ratio];
        double acc = 0;
        for (size_t i = 0; i < grTable.size(); ++i)
        {
            const double o = -6.0 + 0.05 * (double) i, u = (o + 6.0) / 6.0;
            const int n = (int) std::floor (u);
            const double sl = n >= Fit::numNodes - 1 ? s[Fit::numNodes - 1] : s[(size_t) n] + (s[(size_t) n + 1] - s[(size_t) n]) * (u - n);
            grTable[i] = (float) acc; acc += std::max (0.0, sl) * 0.05;
        }
    }

    void GBus::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr) return;
        const double inTo = knobs.in ? 1.0 : 0.0, inStep = 1.0 / (0.02 * sr);
        if (! softIn || inS < 0) inS = inTo;
        if (! knobs.in && inS <= 0.0) return;
        silenceBadSamples (ch, numChannels, numSamples);
        const double thr = knobs.thresholdDb - fit.detOffsetDb + fit.ratioThrDb[(size_t) knobs.ratio];
        const double lastSlope = fit.slope[(size_t) knobs.ratio][Fit::numNodes - 1];
        mkGlide = 1.0 - std::exp (-1.0 / (0.02 * sr));
        if (std::exchange (fresh, false)) mkS = knobs.makeupDb;
        for (int i = 0; i < numSamples; ++i)
        {
            mkS += (knobs.makeupDb - mkS) * mkGlide;
            double r = 0;
            for (int c = 0; c < numChannels; ++c) { const double x = ch[c][i]; r = std::max (r, std::abs (x) + fit.asym * x); }
            double lvl;
            if (logDet)
            {
                const double d = std::max (fit.floorDb, 8.685889638065037 * std::log (std::max (r, 1e-12)));
                v1 += (d - v1) * (d > v1 ? c1a : c1r);
                if (mix > 0) v2 += (v1 - v2) * (v1 > v2 ? c2a : c2r);   // AUTO: the slow capacitor follows the fast one
                lvl = mix > 0 ? std::max (v1, v2 + 8.685889638065037 * std::log (std::max (mix, 1e-6))) : v1;
            }
            else
            {
                v1 += (r - v1) * (r > v1 ? c1a : c1r);
                if (mix > 0) v2 += (r - v2) * (r > v2 ? c2a : c2r);
                const double v = mix > 0 ? std::max (v1, mix * v2) : v1;   // AUTO: the slow capacitor holds the level up
                lvl = 8.685889638065037 * std::log (std::max (v, 1e-9));
            }
            const double fi = (lvl - thr + 6.0) * 20.0;
            double gr;
            if (fi <= 0.0) gr = 0.0;
            else if (fi >= (double) (grTable.size() - 1)) gr = grTable.back() + (fi - (double) (grTable.size() - 1)) * 0.05 * lastSlope;
            else { const int i0 = (int) fi; const double f = fi - i0; gr = grTable[(size_t) i0] + (grTable[(size_t) i0 + 1] - grTable[(size_t) i0]) * f; }
            grS += (gr - grS) * (gr > grS ? cga : cgr);
            if (knobs.fadeOut) fadeDb = std::max (-80.0, fadeDb - fadeStep); else fadeDb = std::min (0.0, fadeDb + fadeStep);
            const double g = std::exp ((mkS - grS + (fadeDb <= -80.0 ? -400.0 : fadeDb)) * 0.11512925464970229);
            double w = 1.0;
            if (inS != inTo || inS < 1.0) { inS = inTo > inS ? std::min (inTo, inS + inStep) : std::max (inTo, inS - inStep); w = inS * inS * (3.0 - 2.0 * inS); }
            for (int c = 0; c < numChannels; ++c) ch[c][i] = w >= 1.0 ? (float) (ch[c][i] * g) : (float) (ch[c][i] * (1.0 + (g - 1.0) * w));
        }
        if (! goodOrSilent (ch, numChannels, numSamples)) reset();
        grDb.store ((float) grS);
    }
}
