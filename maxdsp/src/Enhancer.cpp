#include "maxdsp/Enhancer.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; }

    Enhancer::Biquad Enhancer::lowpass (double sr, double hz, double q)
    {
        const double w = 2 * pi * std::min (hz, sr * 0.45) / sr, c = std::cos (w), a = std::sin (w) / (2 * q), a0 = 1 + a;
        Biquad f; f.b0 = (1 - c) / 2 / a0; f.b1 = (1 - c) / a0; f.b2 = f.b0; f.a1 = -2 * c / a0; f.a2 = (1 - a) / a0; return f;
    }
    Enhancer::Biquad Enhancer::highpass (double sr, double hz, double q)
    {
        const double w = 2 * pi * std::min (hz, sr * 0.45) / sr, c = std::cos (w), a = std::sin (w) / (2 * q), a0 = 1 + a;
        Biquad f; f.b0 = (1 + c) / 2 / a0; f.b1 = -(1 + c) / a0; f.b2 = f.b0; f.a1 = -2 * c / a0; f.a2 = (1 - a) / a0; return f;
    }

    // gentle (6 dB / octave) band filters: a band's part of the side path never turns more than 90 degrees from the dry
    // signal, so the sum only adds (steeper filters cancel at the crossovers: measured -5.9 dB at 3 kHz with 4th order)
    static Enhancer::Biquad onePoleLp (double sr, double hz)
    {
        const double a = std::exp (-2 * pi * hz / sr);
        Enhancer::Biquad f; f.b0 = 1 - a; f.b1 = 0; f.b2 = 0; f.a1 = -a; f.a2 = 0; return f;
    }
    static Enhancer::Biquad onePoleHp (double sr, double hz)
    {
        const double a = std::exp (-2 * pi * hz / sr);
        Enhancer::Biquad f; f.b0 = (1 + a) / 2; f.b1 = -(1 + a) / 2; f.b2 = 0; f.a1 = -a; f.a2 = 0; return f;
    }
    static Enhancer::Biquad through() { return {}; }

    void Enhancer::prepare (double sampleRate)
    {
        sr = sampleRate > 0 ? sampleRate : 44100.0;
        updateFilters();
        reset();
    }

    void Enhancer::updateFilters()
    {
        auto keep = [] (Biquad& f, Biquad n) { n.z1[0] = f.z1[0]; n.z1[1] = f.z1[1]; n.z2[0] = f.z2[0]; n.z2[1] = f.z2[1]; f = n; };
        const auto& s = settings;
        keep (f1[0], onePoleLp (sr, s.xLowHz));  keep (f2[0], through());
        keep (f1[1], onePoleHp (sr, s.xLowHz));  keep (f2[1], onePoleLp (sr, s.xMidHz)); keep (f3[1], through());
        keep (f1[2], onePoleHp (sr, s.xMidHz));  keep (f2[2], through());
        keep (f1[3], onePoleHp (sr, s.xAirHz));  keep (f2[3], through());
        auto shelf = [&] (double db, double hz)
        {
            Biquad f;
            if (std::abs (db) < 1e-6) return f;
            const double A = std::pow (10.0, db / 40.0), w = 2 * pi * std::min (hz, sr * 0.45) / sr, c = std::cos (w), sn = std::sin (w), al = sn / 2 * std::sqrt (2.0), sq = 2 * std::sqrt (A) * al;
            const double b0 = A * ((A + 1) + (A - 1) * c + sq), b1 = -2 * A * ((A - 1) + (A + 1) * c), b2 = A * ((A + 1) + (A - 1) * c - sq);
            const double a0 = (A + 1) - (A - 1) * c + sq, a1 = 2 * ((A - 1) - (A + 1) * c), a2 = (A + 1) - (A - 1) * c - sq;
            f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0; f.a1 = a1 / a0; f.a2 = a2 / a0;
            return f;
        };
        keep (emph, shelf (s.emphDb, s.emphHz));
        keep (detEmph, shelf (s.detEmphDb, s.emphHz));
    }

    void Enhancer::reset()
    {
        for (int b = 0; b < 4; ++b) { f1[(size_t) b].clear(); f2[(size_t) b].clear(); f3[(size_t) b].clear(); env[(size_t) b] = 0; gain[(size_t) b] = 0; }
        hiCorner = 1500.0; loCorner = 300.0; hiEnv = loEnv = hiGain = loGain = 0; sinceSlide = 0;
        slideHi1 = highpass (sr, hiCorner, 0.7071); slideHi2 = slideHi1; slideLo1 = lowpass (sr, loCorner, 0.7071); slideLo2 = slideLo1;
        inPow = outPow = 0; agDb = 0; meterIn = meterOut = 0; busMs = 0; busGr = 0;
        emph.clear(); detEmph.clear();
        sat[0].reset(); sat[1].reset();
    }

    void Enhancer::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0) return;
        const int nc = std::min (2, numChannels);
        // a sample that is not a number counts as silence (it would otherwise stay in every filter and envelope)
        for (int c = 0; c < nc; ++c) if (ch[c] != nullptr) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) ch[c][i] = 0.0f;
        const auto& st = settings;
        const double atk[] = { 0.001, 0.003, 0.010 }, rel[] = { 0.040, 0.120, 0.400 };
        const int sp = std::clamp (st.speed, 0, 2);
        const double at = st.attackMs > 0 ? st.attackMs * 0.001 : atk[sp], rt = st.releaseMs > 0 ? st.releaseMs * 0.001 : rel[sp];
        const double ca = std::exp (-1.0 / (at * sr)), cr = std::exp (-1.0 / (rt * sr));
        const double T = std::pow (10.0, std::clamp (st.depthDb, -80.0, 0.0) / 20.0);
        const double lift = std::clamp (st.liftDb, 0.0, 15.0);
        // the side path's gain at low level: (1 + k) = the lift; the Air band lifts half as much again (to 15 dB)
        double k[4];
        for (int b = 0; b < 4; ++b) k[b] = (std::pow (10.0, std::min (15.0, lift * (b == 3 ? st.airMult : 1.0)) / 20.0) - 1.0) * std::clamp (st.band[(size_t) b], 0.0, 1.5);
        const double kLo = (std::pow (10.0, lift / 20.0) - 1.0) * std::clamp (st.band[0], 0.0, 1.5);
        const double kHi = (std::pow (10.0, lift / 20.0) - 1.0) * std::clamp (st.band[2], 0.0, 1.5);
        const double drive = 1.0 + 3.0 * std::clamp (st.warmth, 0.0, 1.0), satScale = 3.0 * T * (1.0 + std::max ({ k[0], k[1], k[2], k[3] }));
        const double mix = std::clamp (st.mix, 0.0, 1.0), outG = std::pow (10.0, st.outputDb / 20.0);
        const double agC = std::exp (-1.0 / (3.0 * sr)), mC = std::exp (-1.0 / (0.3 * sr));
        const double kSoft = std::pow (10.0, std::clamp (st.softLiftDb, 0.0, 15.0) / 20.0) - 1.0, Tsoft = std::pow (10.0, std::clamp (st.softDepthDb, -90.0, 0.0) / 20.0);
        double cab[4], crb[4], Tb[4];
        for (int b = 0; b < 4; ++b)
        {
            const double m = std::clamp (st.bandTime[(size_t) b], 0.1, 10.0);
            cab[b] = std::exp (-1.0 / (at * m * sr)); crb[b] = std::exp (-1.0 / (rt * m * sr));
            Tb[b] = T * std::pow (10.0, std::clamp (st.bandDepthDb[(size_t) b], -30.0, 30.0) / 20.0);
        }
        auto followB = [&] (double& e, double x, int b) { e = x > e ? x + cab[b] * (e - x) : x + crb[b] * (e - x); };
        auto follow = [&] (double& e, double x) { e = x > e ? x + ca * (e - x) : x + cr * (e - x); };
        // the hold: 1 under the threshold, T / level far over it, a soft knee between
        const double kn = std::clamp (st.knee, 0.5, 16.0);
        auto holdT = [&] (double e, double t) { return std::pow (1.0 + std::pow (std::max (e, 1e-12) / t, kn), -1.0 / kn); };
        auto hold = [&] (double e) { return holdT (e, T); };
        const bool sliding = st.character == Character::sliding;
        const bool busOn = st.busRatio > 1.001 || std::abs (st.emphDb) > 1e-6;
        auto c1 = [&] (double msT) { return 1.0 - std::exp (-1.0 / (std::max (0.05, msT) * 0.001 * sr)); };
        const double busA = c1 (st.busAttackMs), busR = c1 (st.busReleaseMs), busRmsK = c1 (st.busRmsMs);
        double maxLift[4] { 0, 0, 0, 0 };

        for (int i = 0; i < numSamples; ++i)
        {
            double side[2] { 0, 0 };
            if (! sliding)
            {
                for (int b = 0; b < 4; ++b)
                {
                    double y[2] { 0, 0 }, pk = 0;
                    for (int c = 0; c < nc; ++c)
                    {
                        double v = f2[(size_t) b].run (f1[(size_t) b].run (ch[c][i], c), c);
                        if (b == 1) v = f3[1].run (v, c);
                        y[c] = v; pk = std::max (pk, std::abs (v));
                    }
                    followB (env[(size_t) b], pk, b);
                    const double trim = std::clamp (st.band[(size_t) b], 0.0, 3.0);
                    const double g = k[b] * holdT (env[(size_t) b], Tb[b]) + (kSoft > 0 ? kSoft * trim / (1.0 + std::max (env[(size_t) b], 1e-12) / Tsoft) : 0.0);
                    gain[(size_t) b] = g;
                    for (int c = 0; c < nc; ++c) side[c] += g * y[c];
                }
            }
            else
            {
                if (++sinceSlide >= 32)
                {
                    sinceSlide = 0;
                    // the corners move away from loud content: the louder the band, the less of it is lifted
                    hiCorner = std::clamp (1500.0 * std::sqrt (std::max (1.0, hiEnv / T)), 1500.0, 16000.0);
                    loCorner = std::clamp (300.0 / std::sqrt (std::max (1.0, loEnv / T)), 30.0, 300.0);
                    auto setHi = [&] (Biquad& f) { auto n = highpass (sr, hiCorner, 0.7071); f.b0 = n.b0; f.b1 = n.b1; f.b2 = n.b2; f.a1 = n.a1; f.a2 = n.a2; };
                    auto setLo = [&] (Biquad& f) { auto n = lowpass (sr, loCorner, 0.7071); f.b0 = n.b0; f.b1 = n.b1; f.b2 = n.b2; f.a1 = n.a1; f.a2 = n.a2; };
                    setHi (slideHi1); setHi (slideHi2); setLo (slideLo1); setLo (slideLo2);
                }
                double h[2] { 0, 0 }, l[2] { 0, 0 }, ph = 0, pl = 0;
                for (int c = 0; c < nc; ++c)
                {
                    h[c] = slideHi2.run (slideHi1.run (ch[c][i], c), c); ph = std::max (ph, std::abs (h[c]));
                    l[c] = slideLo2.run (slideLo1.run (ch[c][i], c), c); pl = std::max (pl, std::abs (l[c]));
                }
                follow (hiEnv, ph); follow (loEnv, pl);
                hiGain = kHi * hold (hiEnv);
                loGain = kLo * hold (loEnv);
                for (int c = 0; c < nc; ++c) side[c] = hiGain * h[c] + loGain * l[c];
                gain[0] = loGain; gain[1] = 0; gain[2] = hiGain; gain[3] = 0;
            }
            double pin = 0, pout = 0, yv[2] { 0, 0 }, det = 0;
            for (int c = 0; c < nc; ++c)
            {
                double s = side[c];
                if (st.warmth > 0.0) s = satScale * sat[c] (s * drive / satScale) / drive;   // tanh, its harmonics band-limited (AE7)
                yv[c] = ch[c][i] + mix * s;
                if (busOn)
                {
                    const double d = detEmph.run (yv[c], c);
                    det = std::max (det, d * d);
                    yv[c] = emph.run (yv[c], c);
                }
            }
            double busG = 1.0;
            if (busOn)
            {
                busMs += (det - busMs) * busRmsK;
                const double lvl = 10.0 * std::log10 (busMs * 2.0 + 1e-20);          // a sine's peak level
                const double over = lvl - st.busThrDb, kk = 1.0 - 1.0 / std::max (1.0, st.busRatio), kn2 = std::max (0.0, st.busKneeDb);
                double g = 0;
                if (kn2 < 0.1 || 2 * over > kn2) g = over > 0 ? over * kk : 0;
                else if (2 * over > -kn2) { const double xk = over + kn2 * 0.5; g = kk * xk * xk / (2 * kn2); }
                busGr += (g - busGr) * (g > busGr ? busA : busR);
                busG = std::pow (10.0, -busGr / 20.0);
            }
            for (int c = 0; c < nc; ++c)
            {
                const double x = ch[c][i];
                const double y = yv[c] * busG;
                pin += x * x; pout += y * y;
                ch[c][i] = (float) y;
            }
            inPow = pin + agC * (inPow - pin); outPow = pout + agC * (outPow - pout);
            meterIn = pin + mC * (meterIn - pin); meterOut = pout + mC * (meterOut - pout);
            const double ag = st.autoGain && outPow > 1e-12 && inPow > 1e-12 ? std::clamp (std::sqrt (inPow / outPow), 0.25, 4.0) : 1.0;
            for (int c = 0; c < nc; ++c) ch[c][i] = (float) (ch[c][i] * ag * outG);
            agDb = 20.0 * std::log10 (ag);
            for (int b = 0; b < 4; ++b) maxLift[b] = std::max (maxLift[b], gain[(size_t) b]);
        }
        for (int b = 0; b < 4; ++b) liftNowDb[(size_t) b] = (float) (20.0 * std::log10 (1.0 + maxLift[b]));
        autoGainDb = (float) agDb;
        inDb = (float) (10.0 * std::log10 (meterIn / std::max (1, nc) + 1e-12));
        outDb = (float) (10.0 * std::log10 (meterOut / std::max (1, nc) + 1e-12));
        // and a state that went bad anyway (an extreme setting) is cleared: silence for one block, never stuck
        bool bad = ! std::isfinite (inPow) || ! std::isfinite (outPow) || ! std::isfinite (busMs);
        for (int c = 0; c < nc && ! bad; ++c) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) { bad = true; break; }
        if (bad) { reset(); for (int c = 0; c < nc; ++c) std::fill (ch[c], ch[c] + numSamples, 0.0f); inDb = outDb = -120.0f; autoGainDb = 0; }
    }
}
