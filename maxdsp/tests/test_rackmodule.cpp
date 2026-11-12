#include "maxdsp/RackModule.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;
namespace
{
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> tone (int n, double hz, double a) { std::vector<float> v ((size_t) n); for (int i = 0; i < n; ++i) v[(size_t) i] = (float) (a * std::sin (2 * pi * hz * i / 48000.0)); return v; }
    void run (RackModule& m, std::vector<float>& l, std::vector<float>& r, int blk = 480)
    {
        for (int i = 0; i < (int) l.size(); i += blk) { float* ch[2] = { l.data() + i, r.data() + i }; m.process (ch, 2, std::min (blk, (int) l.size() - i)); }
    }
}

TEST_CASE ("Every rack module this build has fits for is created and runs a vocal-level signal sanely", "[rack][rackmodule]")
{
    const auto names = RackModule::names();
    CHECK (names.size() >= 24);
    for (auto& n : names)
    {
        RackModule m; INFO (n); REQUIRE (m.create (n, 48000.0));
        auto l = tone (24000, 220, 0.25), r = l; run (m, l, r);
        double pk = 0; bool fin = true; for (float v : l) { fin = fin && std::isfinite (v); pk = std::max (pk, (double) std::abs (v)); }
        CHECK (fin); CHECK (pk < 8.0); CHECK (pk > 1e-5);
    }
}

TEST_CASE ("Trimmer is an exact gain and polarity", "[rack][rackmodule]")
{
    RackModule m; REQUIRE (m.create ("Trimmer", 48000)); m.setKnob ("Trim", -6.0); m.setChoice ("PhaseReverse", "On"); m.reset();
    auto l = tone (4800, 1000, 0.5), r = l, x = l; run (m, l, r);
    for (int i = 0; i < 4800; ++i) CHECK (l[(size_t) i] == Catch::Approx (-x[(size_t) i] * std::pow (10.0, -6.0 / 20.0)).margin (1e-6));
}

TEST_CASE ("A curve module at a measured setting is that setting's chain; Mix 0 is the dry signal delayed", "[rack][rackmodule]")
{
    RackModule m; REQUIRE (m.create ("Hollywood", 48000)); m.setKnob ("Saturation", 6.63); m.reset();
    const auto* md = rackcurve::find ("Hollywood"); const auto* s = rackcurve::setting (*md, "Saturation_-_6.63"); REQUIRE (s != nullptr);
    RackCurveChain c; c.prepare (*s, 48000); c.reset();
    auto l = tone (9600, 300, 0.4), r = l, x = l; run (m, l, r);
    double e = 0, ref = 0;
    for (int i = 0; i < 9600; ++i) { const double y = c.process (x[(size_t) i], 0); if (i > 4800) { e += (l[(size_t) i] - y) * (l[(size_t) i] - y); ref += y * y; } }
    CHECK (10 * std::log10 (e / ref) < -90.0);
    RackModule d; REQUIRE (d.create ("Hollywood", 48000)); d.setKnob ("Mix", 0.0); d.reset();
    auto l2 = tone (9600, 300, 0.4), r2 = l2; run (d, l2, r2);
    const int L = d.latency(); double e2 = 0; for (int i = 4800; i < 9600; ++i) e2 = std::max (e2, (double) std::abs (l2[(size_t) i] - x[(size_t) (i - L)]));
    CHECK (e2 < 1e-6);
}

TEST_CASE ("Moving a curve module's knob while playing makes no click", "[rack][rackmodule]")
{
    RackModule m; REQUIRE (m.create ("London", 48000)); m.reset();
    auto l = tone (48000, 220, 0.3), r = l; double worst = 0, prev = 0;
    for (int i = 0; i < 48000; i += 480)
    {
        if (i == 24000) m.setKnob ("Saturation", 7.75);
        float* ch[2] = { l.data() + i, r.data() + i }; m.process (ch, 2, 480);
        for (int j = i; j < i + 480; ++j) { if (j > 4800) worst = std::max (worst, std::abs (l[(size_t) j] - prev)); prev = l[(size_t) j]; }
    }
    CHECK (worst < 0.06);   // a 220 Hz sine near 0.3 .. 0.6 moves at most ~0.02 per sample; a click would be far more
}

