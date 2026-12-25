// The big test of 2026-12-26: Max A-Type (19, 39), Max G-Bus (39)
#include "maxdsp/AType.h"
#include "maxdsp/GBus.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <functional>
#include <vector>

using namespace maxdsp;
namespace
{
    constexpr double pi = 3.14159265358979323846;
    std::vector<float> sine (int n, double hz, double a) { std::vector<float> v ((size_t) n); for (int i = 0; i < n; ++i) v[(size_t) i] = (float) (a * std::sin (2 * pi * hz * i / 48000.0)); return v; }
    double db (const std::vector<float>& v, int from) { double e = 0; for (size_t i = (size_t) from; i < v.size(); ++i) e += (double) v[i] * v[i]; return 10 * std::log10 (2 * e / (double) (v.size() - (size_t) from) + 1e-30); }
    // the largest second difference after `from`: a step in the sound stands out of a 200 Hz sine there
    double roughness (const std::vector<float>& v, int from) { double w = 0; for (size_t i = (size_t) from; i + 1 < v.size(); ++i) w = std::max (w, std::abs ((double) v[i + 1] - 2.0 * v[i] + v[i - 1])); return w; }
}

TEST_CASE ("Max A-Type: Link off gives each side its own gain; the old sound keeps the common one", "[atype][pluginfix]")
{
    auto gains = [] (bool own, int mode, double l, double r)
    {
        AType a; AType::Knobs k; k.mode = mode; k.amount = 0.5; k.scLink = false; k.ownSides = own; a.prepare (48000); a.setKnobs (k);
        auto L = sine (48000, 1000, std::pow (10.0, l / 20)), R = sine (48000, 1000, std::pow (10.0, r / 20)); float* p[2] = { L.data(), R.data() };
        a.process (p, 2, 48000); return std::pair { db (L, 24000) - l, db (R, 24000) - r };
    };
    for (int mode = 0; mode < AType::numModes; ++mode)
    {
        const auto old = gains (false, mode, -40, -6), now = gains (true, mode, -40, -6), left = gains (true, mode, -40, -40), right = gains (true, mode, -6, -6); INFO (mode);
        CHECK (old.first == Catch::Approx (old.second).margin (0.05));
        CHECK (now.first == Catch::Approx (left.first).margin (0.02)); CHECK (now.second == Catch::Approx (right.second).margin (0.02));
    }
}

TEST_CASE ("Max A-Type and Max G-Bus: level knobs and the mode switch make no steps", "[atype][gbus][pluginfix]")
{
    auto run = [] (const std::function<void (AType&, AType::Knobs&, int)>& move)
    {
        AType a; AType::Knobs k; k.mode = AType::air; a.prepare (48000); a.setKnobs (k); auto L = sine (48000, 200, 0.25), R = L;
        for (int i = 0; i < 48000; i += 480) { if (i >= 24000) move (a, k, i / 480); float* p[2] = { L.data() + i, R.data() + i }; a.process (p, 2, 480); }
        return roughness (L, 20000);
    };
    const double rest = run ([] (AType&, AType::Knobs&, int) {});
    CHECK (run ([] (AType& a, AType::Knobs& k, int b) { k.outputDb = b % 2 ? -3 : 3; a.setKnobs (k); }) < rest * 6 + 0.0005);
    CHECK (run ([] (AType& a, AType::Knobs& k, int b) { k.mix = b % 2 ? 0.2 : 1.0; a.setKnobs (k); }) < rest * 6 + 0.0005);
    CHECK (run ([] (AType& a, AType::Knobs& k, int b) { if (b % 10 == 0) { k.mode = (k.mode + 1) % 3; a.setKnobs (k); } }) < 0.01);
    GBus g; GBus::Knobs k; g.prepare (48000); g.setKnobs (k); auto L = sine (48000, 200, 0.05), R = L;
    for (int i = 0; i < 48000; i += 480) { if (i >= 24000) { k.makeupDb = i / 480 % 2 ? 0 : 6; g.setKnobs (k); } float* p[2] = { L.data() + i, R.data() + i }; g.process (p, 2, 480); }
    CHECK (roughness (L, 20000) < 0.0006);
}

TEST_CASE ("Max A-Type: a mode change ends at the new mode's sound", "[atype][pluginfix]")
{
    AType a, b; AType::Knobs k; k.mode = AType::excite; for (auto* t : { &a, &b }) t->prepare (48000);
    a.setKnobs (k); auto L = sine (96000, 700, 0.2), R = L, L2 = L, R2 = L; k.mode = AType::crush; b.setKnobs (k);
    for (int i = 0; i < 96000; i += 480) { if (i == 4800) a.setKnobs (k); float* p[2] = { L.data() + i, R.data() + i }; a.process (p, 2, 480); float* q[2] = { L2.data() + i, R2.data() + i }; b.process (q, 2, 480); }
    double d = 0; for (size_t i = 72000; i < 96000; ++i) d = std::max (d, (double) std::abs (L[i] - L2[i])); CHECK (d < 1e-4);
}

#include "maxdsp/BreathControl.h"
#include "maxdsp/Tape.h"
TEST_CASE ("Max Breath: Auto-learn off keeps the learnt levels over a reset and gets saved ones back", "[breath][pluginfix]")
{
    BreathControl b; BreathControl::Settings s; b.set (s); b.prepare (48000, 512);
    std::vector<float> v (48000 * 4); for (size_t i = 0; i < v.size(); ++i) { double x = 0; for (int h = 1; h < 6; ++h) x += std::sin (2 * pi * 180 * h * (double) i / 48000) / h; v[i] = (float) (0.15 * x); }
    float* p[1] = { v.data() }; b.process (p, 1, (int) v.size()); REQUIRE (b.learned.load());
    const float voice = b.voiceDb.load(), room = b.floorDb.load();
    s.learn = false; b.set (s); b.reset(); CHECK (b.learned.load()); CHECK (b.voiceDb.load() == voice); CHECK (b.floorDb.load() == room);
    std::vector<float> quiet (48000, 0.0f); float* q[1] = { quiet.data() }; b.process (q, 1, 48000); CHECK (std::abs (b.voiceDb.load() - voice) < 0.51f);
    BreathControl c; c.set (s); c.prepare (48000, 512); CHECK (! c.learned.load()); c.recall (voice, room); CHECK (c.learned.load()); CHECK (c.voiceDb.load() == voice);
    s.keep = false; b.set (s); b.reset(); CHECK (! b.learned.load());                 // (a project saved before)
}
TEST_CASE ("Max Tape: Input makes no steps", "[tape][pluginfix]")
{
    auto run = [] (bool move)
    {
        Tape t; Tape::Knobs k; k.wow = 0; t.prepare (48000, 512); t.setKnobs (k); t.reset(); auto L = sine (48000, 200, 0.05), R = L;
        for (int i = 0; i < 48000; i += 480) { if (move && i >= 24000) { k.inputDb = i / 480 % 2 ? 0 : 3; t.setKnobs (k); } float* p[2] = { L.data() + i, R.data() + i }; t.process (p, 2, 480); }
        return roughness (L, 20000);
    };
    CHECK (run (true) < run (false) * 1.8);
}
