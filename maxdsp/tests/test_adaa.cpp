// (2026-11-14, review AE7) the band-limited tanh: what it removes and what it leaves alone.
// Method: a sine through plain tanh and through TanhResidualAdaa at 48 kHz; Blackman-Harris windowed single-bin DFT
// at the fundamental and at the folded harmonics (10 kHz: 3rd -> 18 kHz, 5th -> 2 kHz); levels in dB re fundamental.
#include <catch_amalgamated.hpp>
#include "maxdsp/Adaa.h"
#include "maxdsp/Enhancer.h"
#include <cmath>
#include <vector>

namespace
{
    constexpr double sr = 48000.0, pi = 3.14159265358979323846;

    double bin (const std::vector<double>& y, double f)
    {
        const size_t n = y.size(); double re = 0, im = 0, ws = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const double t = (double) i / (double) (n - 1);
            const double w = 0.35875 - 0.48829 * std::cos (2 * pi * t) + 0.14128 * std::cos (4 * pi * t) - 0.01168 * std::cos (6 * pi * t);
            re += w * y[i] * std::cos (2 * pi * f * (double) i / sr); im += w * y[i] * std::sin (2 * pi * f * (double) i / sr); ws += w;
        }
        return 2 * std::sqrt (re * re + im * im) / ws;
    }

    struct Result { double fund, alias18k, alias2k; };
    Result run (double hz, double drive, bool adaa)
    {
        maxdsp::TanhResidualAdaa a;
        std::vector<double> y (65536);
        for (size_t i = 0; i < y.size(); ++i)
        {
            const double u = drive * std::sin (2 * pi * hz * (double) i / sr);
            y[i] = adaa ? a (u) : std::tanh (u);
        }
        const double f = bin (y, hz);
        return { f, 20 * std::log10 (bin (y, 18000) / f), 20 * std::log10 (bin (y, 2000) / f) };
    }
}

TEST_CASE ("ADAA tanh: folded harmonics of a 10 kHz tone come down", "[adaa]")
{
    for (double drive : { 1.0, 2.0, 4.0 })
    {
        const auto plain = run (10000, drive, false), aa = run (10000, drive, true);
        INFO ("drive " << drive << ": 18k " << plain.alias18k << " -> " << aa.alias18k << " dBc, 2k " << plain.alias2k << " -> " << aa.alias2k << " dBc");
        CHECK (aa.alias2k < plain.alias2k - 12.0);
        CHECK (aa.alias18k < plain.alias18k - 6.0);
    }
}

TEST_CASE ("ADAA tanh: below saturation and at low frequencies it is tanh", "[adaa]")
{
    // 100 Hz, driven to 1: the band-limited one stays within 0.05 dB of tanh at the fundamental
    const auto plain = run (100, 1.0, false), aa = run (100, 1.0, true);
    CHECK (std::abs (20 * std::log10 (aa.fund / plain.fund)) < 0.05);
    // a quiet signal passes unchanged (the linear part is sample-exact)
    maxdsp::TanhResidualAdaa a;
    double worst = 0;
    for (int i = 0; i < 48000; ++i) { const double u = 0.001 * std::sin (2 * pi * 5000 * i / sr); worst = std::max (worst, std::abs (a (u) - u)); }
    CHECK (worst < 1.0e-9);
}

TEST_CASE ("Max Glow warmth: the 5th harmonic of 10 kHz no longer folds to 2 kHz at -31 dBc", "[adaa][enhancer]")
{
    maxdsp::Enhancer e; e.prepare (sr);
    auto s = maxdsp::Enhancer::referenceProfile (0, true, 0.4); s.warmth = 1.0; s.autoGain = false; e.set (s);
    const int n = 1 << 17;
    std::vector<float> l (n), r (n);
    for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.5 * std::sin (2 * pi * 10000 * i / sr));
    for (int o = 0; o < n; o += 512) { float* ch[2] = { l.data() + o, r.data() + o }; e.process (ch, 2, 512); }
    std::vector<double> y (l.begin() + n / 2, l.end());
    const double f = bin (y, 10000), a2 = 20 * std::log10 (bin (y, 2000) / f);
    INFO ("2 kHz alias " << a2 << " dBc (plain tanh measured -31.2)");
    CHECK (a2 < -45.0);
}
