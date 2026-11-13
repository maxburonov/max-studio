// Max Voice (324), first stage: the measured macro, the tone FIR against the measured response, the dynamics against
// the measured level steps (Plugin Lab runs 1 and 2 of the reference chain, docs/maxvoice/lab2.md).
#include "maxdsp/MaxVoice.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

static double toneDbAt (double hz)
{
    // a steady sine at -40 dBFS (dynamics off), gain re 1 kHz
    auto run = [] (double f)
    {
        MaxVoice mv; mv.prepare (48000.0, 512); mv.setDynamicsOn (false);
        const int n = 48000; std::vector<float> L (n), R (n);
        for (int i = 0; i < n; ++i) L[i] = R[i] = (float) (0.01 * std::sin (2 * M_PI * f * i / 48000.0));
        for (int s = 0; s < n; s += 512) { float* ch[2] = { L.data() + s, R.data() + s }; mv.process (ch, 2, std::min (512, n - s)); }
        double e = 0; for (int i = n / 2; i < n; ++i) e += (double) L[i] * L[i];
        return 10 * std::log10 (e / (n / 2) / (0.5 * 1e-4));
    };
    return run (hz) - run (1000.0);
}

TEST_CASE ("Max Voice: the Intensity macro is the measured table", "[maxvoice]")
{
    auto m0 = MaxVoice::macroAt (0), m50 = MaxVoice::macroAt (50), m150 = MaxVoice::macroAt (150);
    CHECK (m0.compress == Catch::Approx (19)); CHECK (m0.match == Catch::Approx (41));
    CHECK (m50.compress == Catch::Approx (50)); CHECK (m50.air == Catch::Approx (70));
    CHECK (m150.drive == Catch::Approx (59)); CHECK (m150.width == Catch::Approx (25));
    CHECK (MaxVoice::macroAt (75).match == Catch::Approx (82));    // between 50 % (70) and 100 % (94)
}

TEST_CASE ("Max Voice: the tone follows the measured response", "[maxvoice]")
{
    // measured on the reference (sweep -18 dBFS, dB re 1 kHz): 80 -19.3, 100 -6.8, 150 -0.2, 3k -1.4, 7k -2.9, 10k -4.1, 15k +1.2
    const double hz[] = { 80, 100, 150, 3000, 7000, 10000, 15000 }, ref[] = { -19.3, -6.8, -0.2, -1.4, -2.9, -4.1, 1.2 };
    for (int i = 0; i < 7; ++i) { INFO (hz[i] << " Hz"); CHECK (toneDbAt (hz[i]) == Catch::Approx (ref[i]).margin (1.5)); }
}

TEST_CASE ("Max Voice: the level steps follow the reference", "[maxvoice]")
{
    // 1 kHz, -48 .. 0 dBFS in 3 dB steps of 0.4 s; measured gain of the reference at -48 / -30 / -18 / -6 / 0 dBFS
    MaxVoice mv; mv.prepare (48000.0, 512);
    const int step = (int) (0.4 * 48000), n = 17 * step; std::vector<float> L (n), R (n);
    for (int i = 0; i < n; ++i) { const double a = std::pow (10.0, (-48 + 3 * (i / step)) / 20.0); L[i] = R[i] = (float) (a * std::sin (2 * M_PI * 1000.0 * i / 48000.0)); }
    std::vector<float> in = L;
    for (int s = 0; s < n; s += 512) { float* ch[2] = { L.data() + s, R.data() + s }; mv.process (ch, 2, std::min (512, n - s)); }
    const int lat = mv.latency();
    auto gain = [&] (int k)
    {
        double eo = 0, ei = 0; for (int i = k * step + step / 4; i < (k + 1) * step - step / 4; ++i) { eo += (double) L[i + lat] * L[i + lat]; ei += (double) in[i] * in[i]; }
        return 10 * std::log10 (eo / ei);
    };
    const int k[] = { 0, 6, 10, 14, 16 }; const double ref[] = { 20.2, 17.9, 12.1, 1.2, -4.3 };
    for (int j = 0; j < 5; ++j) { INFO ("step " << k[j]); CHECK (gain (k[j]) == Catch::Approx (ref[j]).margin (2.0)); }
}

TEST_CASE ("Max Voice: tone off is a pure delay of the same latency", "[maxvoice]")
{
    MaxVoice mv; mv.prepare (48000.0, 512); mv.setToneOn (false); mv.setDynamicsOn (false);
    std::vector<float> L (4096, 0.0f), R (4096, 0.0f); L[10] = R[10] = 1.0f;
    float* ch[2] = { L.data(), R.data() }; mv.process (ch, 2, 4096);
    CHECK (L[(size_t) (10 + mv.latency())] == Catch::Approx (1.0f).margin (1e-4));
    double e = 0; for (int i = 0; i < 4096; ++i) if (i != 10 + mv.latency()) e += (double) L[i] * L[i];
    CHECK (e < 1e-8);
}

