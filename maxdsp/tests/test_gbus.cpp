#include "maxdsp/GBus.h"
#include <catch_amalgamated.hpp>
#include <algorithm>
#include <string>
#include <cmath>
#include <vector>

using maxdsp::GBus;
namespace
{
    // a 1 kHz sine at `rmsDb` through GBus for `seconds`; returns the output rms (dB) of the last 100 ms
    double sineThrough (GBus::Knobs k, double rmsDb, double seconds = 1.0)
    {
        GBus g; g.prepare (48000.0); g.setKnobs (k); g.reset();
        const int n = (int) (seconds * 48000.0);
        std::vector<float> l ((size_t) n), r ((size_t) n);
        const double a = std::pow (10.0, rmsDb / 20.0) * std::sqrt (2.0);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (a * std::sin (2.0 * 3.14159265358979 * 1000.0 * i / 48000.0));
        for (int i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; g.process (ch, 2, std::min (512, n - i)); }
        double s = 0; for (int i = n - 4800; i < n; ++i) s += (double) l[(size_t) i] * l[(size_t) i];
        return 10.0 * std::log10 (s / 4800.0);
    }
}

TEST_CASE ("G-Bus is clean and exact below the threshold (measured: no reduction, make-up exact)")
{
    GBus::Knobs k; k.makeupDb = 7.5;
    CHECK (sineThrough (k, -45.0) == Catch::Approx (-45.0 + 7.5).margin (0.02));
}

TEST_CASE ("G-Bus static curve follows the Plugin Lab levels (threshold -15, ratio 2, attack 1 ms, AUTO)")
{
    GBus::Knobs k; k.thresholdDb = -15; k.makeupDb = 0;
    // reference gain at -21 / -12 / -3 dBFS rms after 0.4 s steps: -6.4 / -11.4 / -17.3 dB (levels.wav);
    // a held tone here (2 s), so the AUTO slow capacitor has charged a little further
    CHECK (sineThrough (k, -21.0, 0.4) + 21.0 == Catch::Approx (-6.4).margin (1.0));
    CHECK (sineThrough (k, -3.0, 0.4) + 3.0 == Catch::Approx (-17.3).margin (1.5));
}

TEST_CASE ("G-Bus threshold knob moves the curve 1:1")
{
    GBus::Knobs a; a.thresholdDb = 0; a.makeupDb = 0; a.release = 0;
    GBus::Knobs b = a; b.thresholdDb = -7.5;
    CHECK (sineThrough (a, -10.0) - sineThrough (b, -17.5) == Catch::Approx (7.5).margin (0.3));
}

TEST_CASE ("G-Bus auto fade: linear in dB, -80 dB over the fade time")
{
    GBus::Knobs k; k.thresholdDb = 15; k.makeupDb = 0; k.fadeOut = true; k.fadeSeconds = 10.0;
    CHECK (sineThrough (k, -40.0, 2.5) == Catch::Approx (-40.0 - 80.0 * 2.45 / 10.0).margin (0.6));
}

#include "maxdsp/GBusPresets.h"
TEST_CASE ("G-Bus presets: 32 read from the reference's panel, all within the knobs' ranges, the Default as calibrated")
{
    const auto& ps = maxdsp::gbusPresets();
    CHECK (ps.size() == 32);
    for (auto& p : ps)
    {
        CHECK (p.thresholdDb >= -15.0); CHECK (p.thresholdDb <= 15.0);
        CHECK (p.makeupDb >= 0.0); CHECK (p.makeupDb <= 15.0);
        CHECK (p.attack >= 0); CHECK (p.attack < GBus::numAttack);
        CHECK (p.release >= 0); CHECK (p.release < GBus::numRelease);
        CHECK (p.ratio >= 0); CHECK (p.ratio < GBus::numRatio);
    }
    CHECK (std::string (ps[2].name) == "Default");
    CHECK (ps[2].thresholdDb == Catch::Approx (0.0).margin (0.3));
    CHECK (ps[2].makeupDb == Catch::Approx (3.1).margin (0.3));
    CHECK (ps[2].attack == 2); CHECK (ps[2].release == 4); CHECK (ps[2].ratio == 0);
}

// (2026-12-26, app6-8) IN crossfades: no step; as it was without setSoftIn
TEST_CASE ("GBus: IN on and off without a click")
{
    using namespace maxdsp;
    const double sr = 48000; const int n = 48128, at = 24064;
    auto step = [&] (bool soft, bool to)
    {
        std::vector<float> l ((size_t) n), r; for (int i = 0; i < n; ++i) l[(size_t) i] = (float) (0.3 * std::sin (2 * 3.14159265358979 * 150 * i / sr)); r = l;
        GBus g; g.setSoftIn (soft); g.prepare (sr); GBus::Knobs k; k.thresholdDb = -15; k.makeupDb = 6; k.in = ! to; g.setKnobs (k);
        for (int i = 0; i < n; i += 512) { if (i == at) { k.in = to; g.setKnobs (k); } float* c[2] = { l.data() + i, r.data() + i }; g.process (c, 2, 512); }
        double m = 0; for (int i = at - 4; i < at + 1200; ++i) m = std::max (m, std::abs ((double) l[(size_t) i] - 2.0 * l[(size_t) i - 1] + l[(size_t) i - 2]));
        return m;
    };
    const double own = 0.6 * std::pow (2 * 3.14159265358979 * 150 / sr, 2);         // a sine of 0.6: its own curve
    for (bool to : { false, true }) { INFO (to << ": " << step (false, to) << " -> " << step (true, to)); CHECK (step (true, to) < 2.0 * own); }
}
