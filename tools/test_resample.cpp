// Measures src/Resample.h: g++ -O2 -std=c++20 tools/test_resample.cpp -o /tmp/tr && /tmp/tr
// For each conversion: a sine is converted, the result is fitted (least squares) at the expected frequency;
// passband: level error in dB; stopband (down-conversion, tone above the new Nyquist): what is left, dB re input.
#include "../src/Resample.h"
#include <cstdio>
static double fitLevel (const std::vector<float>& y, double f, double rate, size_t skip)
{
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
    for (size_t n = skip; n + skip < y.size(); ++n)
    {
        const double a = 2 * M_PI * f * (double) n / rate, s = std::sin (a), c = std::cos (a);
        ss += s * s; cc += c * c; sc += s * c; ys += y[n] * s; yc += y[n] * c;
    }
    const double det = ss * cc - sc * sc, A = (ys * cc - yc * sc) / det, B = (yc * ss - ys * sc) / det;
    return std::sqrt (A * A + B * B);
}
static double rmsDb (const std::vector<float>& y, size_t skip)
{
    double e = 0; size_t n = 0;
    for (size_t i = skip; i + skip < y.size(); ++i) { e += (double) y[i] * y[i]; ++n; }
    return 10 * std::log10 (e / (double) n + 1e-30) + 3.0103;   // re a full-scale sine's amplitude 1
}
int main()
{
    struct C { double in, out; } cs[] = { { 96000, 44100 }, { 48000, 44100 }, { 44100, 48000 }, { 44100, 96000 }, { 88200, 44100 } };
    for (auto c : cs)
    {
        const int len = (int) (c.in * 2);
        std::vector<float> x ((size_t) len);
        double worstPass = 0;
        for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 19000.0, 20000.0 })
        {
            for (int i = 0; i < len; ++i) x[(size_t) i] = (float) std::sin (2 * M_PI * f * i / c.in);
            auto y = maxresample::convert (x.data(), len, c.in, c.out);
            const double db = 20 * std::log10 (fitLevel (y, f, c.out, 4000));
            worstPass = std::max (worstPass, std::abs (db));
            std::printf ("%6.0f -> %6.0f  %6.0f Hz  level %+.4f dB\n", c.in, c.out, f, db);
        }
        if (c.out < c.in)
        {
            double worstStop = -999;
            for (double f = c.out * 0.5; f < c.in * 0.5; f += 700)
            {
                for (int i = 0; i < len; ++i) x[(size_t) i] = (float) std::sin (2 * M_PI * f * i / c.in);
                auto y = maxresample::convert (x.data(), len, c.in, c.out);
                worstStop = std::max (worstStop, rmsDb (y, 4000));
            }
            std::printf ("%6.0f -> %6.0f  tones above the new Nyquist (from the new Nyquist up): worst left %.1f dB\n", c.in, c.out, worstStop);
        }
        std::printf ("%6.0f -> %6.0f  passband 100 Hz - 20 kHz worst error %.3f dB\n\n", c.in, c.out, worstPass);
    }
}