TEST_CASE ("An EQ module's gain knob gives its measured band; Output is an exact gain", "[rack][rackmodule]")
{
    RackModule m; REQUIRE (m.create ("FG-S", 48000)); m.setKnob ("HF Gain", 15.0); m.setKnob ("Output", 0.0); m.reset();
    const auto* md = rackeq::find ("FG-S"); RackEqBand b; b.set (*md, "HF_Gain", 15.0, 48000);
    ParallelBank base; base.set (md->g0, std::vector<Sos> (md->par, md->par + md->numPar), 48000);
    auto l = tone (48000, 8000, 0.1), r = l; run (m, l, r);
    double e = 0; for (int i = 24000; i < 48000; ++i) e += (double) l[(size_t) i] * l[(size_t) i];
    CHECK (10 * std::log10 (e / 24000 / (0.1 * 0.1 / 2)) == Catch::Approx (base.magnitudeDb (8000) + b.magnitudeDb (8000)).margin (0.05));
}

TEST_CASE ("An EQ module's measured filter position works (FG-S HPF 113: about -19 dB at 60 Hz, flat at 1 kHz)", "[rack][rackmodule]")
{
    auto levelAt = [] (RackModule& m, double hz)
    {
        m.reset(); auto l = tone (48000, hz, 0.1), r = l; run (m, l, r);
        double e = 0; for (int i = 24000; i < 48000; ++i) e += (double) l[(size_t) i] * l[(size_t) i];
        return 10 * std::log10 (e / 24000 / (0.1 * 0.1 / 2));
    };
    RackModule off; REQUIRE (off.create ("FG-S", 48000));
    RackModule hp; REQUIRE (hp.create ("FG-S", 48000)); hp.setKnob ("HPF", 113.0);
    CHECK (levelAt (hp, 60) - levelAt (off, 60) == Catch::Approx (-19.3).margin (0.6));
    CHECK (levelAt (hp, 1000) - levelAt (off, 1000) == Catch::Approx (0.0).margin (0.1));
    CHECK (hp.latency() == off.latency());   // the filter part is always in: switching it never moves the latency
}

TEST_CASE ("Each module lists its controls with a sound, and every listed control can be set", "[rack][rackmodule]")
{
    for (auto& n : RackModule::names())
    {
        const auto cs = RackModule::controlsOf (n); INFO (n);
        CHECK (! cs.empty());
        RackModule m; REQUIRE (m.create (n, 48000));
        for (auto& c : cs) { if (c.isSwitch) { REQUIRE (! c.words.empty()); m.setChoice (c.name, c.words.back()); } else { CHECK (c.lo <= c.def); CHECK (c.def <= c.hi); m.setKnob (c.name, c.hi); } }
        auto l = tone (9600, 220, 0.2), r = l; run (m, l, r);
        bool fin = true; for (float v : l) fin = fin && std::isfinite (v); CHECK (fin);
    }
}

// (306, Lab 1.6) a band's frequency knob moves the measured band: FG-S HMF at +12 dB, the boost follows the knob
TEST_CASE ("rack module: FG-S HMF frequency moves the band", "[rackmodule][shape]")
{
    auto level = [] (maxdsp::RackModule& m, double hz)
    {
        m.reset(); const int N = 48000; std::vector<float> l (N), r (N);
        for (int i = 0; i < N; ++i) l[i] = r[i] = 0.1f * (float) std::sin (2 * 3.141592653589793 * hz * i / 48000.0);
        float* p[2] = { l.data(), r.data() }; m.process (p, 2, N);
        double e = 0; for (int i = N / 2; i < N; ++i) e += (double) l[i] * l[i];
        return 10 * std::log10 (e / (N / 2)) - 10 * std::log10 (0.005);
    };
    maxdsp::RackModule m; REQUIRE (m.create ("FG-S", 48000.0));
    m.setKnob ("HMF_Gain", 12.0);
    const double atDefault = level (m, 2300.0), lowDefault = level (m, 800.0);
    m.setKnob ("HMF_Frequency", 600.0);
    const double atMoved = level (m, 2300.0), lowMoved = level (m, 800.0);
    INFO ("2.3 kHz " << atDefault << " -> " << atMoved << " dB, 800 Hz " << lowDefault << " -> " << lowMoved << " dB");
    CHECK (lowMoved > lowDefault + 4.0);   // the boost came down to ~800 Hz
    CHECK (atMoved < atDefault - 4.0);
    bool found = false; for (auto& c : maxdsp::RackModule::controlsOf ("FG-S")) found |= c.name == "HMF_Frequency";
    CHECK (found);
}
