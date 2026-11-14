#pragma once
// Anti-derivative anti-aliasing (first order) for tanh saturation.
// Only the non-linear part r(u) = tanh(u) - u is treated: the linear part stays sample-exact (no half-sample delay
// on the clean signal), while the harmonics tanh adds are band-limited by the anti-derivative step
// r_avg = (R(u) - R(u_prev)) / (u - u_prev), R(u) = log cosh u - u^2 / 2.
// Measured in tests/test_adaa.cpp (10 kHz at 48 kHz, folded 3rd / 5th harmonics).
#include <cmath>

namespace maxdsp
{
    struct TanhResidualAdaa
    {
        double prev = 0.0;

        static double logCosh (double u)
        {
            const double a = std::abs (u);
            return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994530942;
        }
        static double antiderivative (double u) { return logCosh (u) - 0.5 * u * u; }

        // tanh(u) - u, band-limited
        double residual (double u)
        {
            const double d = u - prev;
            double r;
            if (std::abs (d) < 1.0e-5)
            {
                const double m = 0.5 * (u + prev);
                r = std::tanh (m) - m;
            }
            else
                r = (antiderivative (u) - antiderivative (prev)) / d;
            prev = u;
            return std::isfinite (r) ? r : 0.0;
        }

        // tanh(u), band-limited in its non-linear part
        double operator() (double u) { return u + residual (u); }
        void reset() { prev = 0.0; }
    };
}
