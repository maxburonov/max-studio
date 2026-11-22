// The key of music from its sound (maxdsp/KeyFinder.h): chord progressions made here, with a known key and tuning.
#include <catch_amalgamated.hpp>
#include "maxdsp/KeyFinder.h"
#include <cmath>
#include <vector>

using namespace maxdsp::key;

namespace
{
    // a progression: each chord 1 s, three or four notes (MIDI numbers from the key's root) with six harmonics each, a
    // bass an octave under the chord's root, a short noise burst on every half second (a hat); the whole tuned `cents` off
    std::vector<float> progression (double sr, int root, const std::vector<std::vector<int>>& chords, double cents, int rounds, bool hats = true)
    {
        std::vector<float> x ((size_t) (sr * (double) chords.size() * rounds), 0.0f);
        unsigned seed = 12345;
        const double tune = std::pow (2.0, cents / 1200.0);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / sr;
            const auto& ch = chords[(size_t) t % chords.size()];
            const double in = t - std::floor (t), env = std::min (1.0, in / 0.01) * std::exp (-1.5 * in);
            double s = 0;
            auto note = [&] (int midi, double level)
            {
                const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0) * tune;
                for (int h = 1; h <= 6; ++h) s += level * std::sin (2.0 * 3.141592653589793 * f * h * t) / h;
            };
            for (int n : ch) note (60 + root + n, 0.12);
            note (36 + root + ch[0], 0.25);
            if (hats)
            {
                seed = seed * 1664525u + 1013904223u;
                const double hin = std::fmod (t, 0.5);
                s += 0.15 * std::exp (-60.0 * hin) * ((double) ((seed >> 8) % 2001) / 1000.0 - 1.0);
            }
            x[i] = (float) (s * env);
        }
        return x;
    }
    const std::vector<std::vector<int>> majorTurn = { { 0, 4, 7 }, { 9, 12, 16 }, { 5, 9, 12 }, { 7, 11, 14 } };          // I vi IV V
    const std::vector<std::vector<int>> minorTurn = { { 0, 3, 7 }, { 5, 8, 12 }, { 8, 12, 15 }, { 7, 10, 14 } };          // i iv VI v
}

TEST_CASE ("key: major and minor progressions in several keys, at 44.1 and 48 kHz")
{
    for (double sr : { 44100.0, 48000.0 })
        for (int root : { 0, 3, 6, 10 })
        {
            const auto mj = progression (sr, root, majorTurn, 0.0, 3);
            const auto a = find (mj.data(), mj.size(), sr);
            INFO ("rate " << sr << " root " << root << ": major heard as " << a.name() << " (then " << a.secondName() << "), confidence " << a.confidence);
            REQUIRE (a.valid);
            CHECK (a.root == root); CHECK_FALSE (a.minor);
            const auto mn = progression (sr, root, minorTurn, 0.0, 3);
            const auto b = find (mn.data(), mn.size(), sr);
            INFO ("minor heard as " << b.name() << " (then " << b.secondName() << "), confidence " << b.confidence);
            CHECK (b.root == root); CHECK (b.minor);
        }
}

TEST_CASE ("key: the tuning is read from the music - a song 35 c sharp or 40 c flat keeps its key")
{
    for (double cents : { 35.0, -40.0, 12.0 })
    {
        const auto x = progression (48000.0, 10, minorTurn, cents, 3);      // Bb minor
        const auto r = find (x.data(), x.size(), 48000.0);
        INFO ("tuned " << cents << " c: heard " << r.name() << " at " << r.tuningCents << " c");
        CHECK (r.root == 10); CHECK (r.minor);
        CHECK (r.tuningCents == Catch::Approx (cents).margin (4.0));
    }
}

TEST_CASE ("key: fed block by block it gives the same answer; silence and a second of sound give none")
{
    const auto x = progression (44100.0, 5, majorTurn, 0.0, 3);
    const auto whole = find (x.data(), x.size(), 44100.0);
    Finder f (44100.0);
    for (size_t at = 0; at < x.size(); at += 257) f.push (x.data() + at, std::min ((size_t) 257, x.size() - at));
    const auto parts = f.result();
    CHECK (parts.root == whole.root); CHECK (parts.minor == whole.minor);
    CHECK (parts.tuningCents == Catch::Approx (whole.tuningCents).margin (1e-9));
    CHECK (parts.chroma == whole.chroma);
    f.reset();
    CHECK_FALSE (f.result().valid);
    std::vector<float> quiet (44100 * 5, 0.0f);
    CHECK_FALSE (find (quiet.data(), quiet.size(), 44100.0).valid);
    CHECK_FALSE (find (x.data(), 44100, 44100.0).valid);
}
