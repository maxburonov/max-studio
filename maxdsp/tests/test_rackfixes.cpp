// The big test of 2026-12-26, the rack: findings plugins-3, 6, 11, 25
#include "maxdsp/RackModule.h"
#include <catch_amalgamated.hpp>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>

using namespace maxdsp;

// allocations of the thread that asks for the count
static thread_local bool counting = false; static thread_local int allocations = 0;
#ifndef MAXDSP_TSAN     // (the thread sanitizer has its own)
void* operator new (std::size_t n) { if (counting) ++allocations; if (void* p = std::malloc (n > 0 ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new (std::size_t n, const std::nothrow_t&) noexcept { if (counting) ++allocations; return std::malloc (n > 0 ? n : 1); }     // (c8-7) std::stable_sort takes this one
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, const std::nothrow_t&) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
#endif

namespace
{
    constexpr double pi = 3.14159265358979323846;
    // level in dB of a sine through the module (the second half)
    double level (RackModule& m, double sr, double hz, double a = 0.1)
    {
        m.reset(); const int n = (int) (0.5 * sr); std::vector<float> l ((size_t) n), r;
        for (int i = 0; i < n; ++i) l[(size_t) i] = (float) (a * std::sin (2 * pi * hz * i / sr));
        r = l; float* p[2] = { l.data(), r.data() }; m.process (p, 2, n);
        double re = 0, im = 0; for (int i = n / 2; i < n; ++i) { re += l[(size_t) i] * std::cos (2 * pi * hz * i / sr); im += l[(size_t) i] * std::sin (2 * pi * hz * i / sr); }
        return 20 * std::log10 (2 * std::hypot (re, im) / (n - n / 2) / a + 1e-12);
    }
    const char* curveModules[] { "Hollywood", "London", "New_York", "VCC_Channel", "VCC_MixBuss", "FG-73", "FG-76", "Blackbird_Studio", "Classic_Instruments", "Classic_Tubes", "Revival" };
}

TEST_CASE ("The rack's curve modules sound the same at 44.1, 96 and 48 kHz; the old sound keeps its old level", "[rack][rackfix]")
{
    for (auto* n : curveModules)
    {
        RackModule at48; REQUIRE (at48.create (n, 48000));
        for (double sr : { 44100.0, 96000.0 })
        {
            RackModule m, old; REQUIRE (m.create (n, sr)); REQUIRE (old.create (n, sr, 0));
            for (double hz : { 200.0, 1000.0, 6000.0, 12000.0 })
            { INFO (n << " " << sr << " " << hz); CHECK (level (m, sr, hz) == Catch::Approx (level (at48, 48000, hz)).margin (0.15)); }
            if (std::string (n) != "Revival") { INFO (n << " " << sr); CHECK (level (old, sr, 1000) < level (at48, 48000, 1000) - 1.0); }
        }
        RackModule old48; REQUIRE (old48.create (n, 48000, 0)); INFO (n);
        CHECK (level (old48, 48000, 1000) == Catch::Approx (level (at48, 48000, 1000)).margin (1e-6));
    }
}

TEST_CASE ("The rack modules' reported latency is the real one, in both sounds and at every rate", "[rack][rackfix]")
{
    for (auto& n : RackModule::names())
        if (RackModule::engineOf (n) != RackModule::Engine::dyn && n.find ("Classic_") == std::string::npos && n != "Blackbird_Studio")   // (the mics' own response turns the phase)
            for (int sound : { 0, 1 })
                for (double sr : { 44100.0, 48000.0, 96000.0 })
                {
                    if (sound == 0 && sr != 48000.0 && RackModule::engineOf (n) == RackModule::Engine::curve) continue;        // (its cut FIR has no clear peak)
                    RackModule m; REQUIRE (m.create (n, sr, sound)); m.reset();
                    std::vector<float> l (4000), r (4000); l[100] = r[100] = 0.25f; float* p[2] = { l.data(), r.data() }; m.process (p, 2, 4000);
                    int k = 0; for (int i = 1; i < 4000; ++i) if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) k])) k = i;
                    INFO (n << " sound " << sound << " at " << sr << ": " << k - 100 << " reported " << m.latency());
                    CHECK (std::abs (k - 100 - m.latency()) <= 1);
                }
}

