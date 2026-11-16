// Max Voice Tame (ours): the resonance finder cuts a ringing band and leaves a clean voice alone; the de-esser turns
// down only the "s" moments. Method: synthetic signals at 48 kHz, levels by the energy over the second half.
#include <catch_amalgamated.hpp>
#include "maxdsp/VoiceTame.h"
#include <cmath>
#include <random>
#include <vector>

using namespace maxdsp;

namespace
{
    std::vector<float> noise (int n, unsigned seed)
    {
        std::mt19937 r (seed); std::normal_distribution<float> d (0.0f, 0.1f);
        std::vector<float> x ((size_t) n); for (auto& v : x) v = d (r); return x;
    }
    // a 2nd-order resonator (bell +12 dB, Q 8) on the signal
    void ring (std::vector<float>& x, double hz)
    {
        const double A = std::pow (10.0, 12.0 / 40.0), w = 2 * 3.14159265358979 * hz / 48000.0, al = std::sin (w) / 16.0, a0 = 1 + al / A;
        const double b0 = (1 + al * A) / a0, b1 = -2 * std::cos (w) / a0, b2 = (1 - al * A) / a0, a1 = b1, a2 = (1 - al / A) / a0;
        double z1 = 0, z2 = 0; for (auto& v : x) { const double y = b0 * v + z1; z1 = b1 * v - a1 * y + z2; z2 = b2 * v - a2 * y; v = (float) y; }
    }
}

TEST_CASE ("VoiceResonances: finds a ringing band and cuts it; clean noise gets nothing", "[voicetame]")
{
    auto x = noise (48000 * 6, 1);
    VoiceResonances r; r.prepare (48000.0);
    CHECK (r.learn (x.data(), (int) x.size(), 48000.0) == 0);
    ring (x, 2500.0);
    REQUIRE (r.learn (x.data(), (int) x.size(), 48000.0) >= 1);
    CHECK (std::abs (std::log2 (r.cuts()[0].hz / 2500.0)) < 1.0 / 12.0);
    CHECK (r.cuts()[0].db < -4.0);
}

TEST_CASE ("VoiceDeEsser: an 's' burst is turned down, the normal tone is not", "[voicetame]")
{
    const double sr = 48000.0;
    const int n = (int) (sr * 4);
    std::vector<float> x ((size_t) n);
    std::mt19937 rng (3); std::normal_distribution<float> d (0.0f, 1.0f);
    // a voiced tone (300 Hz + harmonics) all the way, with short bright noise bursts ("s") every second
    for (int i = 0; i < n; ++i)
    {
        double v = 0; for (int h = 1; h <= 8; ++h) v += 0.1 / h * std::sin (2 * 3.14159265358979 * 300 * h * i / sr);
        x[(size_t) i] = (float) v;
    }
    std::vector<float> s ((size_t) n, 0.0f);
    for (int b = 0; b < 4; ++b) for (int i = 0; i < (int) (0.12 * sr); ++i) s[(size_t) (b * (int) sr + (int) (0.5 * sr) + i)] = 0.15f * d (rng);
    { // the bursts high-passed (the "s" band)
        VoiceDeEsser tmp; (void) tmp;
        double y1 = 0, x1 = 0; for (auto& v : s) { const double y = 0.75 * (y1 + v - x1); x1 = v; y1 = y; v = (float) y; }
    }
    std::vector<float> in ((size_t) n); for (int i = 0; i < n; ++i) in[(size_t) i] = x[(size_t) i] + s[(size_t) i];
    VoiceDeEsser de; de.prepare (sr); de.learn (in.data(), n, sr); de.setAmount (100);
    std::vector<float> out (in); float* ch[1] = { out.data() }; de.process (ch, 1, n);
    auto energy = [&] (const std::vector<float>& v, int a, int b) { double e = 0; for (int i = a; i < b; ++i) e += v[(size_t) i] * (double) v[(size_t) i]; return 10 * std::log10 (e + 1e-20); };
    // inside a burst (the 3rd), and in a stretch of normal tone (between bursts)
    const int ba = (int) (2.53 * sr), bb = (int) (2.6 * sr), na = (int) (2.8 * sr), nb = (int) (3.3 * sr);
    CHECK (energy (out, ba, bb) < energy (in, ba, bb) - 3.0);
    CHECK (std::abs (energy (out, na, nb) - energy (in, na, nb)) < 0.5);
}
