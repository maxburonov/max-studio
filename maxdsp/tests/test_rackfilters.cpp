#include "maxdsp/RackFilters.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

namespace
{
    Sos peak48 (double f0, double gainDb, double q)   // an RBJ peak at 48 kHz, as the fits would give
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2 * 3.14159265358979323846 * f0 / 48000.0, al = std::sin (w) / (2 * q), c = std::cos (w), a0 = 1 + al / A;
        Sos s; s.b0 = (1 + al * A) / a0; s.b1 = -2 * c / a0; s.b2 = (1 - al * A) / a0; s.a1 = -2 * c / a0; s.a2 = (1 - al / A) / a0;
        return s;
    }
}

TEST_CASE ("Sos::atRate at the same rate is the identity, and keeps the response at other rates (below 16 kHz)", "[rack]")
{
    const Sos p = peak48 (1000, 9, 1.2), same = p.atRate (48000, 48000);
    CHECK (same.b0 == Catch::Approx (p.b0)); CHECK (same.a2 == Catch::Approx (p.a2));
    for (double fs : { 44100.0, 96000.0 })
    {
        const Sos o = p.atRate (48000, fs);
        for (double hz : { 50.0, 300.0, 1000.0, 3000.0, 8000.0 })
        {
            double r0, i0, r1, i1; p.response (hz, 48000, r0, i0); o.response (hz, fs, r1, i1);
            // the bilinear warp moves the shape a little with the rate: within 0.3 dB to 8 kHz
            CHECK (10 * std::log10 (r1 * r1 + i1 * i1) == Catch::Approx (10 * std::log10 (r0 * r0 + i0 * i0)).margin (0.3));
        }
    }
}

TEST_CASE ("SosChain and ParallelBank run what their responses say", "[rack]")
{
    SosChain c; c.set ({ peak48 (1000, 6, 1.0) }, 1.0, 48000); c.reset();
    CHECK (c.magnitudeDb (1000) == Catch::Approx (6.0).margin (0.01));
    const int n = 48000; double e = 0;
    for (int i = 0; i < n; ++i) { const float y = c.process ((float) std::sin (2 * 3.14159265358979323846 * 1000 * i / 48000.0), 0); if (i > n / 2) e += (double) y * y; }
    CHECK (10 * std::log10 (e / (n / 2 - 1) * 2) == Catch::Approx (6.0).margin (0.05));
    ParallelBank b; Sos lp; lp.b0 = 0.1; lp.a1 = -0.9;   // 1 + a small one-pole low-pass branch
    b.set (1.0, { lp }, 48000);
    CHECK (b.magnitudeDb (5) == Catch::Approx (20 * std::log10 (2.0)).margin (0.05));
}

#include "maxdsp/RackEq.h"
TEST_CASE ("Rack EQ data: the C++ base and bands give the fitted (Python) responses", "[rack][rackeq]")
{
    REQUIRE (rackeq::numModules() >= 4);
    for (int m = 0; m < rackeq::numModules(); ++m)
    {
        const auto& md = rackeq::module (m);
        ParallelBank base; base.set (md.g0, std::vector<Sos> (md.par, md.par + md.numPar), 48000);
        for (int k = 0; k < 6; ++k) CHECK (base.magnitudeDb (rackeq::testHz()[k]) == Catch::Approx (md.testDb[k]).margin (0.01));
        for (int b = 0; b < md.numBands; ++b)
        {
            const auto& bd = md.bands[b]; SosChain ch; ch.set (std::vector<Sos> (bd.sos, bd.sos + bd.numSos), 1.0, 48000);
            for (int k = 0; k < 6; ++k)
            {
                INFO (md.name << " " << bd.setting << " at " << rackeq::testHz()[k] << " Hz");
                CHECK (base.magnitudeDb (rackeq::testHz()[k]) + ch.magnitudeDb (rackeq::testHz()[k]) == Catch::Approx (bd.testDb[k]).margin (0.01));
            }
        }
    }
}

TEST_CASE ("RackEqBand: exact at a measured gain, in between its neighbours between them, and its output matches its response", "[rack][rackeq]")
{
    const auto* m = rackeq::find ("FG-S"); REQUIRE (m != nullptr);
    RackEqBand b; REQUIRE (b.set (*m, "HF_Gain", 7.5, 48000)); CHECK (b.numMeasured() == 9);
    const double at75 = b.magnitudeDb (8000);
    b.setValue (11.25); const double at1125 = b.magnitudeDb (8000);
    b.setValue (9.4); const double mid = b.magnitudeDb (8000);
    CHECK (mid > at75); CHECK (mid < at1125);
    // run a 8 kHz sine through it at 9.4 dB: the level is the blended response
    b.reset(); const int n = 48000; double e = 0;
    for (int i = 0; i < n; ++i) { const float y = b.process ((float) std::sin (2 * 3.14159265358979323846 * 8000 * i / 48000.0), 0); if (i >= n / 2) e += (double) y * y; }
    CHECK (10 * std::log10 (e / (n / 2) * 2) == Catch::Approx (mid).margin (0.05));
}