TEST_CASE ("Every moved control of a curve module is heard; with one moved it is the measured setting", "[rack][rackfix]")
{
    // the high-pass on top of the saturation: 40 Hz falls, 1 kHz keeps the saturation's level
    for (auto* n : { "Hollywood", "London", "New_York" })
    {
        RackModule sat, hp, both, old, def; for (auto* m : { &sat, &hp, &both, &def }) REQUIRE (m->create (n, 48000));
        REQUIRE (old.create (n, 48000, 0));
        sat.setKnob ("Saturation", 8.0); hp.setChoice ("High_Pass_Filter", "170");
        for (auto* m : { &both, &old }) { m->setKnob ("Saturation", 8.0); m->setChoice ("High_Pass_Filter", "170"); }
        const double hpDrop = level (hp, 48000, 40, 0.01) - level (def, 48000, 40, 0.01); INFO (n);
        CHECK (hpDrop < -8);
        CHECK (level (both, 48000, 40, 0.01) - level (sat, 48000, 40, 0.01) == Catch::Approx (hpDrop).margin (0.3));
        CHECK (level (both, 48000, 1000) - level (sat, 48000, 1000) == Catch::Approx (level (hp, 48000, 1000) - level (def, 48000, 1000)).margin (0.3));
        CHECK (level (old, 48000, 40, 0.01) == Catch::Approx (level (hp, 48000, 40, 0.01)).margin (0.001));   // the old sound: the high-pass only
    }
    // the consoles: Drive and Input on another console
    for (auto* n : { "VCC_Channel", "VCC_MixBuss" })
    {
        RackModule a, b, c; for (auto* m : { &a, &b, &c }) { REQUIRE (m->create (n, 48000)); m->setChoice ("Console", "Brit_4k_G"); }
        b.setKnob ("Input", 6.0); c.setKnob ("Drive", 18.0); INFO (n);
        CHECK (level (b, 48000, 1000, 0.01) - level (a, 48000, 1000, 0.01) == Catch::Approx (6.0).margin (0.3));     // (between the measured +4.5 and +9)
        CHECK (level (c, 48000, 1000, 0.01) - level (a, 48000, 1000, 0.01) > 0.7);
    }
    // the preamps: Phase Reverse is an exact flip and leaves the drive alone
    for (auto* n : { "FG-73", "FG-76" })
    {
        RackModule a, b; REQUIRE (a.create (n, 48000)); REQUIRE (b.create (n, 48000));
        a.setKnob ("Virtual_Drive", 65.0); b.setKnob ("Virtual_Drive", 65.0); b.setChoice ("Phase_Reverse", "On"); a.reset(); b.reset();
        std::vector<float> x (4800), y; for (int i = 0; i < 4800; ++i) x[(size_t) i] = (float) (0.4 * std::sin (2 * pi * 300 * i / 48000.0)); y = x;
        float* px[1] = { x.data() }; float* py[1] = { y.data() }; a.process (px, 1, 4800); b.process (py, 1, 4800);
        double worst = 0; for (int i = 0; i < 4800; ++i) worst = std::max (worst, (double) std::abs (x[(size_t) i] + y[(size_t) i])); INFO (n); CHECK (worst < 1e-5);
    }
    RackModule mic, mic2; for (auto* m : { &mic, &mic2 }) { REQUIRE (m->create ("Classic_Instruments", 48000)); m->setChoice ("Microphone", "S-421"); }
    mic2.setKnob ("Proximity", 10.0);
    CHECK (level (mic2, 48000, 100) - level (mic, 48000, 100) == Catch::Approx (5.9).margin (0.4));    // the measured +10: 6.13 - 0.23 dB
}

