#include <catch_amalgamated.hpp>
#include "maxdsp/SoundFeatures.h"
#include <random>
#include <cstdio>
using namespace maxdsp;

namespace
{
    // a few kinds of sound, each made 6 times with its pitch / length / level changed a little
    std::vector<float> make (int kind, std::mt19937& rng, double sr, double& seconds)
    {
        std::uniform_real_distribution<float> v (0.85f, 1.15f), lvl (0.1f, 1.0f);
        std::normal_distribution<float> noise (0.0f, 1.0f);
        const float k = v (rng), g = lvl (rng);
        seconds = kind == 4 ? 2.0 * k : kind == 5 ? 3.0 * k : kind == 3 ? 1.0 * k : kind == 8 ? 0.6 * k : 0.5;
        const int n = (int) (sr * seconds);
        std::vector<float> x ((size_t) n);
        float ph = 0, lp = 0, hpPrev = 0, hpIn = 0, bp1 = 0, bp2 = 0;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) sr;
            float s = 0;
            switch (kind)
            {
                case 0: { const float f = 50.0f * k + 90.0f * std::exp (-t * 30.0f); ph += 6.283f * f / (float) sr; s = std::sin (ph) * std::exp (-t * 9.0f / k); break; }  // kick
                case 1: { const float nz = noise (rng); bp1 += 0.25f * (nz - bp1); bp2 += 0.25f * (bp1 - bp2); ph += 6.283f * 190.0f * k / (float) sr;
                          s = (0.8f * (bp1 - bp2) * 3.0f + 0.4f * std::sin (ph)) * std::exp (-t * 18.0f / k); break; }                                              // snare
                case 2: { const float nz = noise (rng); const float hp = nz - hpIn + 0.6f * hpPrev; hpIn = nz; hpPrev = hp;
                          s = hp * 0.5f * std::exp (-t * 60.0f / k); break; }                                                                                      // hat
                case 3: { ph += 6.283f * 55.0f * k / (float) sr; float saw = std::fmod (ph / 6.283f, 1.0f) * 2.0f - 1.0f; lp += 0.08f * (saw - lp);
                          s = lp * std::min (1.0f, t * 200.0f) * (t < seconds - 0.05 ? 1.0f : 0.2f); break; }                                                   // bass
                case 4: { const float a = std::min (1.0f, t / 0.6f); s = a * 0.3f * (std::sin (6.283f * 262.0f * k * t) + std::sin (6.283f * 330.0f * k * t) + std::sin (6.283f * 392.0f * k * t)); break; }   // pad
                case 5: { const float beat = std::fmod (t, 0.5f); s = std::sin (6.283f * 60.0f * k * beat) * std::exp (-beat * 12.0f) + 0.3f * noise (rng) * std::exp (-std::fmod (t + 0.25f, 0.5f) * 40.0f); break; } // drum loop
                case 6: { const float f = 115.0f * k + 40.0f * std::exp (-t * 25.0f); ph += 6.283f * f / (float) sr; s = std::sin (ph) * std::exp (-t * 7.0f / k); break; }   // tom
                case 7: { const float nz = noise (rng); bp1 += 0.3f * (nz - bp1); bp2 += 0.3f * (bp1 - bp2);
                          const float burst = t < 0.03f ? std::exp (-std::fmod (t, 0.01f) * 300.0f) : std::exp (-(t - 0.03f) * 14.0f / k);
                          s = (bp1 - bp2) * 3.0f * burst; break; }                                                                                                   // clap
                case 8: { const float nz = noise (rng); const float hp = nz - hpIn + 0.6f * hpPrev; hpIn = nz; hpPrev = hp;
                          s = hp * 0.5f * std::exp (-t * 7.0f / k); break; }                                                                                         // open hat
                default: break;
            }
            x[(size_t) i] = s * g;
        }
        return x;
    }
}

