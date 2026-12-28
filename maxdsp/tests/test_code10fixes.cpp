// The code testers' findings of 2026-12-26, part 8: c8-1 ... c8-6
#include "maxdsp/AType.h"
#include "maxdsp/BeatTrack.h"
#include "maxdsp/BreathControl.h"
#include "maxdsp/GBus.h"
#include "maxdsp/MaxVoice.h"
#include "maxdsp/NoteClean.h"
#include "maxdsp/RackModule.h"
#include "maxdsp/Tape.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <functional>
#include <limits>
#include <random>

using namespace maxdsp;

namespace
{
    constexpr double pi = 3.14159265358979323846, sr = 48000;
    using V = std::vector<float>;
    // drum hits every half second over bleed, `bleed` its rms
    V drums (double seconds, double bleed)
    {
        V x ((size_t) (seconds * sr)); std::mt19937 g (5); std::uniform_real_distribution<double> r (-1, 1);
        for (size_t i = 0; i < x.size(); ++i) { const double h = std::fmod ((double) i / sr, 0.5), e = std::exp (-h * 25); x[i] = (float) (0.8 * e * std::sin (2 * pi * 150 * h) + 0.2 * e * r (g) + bleed * 1.732 * r (g)); }
        return x;
    }
    V tone (double db) { V x (24000); for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (std::pow (10.0, db / 20) * std::sin (2 * pi * 1000 * (double) i / sr)); return x; }
    template <typename P> V run (P& p, V x) { V r = x; for (size_t i = 0; i < x.size(); i += 480) { float* c[2] = { x.data() + i, r.data() + i }; p.process (c, 2, (int) std::min<size_t> (480, x.size() - i)); } return x; }
    double level (const V& x, double from = 0.5, double to = 1) { double q = 0; int n = 0; for (size_t i = (size_t) (from * (double) x.size()); i < (size_t) (to * (double) x.size()); ++i, ++n) q += (double) x[i] * x[i]; return 10 * std::log10 (q / n + 1e-20); }
    // as the rack plug-in opens a module: every control set, one of them moved
    void open (RackModule& m, const std::string& name, int sound, const std::string& moved = {}, double value = 0, const std::string& word = {})
    {
        REQUIRE (m.create (name, sr, sound)); m.hold (true);
        for (auto& c : RackModule::controlsOf (name)) if (c.isSwitch) m.setChoice (c.name, c.name == moved ? word : c.defWord); else m.setKnob (c.name, c.name == moved ? value : c.def);
        m.hold (false); m.reset();
    }
    V fit (const RackDynModule& d, const double* p, const V& x)
    {
        const std::vector<double> v (p, p + d.numParams);
        if (d.isGate) { GateModel g; g.prepare (sr); g.set (rackdyn::gateParams (v)); g.reset(); return run (g, x); }
        CompModel c; c.prepare (sr); c.set (rackdyn::compParams (v)); c.reset(); return run (c, x);
    }
    double apart (const V& a, const V& b) { double m = 0; for (size_t i = 0; i < a.size(); ++i) m = std::max (m, (double) std::abs (a[i] - b[i])); return m; }
}

TEST_CASE ("The rack's compressors and gates as opened are their measured default, one control moved is that measured setting (c8-1)", "[rack][code10]")
{
    const auto x = drums (1, 0.006);
    for (int i = 0; i < rackdyn::numModules(); ++i)
    {
        const auto& d = rackdyn::module (i); const std::string n = d.name; const auto cs = RackModule::controlsOf (n);
        RackModule bare, m; REQUIRE (bare.create (n, sr)); bare.reset(); open (m, n, 3); const auto def = fit (d, rackdyn::fittedDefault (d), x); INFO (n);
        CHECK (apart (run (bare, x), def) == 0.0); CHECK (apart (run (m, x), def) == 0.0);
        int seen = 0;
        for (int k = 0; k < d.numSettings; ++k)
        {
            const auto& s = d.settings[k]; const std::string t = s.setting, c = t.substr (0, t.find ("_-_")), w = t.substr (t.find ("_-_") + 3);
            for (auto& q : cs)
                if (q.name == c && c != "Mix" && (q.isSwitch ? w != q.defWord && std::find (q.words.begin(), q.words.end(), w) != q.words.end() : std::abs (s.value - q.def) > 1e-6) && t.find ("_(") == std::string::npos)
                { RackModule one; open (one, n, 3, c, s.value, w); INFO (t); CHECK (apart (run (one, x), fit (d, s.p, x)) < 1e-5); ++seen; }
        }
        CHECK (seen >= 25);
    }
}

TEST_CASE ("Gate Drums as opened closes on the bleed as far as its default; a saved one (sound 2) stays as it was (c8-1)", "[rack][code10]")
{
    const auto x = drums (4, 0.006); const double in = level (x, 0.97, 1);
    auto bleed = [&] (int sound, bool asTheRack) { RackModule m; if (asTheRack) open (m, "Gate_Drums", sound); else { REQUIRE (m.create ("Gate_Drums", sr, sound)); m.reset(); } return level (run (m, x), 0.97, 1) - in; };
    const auto* d = rackdyn::find ("Gate_Drums"); REQUIRE (d != nullptr);
    CHECK (bleed (3, true) == Catch::Approx (level (fit (*d, d->def, x), 0.97, 1) - in).margin (0.01)); CHECK (bleed (3, true) < -10); CHECK (bleed (3, false) == bleed (3, true));
    CHECK (bleed (2, true) < bleed (3, true) - 10);                 // the rack sets every switch: much deeper than the default fit
    CHECK (bleed (2, false) > -2);                 // the module alone: no gating
}

