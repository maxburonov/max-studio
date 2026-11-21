#include "maxengine/Resample.h"
#include <algorithm>
#include <cmath>

namespace maxengine
{
    namespace
    {
        constexpr int zeros = 32;          // zero-crossings each side
        constexpr int perZero = 4096;      // table steps per zero-crossing (straight lines between; 512 left the error at -120 dB)
        constexpr double beta = 12.0, cutoff = 0.94;

        double bessel0 (double x) { double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-18 * s) break; } return s; }

        // h (x), x in zero-crossings of the cut-off's sinc: cutoff * sinc (cutoff * x) under the Kaiser window over +-zeros
        const std::vector<double>& table()
        {
            static const std::vector<double> t = []
            {
                std::vector<double> v ((size_t) (zeros * perZero + 2));
                const double i0 = bessel0 (beta);
                for (size_t i = 0; i < v.size(); ++i)
                {
                    const double x = (double) i / perZero, u = x / zeros;
                    const double w = u >= 1.0 ? 0.0 : bessel0 (beta * std::sqrt (1.0 - u * u)) / i0;
                    const double a = 3.141592653589793 * cutoff * x;
                    v[i] = cutoff * (a < 1e-9 ? 1.0 : std::sin (a) / a) * w;
                }
                return v;
            }();
            return t;
        }

        struct Resampled : FileReader
        {
            std::unique_ptr<FileReader> in;
            double to = 48000, ratio = 1;          // ratio: input frames per output frame
            double step = 1;                       // kernel units per input frame (< 1 when going down: a lower cut-off, a longer kernel)
            int half = zeros;                      // input frames each side
            long long outFrames = 0;
            std::vector<std::vector<float>> buf; std::vector<float*> ptr;

            double sampleRate() const override { return to; }
            int channels() const override { return in->channels(); }
            long long frames() const override { return outFrames; }

            bool read (long long start, int n, float* const* dest) override
            {
                // the input frames these n output frames need
                const long long first = (long long) std::floor ((double) start * ratio) - half;
                const long long last = (long long) std::floor ((double) (start + n - 1) * ratio) + half + 1;
                const long long a = std::max (0LL, first), b = std::min (in->frames(), last + 1);
                const int have = (int) std::max (0LL, b - a), chans = in->channels();
                buf.resize ((size_t) chans); ptr.resize ((size_t) chans);
                for (int c = 0; c < chans; ++c) { buf[(size_t) c].resize ((size_t) std::max (1, have)); ptr[(size_t) c] = buf[(size_t) c].data(); }
                if (have > 0 && ! in->read (a, have, ptr.data())) return false;
                const auto& h = table();
                for (int i = 0; i < n; ++i)
                {
                    const double pos = (double) (start + i) * ratio;       // the place in the input
                    const long long centre = (long long) std::floor (pos);
                    const long long k0 = std::max (a, centre - half + 1), k1 = std::min (b - 1, centre + half);
                    for (int c = 0; c < chans; ++c)
                    {
                        const float* x = buf[(size_t) c].data();
                        double acc = 0;
                        for (long long k = k0; k <= k1; ++k)
                        {
                            const double d = std::abs (pos - (double) k) * step * perZero;       // into the table
                            const size_t j = (size_t) d;
                            if (j + 1 >= h.size()) continue;
                            const double f = d - (double) j;
                            acc += (double) x[k - a] * (h[j] + (h[j + 1] - h[j]) * f);
                        }
                        dest[c][i] = (float) (acc * step);
                    }
                }
                return true;
            }
        };
    }

    std::unique_ptr<FileReader> resampled (std::unique_ptr<FileReader> in, double toRate)
    {
        if (in == nullptr || std::abs (in->sampleRate() - toRate) < 1.0e-6) return in;
        auto r = std::make_unique<Resampled>();
        r->to = toRate; r->ratio = in->sampleRate() / toRate;
        r->step = std::min (1.0, 1.0 / r->ratio);
        r->half = (int) std::ceil (zeros / r->step);
        r->outFrames = (long long) std::floor ((double) in->frames() / r->ratio);
        r->in = std::move (in);
        return r;
    }
}
