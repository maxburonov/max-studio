#include "mspitch/dsp/Enhancer.h"
#include <algorithm>

namespace mspitch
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

    void Enhancer::prepare (double sampleRate)
    {
        sr = sampleRate > 0 ? sampleRate : 44100.0;
        const double q = 0.7071;
        f1[0] = lowpass (sr, 80, q);   f2[0] = lowpass (sr, 80, q);
        f1[1] = highpass (sr, 80, q);  f2[1] = lowpass (sr, 3000, q); f3[1] = lowpass (sr, 3000, q);
        f1[2] = highpass (sr, 3000, q); f2[2] = highpass (sr, 3000, q);
        f1[3] = highpass (sr, 9000, q); f2[3] = highpass (sr, 9000, q);
        reset();
    }

    void Enhancer::reset()
    {
        for (int b = 0; b < 4; ++b) { f1[(size_t) b].clear(); f2[(size_t) b].clear(); f3[(size_t) b].clear(); env[(size_t) b] = 0; gain[(size_t) b] = 0; }
        hiCorner = 1500.0; loCorner = 300.0; hiEnv = loEnv = hiGain = loGain = 0; sinceSlide = 0;
        slideHi1 = highpass (sr, hiCorner, 0.7071); slideHi2 = slideHi1; slideLo1 = lowpass (sr, loCorner, 0.7071); slideLo2 = slideLo1;
        inPow = outPow = 0; agDb = 0; meterIn = meterOut = 0;
    }

    void Enhancer::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0) return;
        const int nc = std::min (2, numChannels);
        const auto& st = settings;
        const double atk[] = { 0.001, 0.003, 0.010 }, rel[] = { 0.040, 0.120, 0.400 };
        const int sp = std::clamp (st.speed, 0, 2);
        const double ca = std::exp (-1.0 / (atk[sp] * sr)), cr = std::exp (-1.0 / (rel[sp] * sr));
        const double T = std::pow (10.0, std::clamp (st.depthDb, -80.0, 0.0) / 20.0);
        const double lift = std::clamp (st.liftDb, 0.0, 15.0);
        // the side path's gain at low level: (1 + k) = the lift; the Air band lifts half as much again (to 15 dB)
        double k[4];
        for (int b = 0; b < 4; ++b) k[b] = (std::pow (10.0, std::min (15.0, lift * (b == 3 ? 1.5 : 1.0)) / 20.0) - 1.0) * std::clamp (st.band[(size_t) b], 0.0, 1.5);
        const double kLo = (std::pow (10.0, lift / 20.0) - 1.0) * std::clamp (st.band[0], 0.0, 1.5);
        const double kHi = (std::pow (10.0, lift / 20.0) - 1.0) * std::clamp (st.band[2], 0.0, 1.5);
        const double drive = 1.0 + 3.0 * std::clamp (st.warmth, 0.0, 1.0), satScale = 3.0 * T * (1.0 + std::max ({ k[0], k[1], k[2], k[3] }));
        const double mix = std::clamp (st.mix, 0.0, 1.0), outG = std::pow (10.0, st.outputDb / 20.0);
        const double agC = std::exp (-1.0 / (3.0 * sr)), mC = std::exp (-1.0 / (0.3 * sr));
        auto follow = [&] (double& e, double x) { e = x > e ? x + ca * (e - x) : x + cr * (e - x); };
        const bool sliding = st.character == Character::sliding;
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
                    follow (env[(size_t) b], pk);
                    const double g = k[b] * std::min (1.0, T / std::max (env[(size_t) b], 1e-9));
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
                hiGain = kHi * std::min (1.0, T / std::max (hiEnv, 1e-9));
                loGain = kLo * std::min (1.0, T / std::max (loEnv, 1e-9));
                for (int c = 0; c < nc; ++c) side[c] = hiGain * h[c] + loGain * l[c];
                gain[0] = loGain; gain[1] = 0; gain[2] = hiGain; gain[3] = 0;
            }
            double pin = 0, pout = 0;
            for (int c = 0; c < nc; ++c)
            {
                double s = side[c];
                if (st.warmth > 0.0) s = satScale * std::tanh (s * drive / satScale) / drive;
                const double x = ch[c][i];
                const double y = (x + mix * s);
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
    }
}
