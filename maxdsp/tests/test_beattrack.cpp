// Grid to Audio's beat finder (ours, maxdsp/BeatTrack): synthetic drums, 44.1 kHz mono - a kick (a 60 Hz sine falling to
// 45 Hz over 120 ms) on every beat, a hat (noise high-passed by two first differences - a real hat has little below 1 kHz - 25 ms, decaying) at 0.42 and 0.75 of each beat (a limping feel like
// the user's 105 BPM loop), each hit moved by a random +-15 ms (a player, fixed seed). Checked: the lines land on the kicks.
#include <catch_amalgamated.hpp>
#include "maxdsp/BeatTrack.h"
#include <cmath>
#include <random>
#include <vector>

using namespace maxdsp::beat;

namespace
{
    constexpr double sr = 44100;
    void kick (std::vector<float>& x, double t)
    {
        const size_t a = (size_t) (t * sr); double ph = 0;
        for (size_t i = 0; i < (size_t) (0.12 * sr) && a + i < x.size(); ++i)
        {
            const double u = (double) i / sr, f = 60.0 - 125.0 * u;
            ph += 6.283185307179586 * f / sr;
            const double taper = std::min (1.0, (0.12 - u) / 0.005);     // no click where it ends
            x[a + i] += (float) (0.8 * std::exp (-u / 0.05) * std::sin (ph) * taper);
        }
    }
    void hat (std::vector<float>& x, double t, std::mt19937& rng, float level)
    {
        std::uniform_real_distribution<float> n (-1, 1);
        const size_t a = (size_t) (t * sr);
        float p1 = 0, p2 = 0;
        for (size_t i = 0; i < (size_t) (0.025 * sr) && a + i < x.size(); ++i)
        {
            const float w = n (rng), d1 = w - p1, d2 = d1 - p2; p1 = w; p2 = d1;
            x[a + i] += 0.5f * level * (float) std::exp (-(double) i / sr / 0.006) * d2;
        }
    }
    struct Song { std::vector<float> x; std::vector<double> kicks, hats; };
    // bpmAt: the tempo at a beat number
    template <typename F> Song make (int beats, F bpmAt, double jitter, unsigned seed = 7)
    {
        std::mt19937 rng (seed); std::uniform_real_distribution<double> j (-jitter, jitter);
        Song s; double t = 0.5, total = 0.5;
        for (int k = 0; k < beats; ++k) total += 60.0 / bpmAt (k);
        s.x.assign ((size_t) ((total + 1.0) * sr), 0.0f);
        for (int k = 0; k < beats; ++k)
        {
            const double P = 60.0 / bpmAt (k);
            const double tk = t + j (rng); kick (s.x, tk); s.kicks.push_back (tk);
            for (double f : { 0.42, 0.75 }) { const double th = t + f * P + j (rng); hat (s.x, th, rng, 0.35f); s.hats.push_back (th); }
            t += P;
        }
        return s;
    }
    // how far each kick is from the nearest line (seconds), sorted
    std::vector<double> dist (const std::vector<double>& kicks, const std::vector<double>& lines)
    {
        std::vector<double> d;
        for (auto k : kicks) { double b = 1e9; for (auto l : lines) b = std::min (b, std::abs (l - k)); d.push_back (b); }
        std::sort (d.begin(), d.end());
        return d;
    }
    // the kick's onset as the envelope sees it: the attack, within a frame
    constexpr double frameTol = 0.012;
}

TEST_CASE ("beat track: a steady 105 BPM limping loop played by hand - one tempo, every line on its kick")
{
    auto s = make (80, [] (int) { return 105.0; }, 0.015);
    auto b = placeBeats (s.x.data(), s.x.size(), sr);
    CHECK (b.steady);
    CHECK (60.0 / b.periodSec == Catch::Approx (105.0).margin (0.25));
    auto d = dist (s.kicks, b.beats);
    CHECK (d[d.size() * 9 / 10] < frameTol);        // 90 % of the kicks within one frame-ish of a line
    CHECK (b.snapped >= (int) b.beats.size() * 9 / 10);
}

