#include <catch_amalgamated.hpp>
#include "mspitch/core/Synth.h"
#include "mspitch/core/WavIO.h"
#include "mspitch/core/Units.h"
#include <cmath>
#include <filesystem>
using Catch::Approx;

TEST_CASE ("the ground truth follows the score", "[synth]")
{
    auto s = mspitch::TestScores::stableMicrotonal();
    mspitch::GroundTruth g;
    auto sig = mspitch::synthesize (s, &g);
    REQUIRE (! sig.empty());
    // the middle of every note is voiced at exactly its cents
    for (auto& n : s.notes)
    {
        const auto f = (size_t) std::lround ((n.start + n.duration / 2) / g.hopSeconds);
        REQUIRE (f < g.cents.size());
        CHECK (g.voiced[f]);
        CHECK (g.cents[f] == Approx (n.cents).margin (1e-9));
    }
    CHECK_FALSE (g.voiced[0]);      // the lead-in rest
}

TEST_CASE ("vibrato and glides are in the ground truth", "[synth]")
{
    auto v = mspitch::TestScores::vibrato();
    double mn = 1e9, mx = -1e9;
    const auto& n = v.notes[1];     // 50 cents deep
    for (double t = n.start + 0.5; t < n.start + n.duration - 0.05; t += 0.001)
    { auto c = mspitch::scorePitchAt (v, t); mn = std::min (mn, c); mx = std::max (mx, c); }
    CHECK (mx - n.cents == Approx (50.0).margin (0.5));
    CHECK (n.cents - mn == Approx (50.0).margin (0.5));

    auto p = mspitch::TestScores::portamento();
    const auto& g = p.notes[3];     // 300 ms slide 6500 -> 7200
    CHECK (mspitch::scorePitchAt (p, g.start + 0.001) == Approx (p.notes[2].cents).margin (1.0));
    CHECK (mspitch::scorePitchAt (p, g.start + g.glideIn * 0.5) == Approx ((p.notes[2].cents + g.cents) / 2).margin (1.0));
    CHECK (mspitch::scorePitchAt (p, g.start + g.glideIn + 0.01) == Approx (g.cents));
}

TEST_CASE ("WAV round trip keeps the samples", "[synth][wav]")
{
    auto s = mspitch::TestScores::melisma (48000.0);
    auto sig = mspitch::synthesize (s);
    const auto path = (std::filesystem::temp_directory_path() / "mspitch_rt.wav").string();
    REQUIRE (mspitch::writeWav (path, sig));
    mspitch::Signal back;
    REQUIRE (mspitch::readWav (path, back));
    CHECK (back.sampleRate == 48000.0);
    REQUIRE (back.samples.size() == sig.samples.size());
    for (size_t i = 0; i < sig.samples.size(); i += 997) CHECK (back.samples[i] == sig.samples[i]);
    std::filesystem::remove (path);
}