TEST_CASE ("A rack compressor's knob leaves its default without a jump (c8-1)", "[rack][code10]")
{
    for (int i = 0; i < rackdyn::numModules(); ++i)
    {
        const std::string n = rackdyn::module (i).name;
        for (double db : { -30.0, -18.0, -6.0 })
        {
            const auto x = tone (db); RackModule m; open (m, n, 3); const double at = level (run (m, x));
            for (auto& c : RackModule::controlsOf (n))
                if (! c.isSwitch) for (double by : { -0.0005, 0.0005 })
                {
                    const double v = std::clamp (c.def + by * (c.hi - c.lo), c.lo, c.hi); if (rackdyn::module (i).isGate && at < -70) continue;
                    RackModule k; open (k, n, 3, c.name, v); INFO (n << " " << c.name << " " << v << " at " << db); CHECK (level (run (k, x)) == Catch::Approx (at).margin (0.3));
                }
        }
    }
}

TEST_CASE ("Grid to Audio: a loop cut on its first hit keeps that beat (c8-2)", "[beattrack][code10]")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 }) for (double bpm : { 85.0, 105.0, 120.0, 140.0 })
    {
        const double P = 60 / bpm; std::vector<float> x ((size_t) (16 * P * rate));
        for (size_t i = 0; i < x.size(); ++i) { const double h = std::fmod ((double) i / rate, P); x[i] = (float) (0.8 * std::exp (-h * 25) * std::cos (2 * pi * 60 * h)); }
        const auto b = beat::placeBeats (x.data(), x.size(), rate, 0); INFO (rate << " " << bpm); REQUIRE (! b.beats.empty());
        CHECK (b.beats.front() >= 0); CHECK (b.beats.front() < 0.01);
        for (size_t i = 1; i < b.beats.size(); ++i) CHECK (b.beats[i] - b.beats[i - 1] == Catch::Approx (P).margin (0.01));
    }
}

TEST_CASE ("One bad sample does not stay: the next second is good and sounds as before (c8-3)", "[code10]")
{
    const auto x = drums (1, 0.05);
    auto check = [&] (const std::string& name, auto&& p, double lineUp = 0.5)
    {
        const double good = level (run (p, x));
        for (float bad : { std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::max() })
        {
            auto y = x; y[1000] = bad; const auto o = run (p, y); bool fin = true; for (float v : o) fin = fin && std::isfinite (v); INFO (name << " " << bad); CHECK (fin);
            CHECK (level (run (p, x)) == Catch::Approx (good).margin (lineUp));
        }
    };
    { Tape p; p.prepare (sr, 512); p.setKnobs ({}); p.reset(); check ("Tape", p); }
    { GBus p; p.prepare (sr); p.setKnobs ({}); p.reset(); run (p, x); run (p, x); check ("G-Bus", p, 1.5); }
    for (int mode = 0; mode < AType::numModes; ++mode) for (int f = 0; f < 3; ++f) { AType p; p.prepare (sr, 512); AType::Knobs k; k.mode = mode; k.scFilter = f; p.setKnobs (k); p.reset(); check ("A-Type", p); }
    { BreathControl p; p.prepare (sr, 512); p.reset(); check ("Breath", p, 1.5); }
    for (int mode = 0; mode < 3; ++mode) { MaxVoice p; p.prepare (sr, 512); p.setTameMode ((MaxVoice::TameMode) mode); p.setIntensity (100); p.setTune (mode == 1, 0xfff, 20, 30, 100, true, true); p.reset(); run (p, x); check ("Max Voice", p, 1.0); }
    for (auto& n : RackModule::names()) { RackModule p; REQUIRE (p.create (n, sr)); p.reset(); run (p, x); check (n, p, 1.0); }
}

TEST_CASE ("NoteClean: a melody has one note at a place; the key stays inside the range (c8-5, c8-6)", "[noteclean][code10]")
{
    using namespace maxdsp::notes;
    Options g; g.useGrid = true; g.bpm = 120; g.grid.gridBeats = 0.25; g.grid.strength = 1; g.mono = true;
    auto out = clean ({ { 0.47, 0.07, 62, 90 }, { 0.53, 0.40, 64, 90 }, { 1.0, 0.4, 65, 90 } }, g);
    REQUIRE (out.size() == 2); CHECK (out[0].pitch == 64); CHECK (out[0].start == Catch::Approx (0.5)); CHECK (out[0].len > 0.3); CHECK (out[1].pitch == 65);
    g.mono = false; CHECK (clean ({ { 0.47, 0.07, 62, 90 }, { 0.53, 0.40, 64, 90 } }, g).size() == 2);        // chords stay
    Options k; k.lowest = 49; k.highest = 61; k.keyRoot = 0;
    out = clean ({ { 0, 0.5, 49, 90 }, { 1, 0.5, 61, 90 }, { 2, 0.5, 54, 90 } }, k);
    REQUIRE (out.size() == 3); CHECK (out[0].pitch == 50); CHECK (out[1].pitch == 60); CHECK (out[2].pitch == 53);
    k.lowest = k.highest = 61; out = clean ({ { 0, 0.5, 61, 90 } }, k); REQUIRE (out.size() == 1); CHECK (out[0].pitch == 61);
}