TEST_CASE ("beat track: a drummer speeding up 100 -> 107 BPM - not steady, the lines follow")
{
    auto s = make (90, [] (int k) { return 100.0 + 7.0 * k / 89.0; }, 0.01);
    auto b = placeBeats (s.x.data(), s.x.size(), sr);
    CHECK_FALSE (b.steady);
    auto d = dist (s.kicks, b.beats);
    CHECK (d[d.size() * 9 / 10] < frameTol);
}

TEST_CASE ("beat track: 8ths between the beats keep the limp (the hat at 0.42 of the beat, not 0.5)")
{
    auto s = make (60, [] (int) { return 105.0; }, 0.0);
    auto fine = fineEnvelope (s.x.data(), s.x.size(), sr);
    // the beats = the kicks themselves: only the subdivision is tested here
    auto lines = subdivide (fine, s.kicks, 2, 0.08, percentile (fine, 0.9));
    REQUIRE (lines.size() == s.kicks.size() * 2 - 1);
    int on = 0;
    for (size_t k = 0; k + 1 < s.kicks.size(); ++k)
        if (std::abs (lines[2 * k + 1] - s.hats[2 * k]) < frameTol) ++on;
    CHECK (on >= (int) (s.kicks.size() - 1) * 9 / 10);
}

TEST_CASE ("beat track: the downbeat is the beat with the most low end")
{
    auto s = make (64, [] (int) { return 105.0; }, 0.0);
    // a second kick on beat 3 of every 4 (counting from 0): that position must win
    for (size_t k = 2; k < s.kicks.size(); k += 4) kick (s.x, s.kicks[k] + 0.0);
    std::vector<double> str;
    CHECK (lowEndDownbeat (s.x.data(), s.x.size(), sr, s.kicks, 4, &str) == 2);
}

TEST_CASE ("beat track: a line's time is the hit's attack (isolated kicks and hats, median within 2 ms)")
{
    // (2026-11-19) with the frame's middle as its time the lines came 7.4 - 8.6 ms early; measured offsets now in use
    auto s = make (40, [] (int) { return 105.0; }, 0.0);
    auto fine = fineEnvelope (s.x.data(), s.x.size(), sr);
    const float thr = percentile (fine, hitPercentile);
    std::vector<double> err;
    for (auto k : s.kicks) if (auto t = strongestOnset (fine, k - 0.04, k + 0.04, thr); t >= 0) err.push_back (t - k);
    REQUIRE (err.size() >= 36);
    std::sort (err.begin(), err.end());
    CHECK (std::abs (err[err.size() / 2]) < 0.002);
}

TEST_CASE ("beat track: a 6/8 limping loop (each dotted beat long-short-short 0.40 / 0.30 / 0.30) - the eighths keep the limp")
{
    // a kick on the dotted beat, hats on its 2nd and 3rd eighths at 0.40 and 0.70 of it (an even split: 0.333, 0.667)
    std::mt19937 rng (68);
    const double D = 60.0 / 105.0;
    std::vector<float> x ((size_t) ((32 * D + 1.5) * sr), 0.0f);
    std::vector<double> kicks, hats;
    for (int k = 0; k < 32; ++k)
    {
        const double t = 0.5 + D * k;
        kick (x, t); kicks.push_back (t);
        for (double f : { 0.40, 0.70 }) { hat (x, t + f * D, rng, 0.35f); hats.push_back (t + f * D); }
    }
    auto b = placeBeats (x.data(), x.size(), sr);
    CHECK (60.0 / b.periodSec == Catch::Approx (105.0).margin (0.25));
    auto fine = fineEnvelope (x.data(), x.size(), sr);
    auto lines = subdivide (fine, kicks, 3, 0.10, percentile (fine, hitPercentile));
    int on = 0;
    for (auto h : hats) { double best = 1; for (auto l : lines) best = std::min (best, std::abs (l - h)); if (best < 0.005) ++on; }
    CHECK (on >= (int) hats.size() * 9 / 10);
}
