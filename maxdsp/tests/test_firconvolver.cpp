#include "maxdsp/FirConvolver.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <random>
#include <vector>

using maxdsp::FirConvolver;

TEST_CASE ("FirConvolver equals direct convolution, delayed by its block", "[fir]")
{
    std::mt19937 rng (5); std::normal_distribution<float> nd (0.0f, 1.0f);
    std::vector<float> h (1000); for (auto& v : h) v = nd (rng) * 0.05f;
    std::vector<float> x (6000); for (auto& v : x) v = nd (rng) * 0.3f;
    FirConvolver f; f.prepare (h, 128);
    double err = 0, ref = 0;
    for (int n = 0; n < (int) x.size(); ++n)
    {
        const float y = f.process (x[(size_t) n], 0);
        const int m = n - f.latency(); if (m < 0) continue;
        double d = 0; for (int k = 0; k < (int) h.size() && k <= m; ++k) d += (double) h[(size_t) k] * x[(size_t) (m - k)];
        err += (y - d) * (y - d); ref += d * d;
    }
    CHECK (10 * std::log10 (err / ref) < -100.0);
}

TEST_CASE ("FirConvolver::resample48k keeps the response and the peak position", "[fir]")
{
    std::vector<float> h (512, 0.0f); h[32] = 1.0f; h[33] = 0.5f;   // a short low-pass-ish FIR, peak at 32
    const auto h44 = FirConvolver::resample48k (h, 44100.0, 32);
    int pk = 0; for (int i = 0; i < (int) h44.size(); ++i) if (std::abs (h44[(size_t) i]) > std::abs (h44[(size_t) pk])) pk = i;
    CHECK (std::abs (pk - (int) std::lround (32 * 44100.0 / 48000.0)) <= 1);
    double s48 = 0, s44 = 0; for (float v : h) s48 += v; for (float v : h44) s44 += v;   // DC gain
    CHECK (s44 == Catch::Approx (s48).margin (0.01));
}