namespace
{
    // the browser's old "Find similar" (before 309): length, level, brightness, crossings, peak time - for comparison
    struct Old { float seconds, rmsDb, centroid, zcr, attack; };
    Old oldFeatures (const std::vector<float>& x, double sr, double secs)
    {
        const int n = (int) std::min<size_t> (x.size(), (size_t) (sr * 4.0));
        double sq = 0; int z = 0, pkAt = 0; float pk = 0;
        for (int i = 0; i < n; ++i) { sq += (double) x[(size_t) i] * x[(size_t) i]; if (i && (x[(size_t) i] >= 0) != (x[(size_t) i - 1] >= 0)) ++z; if (std::abs (x[(size_t) i]) > pk) { pk = std::abs (x[(size_t) i]); pkAt = i; } }
        double num = 0, den = 0;
        std::vector<std::complex<float>> b (2048);
        for (int st = 0; st + 2048 <= n; st += std::max (2048, n / 8))
        {
            for (int i = 0; i < 2048; ++i) b[(size_t) i] = { x[(size_t) (st + i)] * (0.5f - 0.5f * std::cos (6.283f * i / 2047.0f)), 0.0f };
            detail::fft (b);
            for (int k = 1; k < 1024; ++k) { const double m = std::abs (b[(size_t) k]); num += k * sr / 2048.0 * m; den += m; }
        }
        return { (float) secs, (float) (10 * std::log10 (sq / n + 1e-12)), den > 0 ? (float) (num / den) : 0.0f, (float) z / n * (float) sr, (float) pkAt / (float) sr };
    }
    float oldDistance (const Old& a, const Old& b)
    {
        auto lg = [] (float v) { return std::log2 (std::max (1.0e-3f, v)); };
        return 1.0f * std::abs (lg (a.seconds) - lg (b.seconds)) + 0.08f * std::abs (a.rmsDb - b.rmsDb) + 1.5f * std::abs (lg (a.centroid) - lg (b.centroid))
             + 0.8f * std::abs (lg (a.zcr) - lg (b.zcr)) + 0.6f * std::abs (lg (a.attack + 0.002f) - lg (b.attack + 0.002f));
    }
}

TEST_CASE ("SoundFeatures: the nearest sounds are the same kind")
{
    const double sr = 44100.0;
    std::mt19937 rng (7);
    std::vector<std::pair<int, SoundFeatures>> all;
    std::vector<Old> olds;
    for (int kind = 0; kind < 9; ++kind)
        for (int r = 0; r < 6; ++r)
        {
            double secs = 0;
            auto x = make (kind, rng, sr, secs);
            const int n = (int) std::min<size_t> (x.size(), (size_t) (sr * 4.0));
            all.push_back ({ kind, soundFeatures (x.data(), n, sr, secs) });
            olds.push_back (oldFeatures (x, sr, secs));
        }
    int hits = 0, total = 0;
    for (size_t q = 0; q < all.size(); ++q)
    {
        std::vector<std::pair<float, int>> d;
        for (size_t j = 0; j < all.size(); ++j) if (j != q) d.push_back ({ soundDistance (all[q].second, all[j].second), all[j].first });
        std::sort (d.begin(), d.end());
        for (int k = 0; k < 4; ++k) { hits += d[(size_t) k].second == all[q].first ? 1 : 0; ++total; }
    }
    const double precision = (double) hits / total;
    int oh = 0;
    for (size_t q = 0; q < all.size(); ++q)
    {
        std::vector<std::pair<float, int>> d;
        for (size_t j = 0; j < all.size(); ++j) if (j != q) d.push_back ({ oldDistance (olds[q], olds[j]), all[j].first });
        std::sort (d.begin(), d.end());
        for (int k = 0; k < 4; ++k) oh += d[(size_t) k].second == all[q].first ? 1 : 0;
    }
    std::printf ("old features precision@4: %.3f\n", (double) oh / total);
    std::printf ("SoundFeatures precision@4 over 9 kinds x 6: %.3f\n", precision);
    CHECK (precision >= 0.95);
}

TEST_CASE ("SoundFeatures: a sound is nearest to itself, level alone moves it little")
{
    const double sr = 44100.0;
    std::mt19937 rng (3);
    double secs = 0;
    auto x = make (0, rng, sr, secs);
    auto a = soundFeatures (x.data(), (int) x.size(), sr, secs);
    for (auto& v : x) v *= 0.5f;                       // -6 dB
    auto b = soundFeatures (x.data(), (int) x.size(), sr, secs);
    CHECK (soundDistance (a, a) == Catch::Approx (0.0f).margin (1e-6));
    CHECK (soundDistance (a, b) < 0.25f);
    CHECK (std::abs (a.timbre[3] - b.timbre[3]) < 0.01f);   // the timbre does not depend on the level
}
