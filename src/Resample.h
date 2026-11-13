#pragma once
// Max Studio: offline sample-rate conversion for renders (our own code, standard C++ only).
// Band-limited windowed-sinc (Kaiser), cut-off just under the lower of the two Nyquist frequencies, so going down
// in rate removes what the new rate cannot hold instead of folding it back (aliasing).
// Measured by tools/test_resample.cpp (see WORKLOG for the method and figures).
#include <cmath>
#include <vector>
#include <algorithm>

namespace maxresample
{
    struct Kernel
    {
        static constexpr int zeroCrossings = 64;          // each side, of the scaled sinc
        static constexpr int perUnit = 1024;              // table steps per zero crossing
        static constexpr double beta = 9.0;               // Kaiser: about -90 dB side lobes

        std::vector<float> table;                         // sinc(u) * kaiser(u / H), u = 0 .. H

        static double besselI0 (double x)
        {
            double sum = 1.0, term = 1.0, q = x * x / 4.0;
            for (int k = 1; k < 64; ++k) { term *= q / ((double) k * (double) k); sum += term; if (term < 1e-12 * sum) break; }
            return sum;
        }

        Kernel()
        {
            const int n = zeroCrossings * perUnit + 2;
            table.resize ((size_t) n);
            const double i0b = besselI0 (beta);
            for (int i = 0; i < n; ++i)
            {
                const double u = (double) i / perUnit;
                const double sinc = u == 0.0 ? 1.0 : std::sin (M_PI * u) / (M_PI * u);
                const double r = u / zeroCrossings;
                const double w = r >= 1.0 ? 0.0 : besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b;
                table[(size_t) i] = (float) (sinc * w);
            }
        }

        // the windowed sinc at u (in zero crossings), linear between table steps
        float at (double u) const
        {
            u = std::abs (u) * perUnit;
            const auto i = (size_t) u;
            if (i + 1 >= table.size()) return 0.0f;
            const float f = (float) (u - (double) i);
            return table[i] + f * (table[i + 1] - table[i]);
        }

        static const Kernel& get() { static Kernel k; return k; }
    };

    // One channel, inRate -> outRate. Output length = round (input length * outRate / inRate).
    inline std::vector<float> convert (const float* in, int len, double inRate, double outRate)
    {
        std::vector<float> out;
        if (len <= 0 || inRate <= 0.0 || outRate <= 0.0) return out;
        const double ratio = outRate / inRate;
        const auto outLen = (int) std::llround ((double) len * ratio);
        out.assign ((size_t) std::max (0, outLen), 0.0f);

        const auto& k = Kernel::get();
        const double s = std::min (1.0, ratio) * 0.9535;        // cut-off (-6 dB) as a share of the lower Nyquist: flat to 20 kHz, closed at 22.05 kHz
        const double halfLen = Kernel::zeroCrossings / s;       // kernel half-length in input samples

        for (int n = 0; n < outLen; ++n)
        {
            const double t = (double) n / ratio;                // position in input samples
            const int first = std::max (0, (int) std::ceil (t - halfLen));
            const int last  = std::min (len - 1, (int) std::floor (t + halfLen));
            double acc = 0.0;
            for (int i = first; i <= last; ++i)
                acc += (double) in[i] * (double) k.at ((t - (double) i) * s);
            out[(size_t) n] = (float) (acc * s);
        }
        return out;
    }
}