TEST_CASE ("A second control moved a little does not jump away from the one-control sound", "[rack][rackfix]")
{
    RackModule a, b; for (auto* m : { &a, &b }) { REQUIRE (m->create ("Hollywood", 48000)); m->setKnob ("Saturation", 7.0); }
    b.setChoice ("High_Pass_Filter", "22.7");
    for (double hz : { 300.0, 1000.0, 5000.0 }) for (double lev : { 0.05, 0.3 }) { INFO (hz << " " << lev); CHECK (level (a, 48000, hz, lev) == Catch::Approx (level (b, 48000, hz, lev)).margin (0.3)); }
}

TEST_CASE ("The rack's audio side neither allocates nor waits while knobs move on another thread", "[rack][rackfix]")
{
    for (auto& n : RackModule::names())
    {
        RackModule m; REQUIRE (m.create (n, 48000)); m.reset(); const auto cs = RackModule::controlsOf (n);
        std::atomic<bool> stop { false };
        std::thread mover ([&] { int k = 0; while (! stop) for (auto& c : cs) { ++k; if (c.isSwitch) m.setChoice (c.name, c.words[(size_t) k % c.words.size()]); else m.setKnob (c.name, c.lo + (c.hi - c.lo) * (k % 7) / 6.0); } });
        std::vector<float> l (256), r (256); double top = 0; bool fin = true; allocations = 0;
        for (int b = 0; b < 400; ++b)
        {
            for (int i = 0; i < 256; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.1 * std::sin (2 * pi * 220 * (b * 256 + i) / 48000.0));
            float* p[2] = { l.data(), r.data() }; counting = true; m.process (p, 2, 256); if (b == 200) m.reset(); counting = false;
            for (float v : l) { fin = fin && std::isfinite (v); top = std::max (top, (double) std::abs (v)); }
        }
        stop = true; mover.join(); INFO (n << " top " << top << " allocations " << allocations);
        CHECK (allocations == 0); CHECK (fin); CHECK (top < 200.0);
    }
}

TEST_CASE ("The rack compressors' Mix is a dry / wet blend of the whole unit; sounds 0 and 1 keep the old one", "[rack][rackfix][dsp21]")
{
    const double sr = 48000; const int n = 48000;
    std::vector<float> in ((size_t) n);
    for (int i = 0; i < n; ++i) in[(size_t) i] = (float) ((i % 24000 < 12000 ? 0.4 : 0.05) * std::sin (2 * pi * 440 * i / sr));
    int seen = 0;
    for (auto& name : RackModule::names())
    {
        if (RackModule::engineOf (name) != RackModule::Engine::dyn) continue;
        const auto cs = RackModule::controlsOf (name); bool has = false; for (auto& c : cs) has |= c.name == "Mix";
        if (! has) continue;
        ++seen;
        auto run = [&] (double mix, int sound)      // every other knob at its top, one after the other is not needed: Mix has the last word
        {
            RackModule m; REQUIRE (m.create (name, sr, sound));
            for (auto& c : cs) if (! c.isSwitch && c.name != "Mix") m.setKnob (c.name, c.def + 0.6 * (c.hi - c.def));
            m.setKnob ("Mix", mix); m.reset();
            auto l = in, r = in; for (int i = 0; i < n; i += 480) { float* p[2] = { l.data() + i, r.data() + i }; m.process (p, 2, 480); }
            return l;
        };
        const auto dry = run (0, 2), half = run (50, 2), wet = run (100, 2), old0 = run (0, 1), older = run (0, 0);
        double d = 0, h = 0, e = 0, o = 0; bool same = true;
        for (int i = 0; i < n; ++i)
        {
            const size_t k = (size_t) i;
            d = std::max (d, (double) std::abs (dry[k] - in[k])); h = std::max (h, (double) std::abs (half[k] - 0.5f * (in[k] + wet[k])));
            e = std::max (e, (double) std::abs (wet[k] - in[k])); o = std::max (o, (double) std::abs (old0[k] - in[k])); same &= old0[k] == older[k];
        }
        INFO (name << ": Mix 0 off the input by " << d << ", Mix 50 off the average by " << h << ", wet by " << e << ", the old Mix 0 by " << o);
        CHECK (d == 0.0); CHECK (h < 1e-5); CHECK (e > 0.01); CHECK (o > 0.01); CHECK (same);
    }
    CHECK (seen == 8);
}
