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

TEST_CASE ("VoiceSpectralTame: at 0 % it gives the input back (delayed by its frame); it turns a ringing band down", "[voicetame]")
{
    auto x = noise (48000 * 4, 5);
    {
        VoiceSpectralTame s; s.prepare (48000.0); s.setAmount (0);
        std::vector<float> y (x); y.resize (x.size() + (size_t) s.latency(), 0.0f);
        float* ch[1] = { y.data() };
        for (size_t i = 0; i < y.size(); i += 512) { ch[0] = y.data() + i; s.process (ch, 1, (int) std::min<size_t> (512, y.size() - i)); }
        double e = 0, r = 0;
        for (size_t i = 4096; i < x.size(); ++i) { const double d = y[i + (size_t) s.latency()] - x[i]; e += d * d; r += x[i] * (double) x[i]; }
        CHECK (10 * std::log10 (e / r + 1e-30) < -100.0);
    }
    ring (x, 3000.0);
    VoiceSpectralTame s; s.prepare (48000.0);
    std::vector<float> y (x); y.resize (x.size() + (size_t) s.latency(), 0.0f);
    float* ch[1] = { y.data() };
    for (size_t i = 0; i < y.size(); i += 512) { ch[0] = y.data() + i; s.process (ch, 1, (int) std::min<size_t> (512, y.size() - i)); }
    // the level at 3 kHz against 1.5 kHz (the plain noise there), before and after
    auto band = [] (const float* v, size_t n, double hz)
    {
        double re = 0, im = 0, e = 0;
        for (size_t i = 0; i < n; ++i)
        {   // a 1/6-octave-ish probe: Goertzel-free, the energy of a 2nd-order band-pass
            (void) re; (void) im; e += 0;
        }
        // band-pass Q 6 around hz
        const double w = 2 * 3.14159265358979 * hz / 48000.0, al = std::sin (w) / 12.0, a0 = 1 + al;
        const double b0 = al / a0, b2 = -al / a0, a1 = -2 * std::cos (w) / a0, a2 = (1 - al) / a0;
        double z1 = 0, z2 = 0;
        for (size_t i = 0; i < n; ++i) { const double y = b0 * v[i] + z1; z1 = -a1 * y + z2; z2 = b2 * v[i] - a2 * y; if (i > n / 4) e += y * y; }
        return 10 * std::log10 (e + 1e-20);
    };
    const size_t n = x.size();
    const double before = band (x.data(), n, 3000) - band (x.data(), n, 1500);
    const double after = band (y.data() + s.latency(), n, 3000) - band (y.data() + s.latency(), n, 1500);
    CHECK (after < before - 4.0);
}

TEST_CASE ("VoiceResonances dynamic: a band cuts only while it rings", "[voicetame]")
{
    // learnt on noise with a ringing band; then played: plain noise (no cut wanted) and the ringing noise (cut)
    auto r = noise (48000 * 6, 7); ring (r, 2500.0);
    VoiceResonances v; v.prepare (48000.0);
    REQUIRE (v.learn (r.data(), (int) r.size(), 48000.0) >= 1);
    // the normal level of the band: learnt on plain noise, so the ringing noise stands out over it
    auto plain = noise (48000 * 6, 8);
    v.learnNormals (plain.data(), (int) plain.size(), 48000.0);
    v.setDynamic (true);
    // the energy around the band (band-pass Q 4 at the learnt frequency)
    const double fz = v.cuts()[0].hz;
    auto energy = [fz] (const std::vector<float>& a)
    {
        const double w = 2 * 3.14159265358979 * fz / 48000.0, al = std::sin (w) / 8.0, a0 = 1 + al;
        const double b0 = al / a0, b2 = -al / a0, a1 = -2 * std::cos (w) / a0, a2 = (1 - al) / a0;
        double z1 = 0, z2 = 0, e = 0;
        for (size_t i = 0; i < a.size(); ++i) { const double y = b0 * a[i] + z1; z1 = -a1 * y + z2; z2 = b2 * a[i] - a2 * y; if (i > a.size() / 2) e += y * y; }
        return 10 * std::log10 (e);
    };
    std::vector<float> p (plain); { float* ch[1] = { p.data() }; v.reset(); v.process (ch, 1, (int) p.size()); }
    CHECK (std::abs (energy (p) - energy (plain)) < 0.5);
    std::vector<float> q (r); { float* ch[1] = { q.data() }; v.reset(); v.process (ch, 1, (int) q.size()); }
    CHECK (energy (q) < energy (r) - 2.0);
}
