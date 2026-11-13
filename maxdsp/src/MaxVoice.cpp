#include "maxdsp/MaxVoice.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace maxdsp
{
#include "MaxVoiceData.inc"

    MaxVoice::Macro MaxVoice::macroAt (double pct)
    {
        // measured: Intensity 0 / 25 / 50 / 100 / 150 % (Lab run 2, the reference's own parameters after each render)
        static const double x[5] = { 0, 25, 50, 100, 150 };
        static const Macro m[5] = { { 19, 4, 38, 4, 2, 2, 41 }, { 34, 12, 54, 7, 3, 3, 56 }, { 50, 20, 70, 10, 5, 5, 70 },
                                    { 77, 38, 90, 17, 8, 8, 94 }, { 100, 59, 90, 25, 10, 10, 100 } };
        pct = std::clamp (pct, 0.0, 150.0);
        int i = 0; while (i < 3 && pct > x[i + 1]) ++i;
        const double t = (pct - x[i]) / (x[i + 1] - x[i]);
        auto L = [t] (double a, double b) { return a + (b - a) * t; };
        const Macro& a = m[i]; const Macro& b = m[i + 1];
        return { L (a.compress, b.compress), L (a.drive, b.drive), L (a.air, b.air), L (a.width, b.width),
                 L (a.delay, b.delay), L (a.reverb, b.reverb), L (a.match, b.match) };
    }

    CompModel::Params MaxVoice::fittedDynamics()
    {
        // tools/maxvoice/fit.sh: null-test fit after the tone FIR, reference = Instinct default (Lab run 1).
        // Order: inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup
        // null (Lab run 1, default): levels -20.0 dB, sweep -18 dBFS -16.1 dB, attrel -8.1 dB under the reference render;
        // level steps rms error 0.85 dB
        static const double v[17] = { -3.651, -30.41, 9.72, 25.37, 0.2179, 223.2, 52.3, 508.9, 0.4005, 12.81, 30.11,
                                      1.021, 0.4921, 17.84, 0.5276, 0.06678, 23.25 };
        CompModel::Params p;
        p.inputDb = v[0]; p.thresholdDb = v[1]; p.ratio = v[2]; p.kneeDb = v[3]; p.attackMs = v[4]; p.releaseMs = v[5];
        p.slowAttackMs = v[6]; p.slowReleaseMs = v[7]; p.programRelease = v[8]; p.rmsMs = v[9]; p.scHz = v[10];
        p.h2 = v[11]; p.h3 = v[12]; p.colourGrDb = v[13]; p.lowShelfDb = v[14]; p.highShelfDb = v[15]; p.makeupDb = v[16];
        return p;
    }

    void MaxVoice::prepare (double sampleRate, int)
    {
        sr = sampleRate;
        std::vector<float> h (kVoiceFir, kVoiceFir + sizeof (kVoiceFir) / sizeof (float));
        firPeak = kVoiceFirPeak;
        if (std::abs (sr - 48000.0) > 1.0)
        {
            h = FirConvolver::resample48k (h, sr, kVoiceFirPeak);
            firPeak = (int) std::lround (kVoiceFirPeak * sr / 48000.0);
        }
        fir.prepare (h, 128);
        std::vector<float> d ((size_t) firPeak + 1, 0.0f); d[(size_t) firPeak] = 1.0f; dry.prepare (d, 128);
        comp.prepare (sr);
        setIntensity (intensity);
        reset();
    }

    void MaxVoice::reset() { fir.reset(); dry.reset(); comp.reset(); }

    void MaxVoice::setIntensity (double pct)
    {
        intensity = std::clamp (pct, 0.0, 150.0);
        // the dynamics were fitted at the default (Compress Amount 50). The amount scales the slope above the
        // threshold (not measured per amount yet: Lab run with Compress Amount steps is the next measurement)
        auto p = useCustom ? custom : fittedDynamics();
        const double k = std::clamp (macroAt (intensity).compress / 50.0, 0.0, 1.9);
        const double slope = (1.0 - 1.0 / p.ratio) * k;
        p.ratio = 1.0 / std::max (0.02, 1.0 - std::min (slope, 0.98));
        comp.set (p);
    }

    int MaxVoice::latency() const { return firPeak + fir.latency(); }

    void MaxVoice::process (float* const* ch, int nc, int n)
    {
        const float gin = (float) std::pow (10.0, inDb / 20.0), gout = (float) std::pow (10.0, outDb / 20.0);
        nc = std::min (nc, 2);
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i] * gin;
                const float y = fir.process (x, c), d = dry.process (x, c);   // both run: same latency either way
                ch[c][i] = toneOn ? y : d;
            }
        if (dynOn) { comp.process (ch, nc, n); grDb.store (comp.grDb.load()); }
        else grDb.store (0.0f);
        for (int c = 0; c < nc; ++c)
            for (int i = 0; i < n; ++i) ch[c][i] *= gout;
    }
}
