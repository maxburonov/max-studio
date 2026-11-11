#include "maxdsp/RackDyn.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

TEST_CASE ("Rack dynamics modules: a measured setting gives its fitted parameters; in between is in between", "[rack][rackdyn]")
{
    REQUIRE (rackdyn::numModules() >= 9);
    const auto* m = rackdyn::find ("FG-116"); REQUIRE (m != nullptr);
    const RackDynSetting* a1 = nullptr; const RackDynSetting* a175 = nullptr;
    for (int i = 0; i < m->numSettings; ++i)
    {
        if (std::string (m->settings[i].setting) == "Attack_-_1.00") a1 = &m->settings[i];
        if (std::string (m->settings[i].setting) == "Attack_-_1.75") a175 = &m->settings[i];
    }
    REQUIRE (a1 != nullptr); REQUIRE (a175 != nullptr);
    const auto v1 = rackdyn::params (*m, { { "Attack", 1.0 } });
    for (int k = 0; k < m->numParams; ++k) CHECK (v1[(size_t) k] == Catch::Approx (a1->p[k]));
    const auto vm = rackdyn::params (*m, { { "Attack", 1.375 } });
    for (int k = 0; k < m->numParams; ++k) CHECK (vm[(size_t) k] == Catch::Approx (0.5 * (a1->p[k] + a175->p[k])));
    const auto vd = rackdyn::params (*m, {});
    for (int k = 0; k < m->numParams; ++k) CHECK (vd[(size_t) k] == Catch::Approx (m->def[k]));
}

TEST_CASE ("Rack dynamics modules: every module's default runs a vocal-level signal without blowing up", "[rack][rackdyn]")
{
    for (int i = 0; i < rackdyn::numModules(); ++i)
    {
        const auto& m = rackdyn::module (i); const auto v = rackdyn::params (m, {});
        const int n = 48000; std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int k = 0; k < n; ++k) l[(size_t) k] = r[(size_t) k] = (float) (0.3 * std::sin (2 * 3.14159265358979323846 * 220 * k / 48000.0) * (k % 9600 < 4800 ? 1.0 : 0.1));
        float* ch[2] = { l.data(), r.data() };
        if (m.isGate) { GateModel g; g.prepare (48000); g.set (rackdyn::gateParams (v)); g.reset(); g.process (ch, 2, n); }
        else { CompModel c; c.prepare (48000); c.set (rackdyn::compParams (v)); c.reset(); c.process (ch, 2, n); }
        double pk = 0; bool finite = true; for (float s : l) { finite = finite && std::isfinite (s); pk = std::max (pk, (double) std::abs (s)); }
        INFO (m.name); CHECK (finite); CHECK (pk < 8.0); CHECK (pk > 1e-4);
    }
}
