#include "maxdsp/VoiceLearn.h"
#include <algorithm>

namespace maxdsp
{
    namespace voicelearn
    {
        double loudnessFirst (const float* mono, int n, double sr, double seconds)
        {
            if (mono == nullptr || n <= 0 || sr <= 0) return -100.0;
            if (seconds * sr < (double) n) n = std::max (1, (int) std::lround (seconds * sr));
            // K-weighting: the BS.1770 high shelf and high-pass, designed for this rate
            const double pi = 3.14159265358979323846;
            double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            double K = std::tan (pi * f0 / sr), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            double a0 = 1.0 + K / Q + K * K;
            const double sb0 = (Vh + Vb * K / Q + K * K) / a0, sb1 = 2.0 * (K * K - Vh) / a0, sb2 = (Vh - Vb * K / Q + K * K) / a0;
            const double sa1 = 2.0 * (K * K - 1.0) / a0, sa2 = (1.0 - K / Q + K * K) / a0;
            f0 = 38.13547087602444; Q = 0.5003270373238773; K = std::tan (pi * f0 / sr);
            a0 = 1.0 + K / Q + K * K;
            const double ha1 = 2.0 * (K * K - 1.0) / a0, ha2 = (1.0 - K / Q + K * K) / a0;
            std::vector<double> y ((size_t) n);
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, w1 = 0, w2 = 0;
            for (int i = 0; i < n; ++i)
            {
                const double x = mono[i];
                const double s = sb0 * x + sb1 * x1 + sb2 * x2 - sa1 * y1 - sa2 * y2;
                x2 = x1; x1 = x; y2 = y1; y1 = s;
                const double h = s - 2.0 * u1 + u2 - ha1 * w1 - ha2 * w2;
                u2 = u1; u1 = s; w2 = w1; w1 = h;
                y[(size_t) i] = h * h;
            }
            const int w = (int) std::lround (0.4 * sr), hop = w / 4;
            std::vector<double> ms;
            for (int i = 0; i + w <= n; i += hop)
            {
                double s = 0; for (int k = 0; k < w; ++k) s += y[(size_t) (i + k)];
                ms.push_back (s / w);
            }
            auto lk = [] (double m) { return -0.691 + 10.0 * std::log10 (m + 1e-20); };
            double sum = 0; int cnt = 0;
            for (double m : ms) if (lk (m) > -70.0) { sum += m; ++cnt; }
            if (cnt == 0) return -100.0;
            const double rel = lk (sum / cnt) - 10.0;
            sum = 0; cnt = 0;
            for (double m : ms) if (lk (m) > -70.0 && lk (m) > rel) { sum += m; ++cnt; }
            return cnt > 0 ? lk (sum / cnt) : -100.0;
        }

        CompModel::Params compress (double trimDb)
        {
            // order: inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup
            static const double v[17] = { 0.0001, -18.4029, 16.8377, 12.44, 1.5901, 49.7967, 0.0006, 0.0011, 0.0033, 8.6758,
                                          0.0011, 0.0004, 0.0004, 3.8762, 0.6016, -0.0084, 5.2882 };
            CompModel::Params p;
            p.inputDb = v[0] + trimDb; p.thresholdDb = v[1]; p.ratio = v[2]; p.kneeDb = v[3]; p.attackMs = v[4]; p.releaseMs = v[5];
            p.slowAttackMs = v[6]; p.slowReleaseMs = v[7]; p.programRelease = v[8]; p.rmsMs = v[9]; p.scHz = v[10];
            p.h2 = v[11]; p.h3 = v[12]; p.colourGrDb = v[13]; p.lowShelfDb = v[14]; p.highShelfDb = v[15]; p.makeupDb = v[16];
            p.outputDb = -trimDb;
            return p;
        }
    }

    void VoiceEq::prepare (double sampleRate) { sr = sampleRate; design(); reset(); }

    void VoiceEq::set (double lowCutHz, double bellHz, double bellQ, double bellDb)
    {
        cutHz = lowCutHz; bHz = bellHz; bQ = bellQ; bDb = bellDb;
        design();
    }

    void VoiceEq::reset()
    {
        for (auto& b : hp) for (int c = 0; c < 2; ++c) b.z1[c] = b.z2[c] = 0;
        for (int c = 0; c < 2; ++c) bell.z1[c] = bell.z2[c] = 0;
    }

    void VoiceEq::design()
    {
        const double pi = 3.14159265358979323846;
        // 4th-order Butterworth high-pass = two sections (Q 0.5412, 1.3066), used twice: 8th order
        const double fc = std::clamp (0.9515 * cutHz, 10.0, 0.45 * sr);
        const double K = std::tan (pi * fc / sr);
        const double qs[2] = { 0.5411961001461970, 1.3065629648763766 };
        for (int s = 0; s < 4; ++s)
        {
            const double q = qs[s % 2], a0 = 1.0 + K / q + K * K;
            auto& b = hp[s];
            b.b0 = 1.0 / a0; b.b1 = -2.0 / a0; b.b2 = 1.0 / a0;
            b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / q + K * K) / a0;
        }
        // the bell (peaking, RBJ), Q scaled as fitted
        const double A = std::pow (10.0, bDb / 40.0), w = 2.0 * pi * std::clamp (bHz, 20.0, 0.45 * sr) / sr;
        const double al = std::sin (w) / (2.0 * std::max (0.1, 1.2133 * bQ)), a0 = 1.0 + al / A;
        bell.b0 = (1.0 + al * A) / a0; bell.b1 = -2.0 * std::cos (w) / a0; bell.b2 = (1.0 - al * A) / a0;
        bell.a1 = -2.0 * std::cos (w) / a0; bell.a2 = (1.0 - al / A) / a0;
    }

    void VoiceEq::process (float* const* ch, int nc, int n)
    {
        nc = std::min (nc, 2);
        for (int c = 0; c < nc; ++c)
        {
            float* d = ch[c];
            for (int i = 0; i < n; ++i)
            {
                double v = d[i];
                for (auto& b : hp) v = b.run (v, c);
                d[i] = (float) bell.run (v, c);
            }
        }
    }
}