// a noise "voice" shaped like the target, with an extra +8 dB resonance at a given frequency
static std::vector<float> shapedNoise (double boostHz, int n)
{
    std::vector<float> x ((size_t) n); unsigned s = 1;
    double z1 = 0, z2 = 0; const double w0 = 2 * M_PI * boostHz / 48000.0, al = std::sin (w0) / (2 * 2.0), A = std::pow (10.0, 8.0 / 40);
    const double a0 = 1 + al / A, b0 = (1 + al * A) / a0, b1 = -2 * std::cos (w0) / a0, b2 = (1 - al * A) / a0, a1 = b1, a2 = (1 - al / A) / a0;
    double p = 0;
    for (int i = 0; i < n; ++i)
    {
        s = s * 1664525u + 1013904223u; const double w = ((s >> 8) / 16777216.0 - 0.5) * 0.2;
        p = 0.97 * p + w;                                         // pink-ish tilt, like a voice falling to the top
        const double y = b0 * p + z1; z1 = b1 * p - a1 * y + z2; z2 = b2 * p - a2 * y; x[(size_t) i] = (float) y;
    }
    return x;
}

TEST_CASE ("Max Voice: Match EQ cuts where the voice is over the target", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0); m.learnStart();
    auto x = shapedNoise (700.0, 48000 * 6);
    m.learnFeed (x.data(), (int) x.size());
    REQUIRE (m.learnStop());
    const auto b = m.band (1);
    CHECK (b.hz > 500); CHECK (b.hz < 1000);                    // the bell finds the resonance
    CHECK (b.db < 0);                                           // and cuts it
}

TEST_CASE ("Max Voice: Match EQ at 0 % or before learning changes nothing", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0);
    std::vector<float> L (2048), R (2048); for (int i = 0; i < 2048; ++i) L[i] = R[i] = (float) std::sin (0.05 * i);
    auto L0 = L; float* ch[2] = { L.data(), R.data() }; m.process (ch, 2, 2048);
    for (int i = 0; i < 2048; ++i) REQUIRE (L[i] == Catch::Approx (L0[i]).margin (1e-6));
    m.learnStart(); auto x = shapedNoise (700.0, 48000 * 3); m.learnFeed (x.data(), (int) x.size()); REQUIRE (m.learnStop());
    m.setAmount (0.0); m.reset(); L = L0; m.process (ch, 2, 2048);
    for (int i = 0; i < 2048; ++i) REQUIRE (L[i] == Catch::Approx (L0[i]).margin (1e-5));
}

TEST_CASE ("Max Voice: Match EQ needs to hear some voice", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0); m.learnStart();
    std::vector<float> quiet (48000 * 2, 1e-5f); m.learnFeed (quiet.data(), (int) quiet.size());
    CHECK_FALSE (m.learnStop()); CHECK_FALSE (m.learnt());
}

TEST_CASE ("Max Voice: a reference vocal becomes the target", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0);
    // the voice has a resonance at 700 Hz; the reference has none: the bell must cut more than with the measured target
    m.learnStart(); auto v = shapedNoise (700.0, 48000 * 6); m.learnFeed (v.data(), (int) v.size()); REQUIRE (m.learnStop());
    const double withTarget = m.band (1).db;
    m.learnStart (VoiceMatchEq::Learn::reference); auto r = shapedNoise (8000.0, 48000 * 6); m.learnFeed (r.data(), (int) r.size());
    REQUIRE (m.learnStop()); REQUIRE (m.hasReference());
    CHECK (m.band (1).hz > 500); CHECK (m.band (1).hz < 1000);
    CHECK (m.band (1).db < -2.0);
    CHECK (m.band (1).db != Catch::Approx (withTarget));
    // the voice learnt again on the reference itself: nothing (or nearly nothing) left to correct
    m.learnStart(); m.learnFeed (r.data(), (int) r.size()); REQUIRE (m.learnStop());
    for (int i = 0; i < 3; ++i) CHECK (std::abs (m.band (i).db) < 1.5);
    // and the restore path gives the same bands
    VoiceMatchEq m2; m2.prepare (48000.0); m2.setReferenceSpectrum (m.referenceDb()); m2.setVoiceSpectrum (m.voiceDb());
    for (int i = 0; i < 3; ++i) CHECK (m2.band (i).db == Catch::Approx (m.band (i).db).margin (1e-6));
    m.clearReference(); CHECK_FALSE (m.hasReference());
}
