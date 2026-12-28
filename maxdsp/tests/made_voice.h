#pragma once
// Made "vocals" for the Max Match tests (376): signals with known properties. Not real voices.
#include <cmath>
#include <vector>

namespace madevoice
{

    inline const double kSr = 48000.0, kPi = 3.14159265358979323846;
    struct Rng { unsigned s; double next() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; } };

    // syllables of a harmonic tone (its pitch slides a little, as a sung note does), random level, with an "s" of noise
    // above 6 kHz before every third one, pauses of 0.35 - 0.9 s. sGain: the level of the "s". onScale: the pitches are
    // the notes of one scale, held dead straight (the hardest case for the repeat finder: a hard-tuned vocal)
    inline std::vector<float> voice (double seconds, double sGain = 1.0, bool onScale = false, unsigned seed = 7)
    {
        const int n = (int) (seconds * kSr); std::vector<float> x ((size_t) n, 0.0f); Rng r { seed };
        static const int scale[] = { 0, 2, 4, 5, 7, 9, 11, 12 };
        int pos = (int) (0.2 * kSr), count = 0; double hpZ = 0, hpX = 0;
        while (pos < n)
        {
            if (count % 3 == 0)
            {
                const int len = (int) (0.07 * kSr);
                for (int i = 0; i < len && pos + i < n; ++i)
                {
                    const double w = r.next() - 0.5, y = 0.6 * (hpZ + w - hpX); hpX = w; hpZ = y;      // high-passed noise
                    const double env = std::sin (kPi * i / len);
                    x[(size_t) (pos + i)] += (float) (0.5 * sGain * env * (y - 0.0));
                }
                pos += (int) (0.07 * kSr);
            }
            const double semis = onScale ? scale[(int) (r.next() * 8) % 8] : r.next() * 12.0, f0 = 150.0 * std::pow (2.0, semis / 12.0);
            const double slide = onScale ? 0.0 : (r.next() - 0.5) * 0.06, gain = 0.25 * std::pow (10.0, (r.next() * 14.0 - 7.0) / 20.0);
            const int len = (int) ((0.18 + 0.4 * r.next()) * kSr), atk = (int) (0.02 * kSr), rel = (int) (0.012 * kSr);
            double ph = r.next() * 2 * kPi;
            for (int i = 0; i < len && pos + i < n; ++i)
            {
                const double f = f0 * (1.0 + slide * i / len); ph += 2 * kPi * f / kSr;
                double v = 0; for (int h = 1; h <= 14; ++h) v += std::sin (h * ph) / std::pow ((double) h, 1.2);
                const double env = i < atk ? (double) i / atk : (i > len - rel ? (double) (len - i) / rel : 1.0);
                x[(size_t) (pos + i)] += (float) (gain * env * v);
            }
            pos += len + (int) ((0.35 + 0.55 * r.next()) * kSr); ++count;
        }
        return x;
    }

    // a tail of a known decay: 8 feedback combs whose feedback gives the asked RT60, sent at wetDb
    inline std::vector<float> withTail (const std::vector<float>& x, double rt60, double wetDb)
    {
        static const double ms[] = { 29.7, 33.1, 37.9, 41.3, 43.7, 47.9, 53.3, 59.1 };
        std::vector<float> y (x); const double wet = std::pow (10.0, wetDb / 20.0) / std::sqrt (8.0);
        for (double m : ms)
        {
            const int d = (int) (m * 0.001 * kSr); const double g = std::pow (10.0, -3.0 * (m * 0.001) / rt60);
            std::vector<double> line ((size_t) d, 0.0); int p = 0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double out = line[(size_t) p]; line[(size_t) p] = x[i] + g * out; p = (p + 1) % d;
                y[i] += (float) (wet * out * std::sqrt (1.0 - g * g));      // (the eight combs together at about the dry signal's power)
            }
        }
        return y;
    }

    inline std::vector<float> withRepeat (const std::vector<float>& x, double ms, double db, double feedback = 0.0)
    {
        const int d = (int) std::lround (ms * 0.001 * kSr); const double g = std::pow (10.0, db / 20.0);
        std::vector<double> line (x.size(), 0.0); std::vector<float> y (x);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double in = i >= (size_t) d ? line[i - (size_t) d] : 0.0;      // what went into the line d samples ago
            line[i] = x[i] + feedback * in; y[i] = (float) (x[i] + g * in);
        }
        return y;
    }

    // a plain squeeze of everything over thrDb on a 50 ms level (ratio 4:1)
    inline std::vector<float> squeezed (const std::vector<float>& x, double thrDb)
    {
        std::vector<float> y (x); const int win = 2400; double acc = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            acc += (double) x[i] * x[i]; if (i >= (size_t) win) acc -= (double) x[i - (size_t) win] * x[i - (size_t) win];
            const double lev = 10 * std::log10 (std::max (acc, 0.0) / win + 1e-12), over = std::max (0.0, lev - thrDb);
            y[i] = (float) (x[i] * std::pow (10.0, -0.75 * over / 20.0));
        }
        return y;
    }
    // a shelf: +db above hz (high) or below it (low), first order
    inline std::vector<float> shelved (const std::vector<float>& x, double hz, double db, bool high)
    {
        std::vector<float> y (x.size()); const double a = std::exp (-2 * kPi * hz / kSr), g = std::pow (10.0, db / 20.0) - 1.0; double lp = 0;
        for (size_t i = 0; i < x.size(); ++i) { lp = (1 - a) * x[i] + a * lp; y[i] = (float) (x[i] + g * (high ? x[i] - lp : lp)); }
        return y;
    }
}
