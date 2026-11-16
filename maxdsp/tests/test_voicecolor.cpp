// Max Voice COLOR (ours): Mix 0 / Drive 0 give the input back exactly; the harmonics at the calibration point sit where
// the reference's measured ones do at vocal level (H2 ~ -35, H3 ~ -55 dB at -12 dBFS); the even/odd knob moves H2 against
// H3; the added part has no DC; a 10 kHz tone folds back little (anti-aliasing). Method: sines at 48 kHz, Hann DFT.
#include <catch_amalgamated.hpp>
#include "maxdsp/VoiceColor.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace maxdsp;

namespace
{
    std::vector<float> voiceLike (int n)
    {
        std::mt19937 r (7); std::normal_distribution<float> d (0.0f, 0.08f);
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i) x[(size_t) i] = 0.2f * (float) std::sin (2 * M_PI * 180.0 * i / 48000.0) + d (r);
        return x;
    }
    double maxDiffDb (const std::vector<float>& a, const std::vector<float>& b)
    {
        double m = 0, e = 0; for (size_t i = 0; i < a.size(); ++i) { m = std::max (m, (double) std::abs (a[i] - b[i])); e = std::max (e, (double) std::abs (a[i])); }
        return 20 * std::log10 (m / e + 1e-30);
    }
}

TEST_CASE ("VoiceColor: mix 0 and drive 0 are the input", "[voicecolor]")
{
    const int n = 48000; auto x = voiceLike (n);
    for (int k = 0; k < 2; ++k)
    {
        VoiceColor c; c.prepare (48000); c.setMode (VoiceColor::Mode::tube); c.setWarmth (3.0);
        if (k == 0) { c.setDrive (60); c.setMix (0); } else { c.setDrive (0); c.setMix (100); }
        auto y = x; float* ch[1] = { y.data() }; c.process (ch, 1, n);
        CHECK (maxDiffDb (x, y) < -100.0);
    }
}

TEST_CASE ("VoiceColor: harmonics at the calibration point and the even/odd knob", "[voicecolor]")
{
    VoiceColor c; c.prepare (48000); c.setMode (VoiceColor::Mode::console); c.setDrive (20);
    auto h = c.harmonics (-12.0);
    std::printf ("COLOR console drive 20 -12 dBFS: H2 %.1f H3 %.1f H4 %.1f H5 %.1f\n", h[1], h[2], h[3], h[4]);
    CHECK (h[1] > -38.0); CHECK (h[1] < -32.0);
    CHECK (h[2] > -60.0); CHECK (h[2] < -50.0);
    // more drive: more of both
    c.setDrive (60); auto h6 = c.harmonics (-12.0);
    std::printf ("COLOR console drive 60: H2 %.1f H3 %.1f\n", h6[1], h6[2]);
    CHECK (h6[1] > h[1] + 4.0); CHECK (h6[2] > h[2] + 8.0);
    // odd only: H2 gone; even rich: H2 up
    c.setDrive (20); c.setEvenOdd (-100); auto ho = c.harmonics (-12.0);
    c.setEvenOdd (100); auto he = c.harmonics (-12.0);
    std::printf ("COLOR odd: H2 %.1f H3 %.1f / even: H2 %.1f H3 %.1f\n", ho[1], ho[2], he[1], he[2]);
    CHECK (ho[1] < -80.0); CHECK (he[1] > h[1] + 4.0);
    for (auto m : { VoiceColor::Mode::tube, VoiceColor::Mode::tape })
    { VoiceColor v; v.prepare (48000); v.setMode (m); auto hm = v.harmonics (-12.0);
      std::printf ("COLOR mode %d: H2 %.1f H3 %.1f\n", (int) m, hm[1], hm[2]); }
}

TEST_CASE ("VoiceColor: no DC added, little aliasing", "[voicecolor]")
{
    VoiceColor c; c.prepare (48000); c.setMode (VoiceColor::Mode::tube); c.setDrive (100); c.setWarmth (0);
    const int n = 48000; std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = 0.3f * (float) std::sin (2 * M_PI * 10000.0 * i / 48000.0);
    auto y = x; float* ch[1] = { y.data() }; c.process (ch, 1, n);
    double dcs = 0; for (int i = n / 2; i < n; ++i) dcs += y[(size_t) i] - x[(size_t) i];
    const double dcDb = 20 * std::log10 (std::abs (dcs / (n / 2)) / 0.3 + 1e-30);
    // the 3rd harmonic of 10 kHz folds to 18 kHz: its level against the fundamental
    auto bin = [&] (double f) { double re = 0, im = 0; const int s = n / 2, k = n - s;
        for (int i = s; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (i - s) / k); re += w * y[(size_t) i] * std::cos (2 * M_PI * f * i / 48000.0); im += w * y[(size_t) i] * std::sin (2 * M_PI * f * i / 48000.0); }
        return std::sqrt (re * re + im * im); };
    const double fold = 20 * std::log10 (bin (18000.0) / bin (10000.0) + 1e-30);
    std::printf ("COLOR drive 100 10 kHz: DC %.1f dB, folded H3 at 18 kHz %.1f dB\n", dcDb, fold);
    CHECK (dcDb < -60.0);
    CHECK (fold < -30.0);
}
