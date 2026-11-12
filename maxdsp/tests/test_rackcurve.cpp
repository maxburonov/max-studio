#include "maxdsp/RackCurve.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

TEST_CASE ("Rack curve modules: the C++ chain gives the fitted (Python) model's output, sample by sample", "[rack][rackcurve]")
{
    REQUIRE (rackcurve::numModules() == 16);   // + FG-73, FG-76, Blackbird Studio, Classic Instruments, Classic Tubes (Lab 1.6.2), FG-Bomber (1.6)
    for (int m = 0; m < rackcurve::numModules(); ++m)
    {
        const auto& md = rackcurve::module (m);
        for (int s = 0; s < md.numSettings; s += 7)      // every 7th setting (each runs 2048 samples through a 4096-tap FIR)
        {
            RackCurveChain ch; ch.prepare (md.settings[s], 48000.0); ch.reset();
            const int L = ch.latency(); std::vector<float> y (2048 + (size_t) L);
            for (int n = 0; n < 2048 + L; ++n)
            {
                const double x = n < 2048 ? 0.7 * std::sin (2 * 3.14159265358979323846 * 440 * n / 48000.0) * std::min (1.0, n / 200.0) : 0.0;
                y[(size_t) n] = ch.process ((float) x, 0);
            }
            double err = 0, ref = 0;
            for (int k = 0; k < 32; ++k) { const double d = y[(size_t) (1500 + k + L)] - md.settings[s].test[k]; err += d * d; ref += (double) md.settings[s].test[k] * md.settings[s].test[k]; }
            INFO (md.name << " " << md.settings[s].setting);
            CHECK (10 * std::log10 (err / ref + 1e-30) < -90.0);
        }
    }
}
