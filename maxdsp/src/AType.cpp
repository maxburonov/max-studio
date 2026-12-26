// Max A-Type: see AType.h. The fitted constants are in ATypeFit.inc (written by tools/atypefit/fit_dynamic.py).
#include "maxdsp/AType.h"
#include "maxdsp/Finite.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; }

    AType::Fit AType::fitted()
    {
        Fit f;
#include "ATypeFit.inc"
        return f;
    }

    AType::Biquad AType::lp2 (double sr, double f, double q)
    {
        Biquad b; const double w = 2 * pi * std::min (f, 0.49 * sr) / sr, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b.b0 = (1 - c) / 2 / a0; b.b1 = (1 - c) / a0; b.b2 = b.b0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0; return b;
    }
    AType::Biquad AType::hp2 (double sr, double f, double q)
    {
        Biquad b; const double w = 2 * pi * std::min (f, 0.49 * sr) / sr, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b.b0 = (1 + c) / 2 / a0; b.b1 = -(1 + c) / a0; b.b2 = b.b0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0; return b;
    }
    AType::Biquad AType::lp1 (double sr, double f)
    {
        Biquad b; const double K = std::tan (pi * std::min (f, 0.49 * sr) / sr), a0 = K + 1;
        b.b0 = K / a0; b.b1 = K / a0; b.a1 = (K - 1) / a0; return b;
    }
    AType::Biquad AType::hp1 (double sr, double f)
    {
        Biquad b; const double K = std::tan (pi * std::min (f, 0.49 * sr) / sr), a0 = K + 1;
        b.b0 = 1 / a0; b.b1 = -1 / a0; b.a1 = (K - 1) / a0; return b;
    }
    AType::Biquad AType::shelf1 (double sr, double f, double db, bool high)
    {
        // a first-order shelf (bilinear): gain db above (high) / below f
        const double A = std::pow (10.0, db / 20.0), K = std::tan (pi * std::min (f, 0.49 * sr) / sr);
        Biquad b;
        if (high) { const double a0 = K + 1; b.b0 = (A + K) / a0; b.b1 = (K - A) / a0; b.a1 = (K - 1) / a0; }
        else      { const double a0 = K + 1; b.b0 = (A * K + 1) / a0; b.b1 = (A * K - 1) / a0; b.a1 = (K - 1) / a0; }
        return b;
    }

    void AType::prepare (double sampleRate, int) { sr = sampleRate > 0 ? sampleRate : 48000.0; design(); reset(); }
    void AType::settle() { outS = outLin; mixS = std::clamp (knobs.mix, 0.0, 1.0); bandS = bandLin; }
    void AType::setKnobs (const Knobs& k)
    {
        next = k;
        if (! fresh && (changing || k.mode != knobs.mode)) { changing = true; const int m = knobs.mode; knobs = k; knobs.mode = m; design(); return; }
        knobs = k; design(); if (fresh) settle();
    }
    void AType::setFit (const Fit& f) { fit = f; design(); }
    void AType::reset()
    {
        for (auto& b : band) b.clear();
        for (auto& b : det) b.clear();
        for (auto& b : scf) b.clear();
        for (int s = 0; s < 2; ++s) { env[s].fill (0.0); gdb[s].fill (0.0); gateG[s].fill (1.0); }
        if (changing) { knobs = next; changing = false; design(); }
        modeMix = 1.0; fresh = true; settle();
        for (auto& r : ring) r.fill (0.0);
        ringPos = 0;
    }

    void AType::design()
    {
        const auto& k = knobs;
        auto keep = [] (Biquad& dst, const Biquad& src) { auto z1 = dst.z1, z2 = dst.z2; double a[2] = { z1[0], z1[1] }, b2[2] = { z2[0], z2[1] }; dst = src; dst.z1[0] = a[0]; dst.z1[1] = a[1]; dst.z2[0] = b2[0]; dst.z2[1] = b2[1]; };
        const Biquad bs[5] = { lp2 (sr, k.xoverLo, 0.70711), hp1 (sr, k.xoverLo * fit.r1), lp1 (sr, k.xoverMid * fit.r2),
                               hp2 (sr, k.xoverMid, 0.70711), hp2 (sr, k.xoverHi * fit.r4, fit.q4) };
        for (int i = 0; i < 5; ++i) { keep (band[(size_t) i], bs[i]); keep (det[(size_t) i], bs[i]); }
        needDet = k.scFilter != 0;
        if (k.scFilter == 1) { keep (scf[0], hp2 (sr, fit.cutHz, 0.70711)); scf[1] = Biquad(); }
        else if (k.scFilter == 2)
        {
            // a tilt around the pivot: lows down, highs up (two first-order shelves)
            keep (scf[0], shelf1 (sr, fit.tiltPivotHz, fit.tiltDbPerOct * 3.0, true));
            keep (scf[1], shelf1 (sr, fit.tiltPivotHz, -fit.tiltDbPerOct * 3.0, false));
        }
        auto coef = [this] (double ms) { return ms <= 0 ? 1.0 : 1.0 - std::exp (-1.0 / (0.001 * ms * sr)); };
        ca = coef (fit.atkMs * std::exp (fit.atkPerStep * k.atkKnee));
        cr = coef (fit.relMs * std::exp (fit.relPerStep * k.release));
        cga = coef (fit.gainAtkMs); cgr = coef (fit.gainRelMs); cgate = coef (fit.gateMs);
        {
            const int want = std::max (0, (int) std::lround (fit.lookaheadMs * 0.001 * sr));
            if (want != la || (int) ring.size() != want + 1) { la = want; ring.assign ((size_t) la + 1, {}); ringPos = 0; }
        }
        const auto& mb = fit.modeBandDb[(size_t) std::clamp (k.mode, 0, numModes - 1)];
        for (int b = 0; b < 4; ++b)
        {
            const double db = k.bandGainDb[(size_t) b] + mb[(size_t) b];
            bandLin[(size_t) b] = k.bandGainDb[(size_t) b] <= -200.0 || mb[(size_t) b] <= -200.0f ? 0.0 : std::pow (10.0, db / 20.0);
        }
        outLin = std::pow (10.0, k.outputDb / 20.0);
        glide = 1.0 - std::exp (-1.0 / (0.02 * sr));
        // the gain row for this amount (linear between the measured rows)
        const bool ownCompress = ! k.limit && k.mode == excite;
        const auto& t = ownCompress ? fit.compressExcite : fit.gain[(size_t) std::clamp (k.mode, 0, numModes - 1)];
        const double a = std::clamp (k.amount, 0.0, 1.0) * (numAmount - 1);
        const int i0 = std::min ((int) a, numAmount - 2);
        const double w = a - i0;
        for (int j = 0; j < numLevel; ++j)
        {
            double g = t[(size_t) i0][(size_t) j] * (1 - w) + t[(size_t) i0 + 1][(size_t) j] * w;
            if (! k.limit && ! ownCompress && g < 0) g *= fit.compressScale;
            // (287) never more than +24 / less than -90 dB: a table cell no measurement reached made the output blow up
            row[(size_t) j] = (float) std::clamp (g, -90.0, 24.0);
        }
    }

    double AType::lookup (double e) const
    {
        const double p = std::clamp ((e - levelFrom) / levelStep, 0.0, (double) (numLevel - 1));
        const int i = std::min ((int) p, numLevel - 2);
        const double w = p - i;
        return row[(size_t) i] * (1 - w) + row[(size_t) i + 1] * w;
    }
    double AType::staticGainDb (double e) const { return lookup (e); }

    void AType::process (float* const* ch, int numChannels, int numSamples)
    {
        if (! knobs.power || numChannels <= 0) return;
        fresh = false;
        silenceBadSamples (ch, std::min (numChannels, 2), numSamples);
        float maxGr = 0.0f, peak = 0.0f; bool broken = false;
        for (int at = 0; at < numSamples;)
        {
            // a mode change: the old one runs until it has faded out, then the new one takes over
            const double step = 1.0 / (0.008 * sr);
            const int n = changing ? std::clamp ((int) std::ceil (modeMix / step), 1, numSamples - at) : numSamples - at;
            float* c[2] = { ch[0] + at, numChannels > 1 ? ch[1] + at : nullptr };
            run (c, std::min (numChannels, 2), n, maxGr, peak, broken);
            at += n;
            if (changing && modeMix <= step * 0.5) { changing = false; modeMix = 0; knobs = next; design(); bandS = bandLin; }
        }
        if (broken) reset();                         // a state that went non-finite starts again (silence, not noise)
        grDb.store (std::abs (maxGr)); gainDb.store (maxGr); inDb.store (20.0f * std::log10 (peak + 1e-9f));
    }

    void AType::run (float* const* ch, int numChannels, int numSamples, float& maxGr, float& peak, bool& broken)
    {
        const int C = std::min (numChannels, 2);
        const double hr = knobs.headroomDbu - 16.0 + fit.detCalDb;
        const double mixTo = std::clamp (knobs.mix, 0.0, 1.0), modeStep = (changing ? -1.0 : 1.0) / (0.008 * sr);
        const bool gatedMode = knobs.mode == gated, own = ! knobs.scLink && knobs.ownSides && C > 1;
        const int sides = own ? 2 : 1;
        for (int n = 0; n < numSamples; ++n)
        {
            outS += (outLin - outS) * glide; mixS += (mixTo - mixS) * glide;
            for (int b = 0; b < 4; ++b) bandS[(size_t) b] += (bandLin[(size_t) b] - bandS[(size_t) b]) * glide;
            modeMix = std::clamp (modeMix + modeStep, 0.0, 1.0);
            const double mix = mixS * modeMix;
            double bs[2][4] {}, ds[2][4] {};
            double x[2] { ch[0][n], C > 1 ? ch[1][n] : ch[0][n] };
            for (int c = 0; c < C; ++c)
            {
                const double v = x[c];
                peak = std::max (peak, (float) std::abs (v));
                bs[c][0] = band[0].run (v, c);
                bs[c][2] = band[3].run (v, c);
                bs[c][1] = v - bs[c][0] - bs[c][2];          // Lo-Mid: what Lo and Hi-Mid leave (phase 0.0 deg)
                bs[c][3] = band[4].run (v, c);
                if (needDet)
                {
                    double s = scf[0].run (v, c);
                    if (knobs.scFilter == 2) s = scf[1].run (s, c);
                    ds[c][0] = det[0].run (s, c);
                    ds[c][2] = det[3].run (s, c);
                    ds[c][1] = s - ds[c][0] - ds[c][2];
                    ds[c][3] = det[4].run (s, c);
                }
            }
            if (C == 1) for (int b = 0; b < 4; ++b) { bs[1][b] = bs[0][b]; ds[1][b] = ds[0][b]; }
            // the detector works on now (bs / ds); the gain goes on the audio la samples back (a[] / ab[])
            double a[2] { x[0], x[1] }, ab[2][4];
            for (int c = 0; c < 2; ++c) for (int b = 0; b < 4; ++b) ab[c][b] = bs[c][b];
            if (la > 0)
            {
                auto& slot = ring[(size_t) ringPos];
                const auto old = slot;
                slot = { x[0], x[1], bs[0][0], bs[0][1], bs[0][2], bs[0][3], bs[1][0], bs[1][1], bs[1][2], bs[1][3] };
                ringPos = (ringPos + 1) % (int) ring.size();
                const auto& d = ring[(size_t) ringPos];        // the oldest: la samples ago
                a[0] = d[0]; a[1] = d[1];
                for (int b = 0; b < 4; ++b) { ab[0][b] = d[(size_t) (2 + b)]; ab[1][b] = d[(size_t) (6 + b)]; }
                (void) old;
            }
            double y[2] {};
            if (fit.wide[(size_t) std::clamp (knobs.mode, 0, numModes - 1)] != 0)
            {
                // the whole signal: one detector (on the SC-filtered input when the filter is on), one gain
                double s0 = x[0], s1 = x[1];
                if (needDet) { s0 = ds[0][0] + ds[0][1] + ds[0][2]; s1 = ds[1][0] + ds[1][1] + ds[1][2]; }
                double lin[2] {};
                for (int s = 0; s < sides; ++s)
                {
                    const double r = own ? std::abs (s == 0 ? s0 : s1) : knobs.scLink ? std::max (std::abs (s0), std::abs (s1)) : 0.5 * (std::abs (s0) + std::abs (s1));
                    auto& e = env[s][0];
                    e += (r > e ? ca : cr) * (r - e);
                    const double lev = 20.0 * std::log10 (e + 1e-12) + hr;
                    auto& g = gdb[s][0];
                    const double target = lookup (lev);
                    g += (target < g ? cga : cgr) * (target - g);
                    lin[s] = std::pow (10.0, g / 20.0);
                    if (gatedMode)
                    {
                        auto& gg = gateG[s][0];
                        const double want = lev < fit.gateDb ? std::pow (10.0, -fit.gateRangeDb / 20.0) : 1.0;
                        gg += cgate * (want - gg);
                        lin[s] *= gg;
                    }
                    if (std::abs (g) > std::abs (maxGr)) maxGr = (float) g;
                }
                if (sides == 1) lin[1] = lin[0];
                for (int c = 0; c < numChannels; ++c)
                {
                    const double v = a[std::min (c, 1)];
                    const double o = ((1.0 - mix) * v + mix * lin[std::min (c, 1)] * v) * outS;
                    if (! std::isfinite (o)) { ch[c][n] = 0.0f; broken = true; } else ch[c][n] = (float) o;
                }
                continue;
            }
            for (int b = 0; b < 4; ++b)
            {
                const auto& src = needDet ? ds : bs;
                // linked: the louder channel; unlinked: each side its own (before 2026-12-26: the mean of the two for both)
                double k[2] {};
                for (int s = 0; s < sides; ++s)
                {
                    const double r = own ? std::abs (src[s][b]) : knobs.scLink ? std::max (std::abs (src[0][b]), std::abs (src[1][b])) : 0.5 * (std::abs (src[0][b]) + std::abs (src[1][b]));
                    auto& e = env[s][(size_t) b];
                    e += (r > e ? ca : cr) * (r - e);
                    const double lev = 20.0 * std::log10 (e + 1e-12) + hr;
                    const double target = lookup (lev);
                    auto& g = gdb[s][(size_t) b];
                    g += (target < g ? cga : cgr) * (target - g);
                    double lin = std::pow (10.0, g / 20.0);
                    if (gatedMode)
                    {
                        auto& gg = gateG[s][(size_t) b];
                        const double want = lev < fit.gateDb ? std::pow (10.0, -fit.gateRangeDb / 20.0) : 1.0;
                        gg += cgate * (want - gg);
                        lin *= gg;
                    }
                    if (std::abs (g) > std::abs (maxGr)) maxGr = (float) g;
                    k[s] = lin * bandS[(size_t) b];
                }
                if (sides == 1) k[1] = k[0];
                y[0] += k[0] * ab[0][b]; y[1] += k[1] * ab[1][b];
            }
            for (int c = 0; c < numChannels; ++c)
            {
                const double wet = y[std::min (c, 1)];
                const double o = ((1.0 - mix) * a[std::min (c, 1)] + mix * wet) * outS;
                if (! std::isfinite (o)) { ch[c][n] = 0.0f; broken = true; } else ch[c][n] = (float) o;
            }
        }
    }
}
