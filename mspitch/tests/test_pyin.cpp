#include <catch_amalgamated.hpp>
#include "mspitch/analysis/Evaluate.h"
#include "mspitch/analysis/PYin.h"
#include <cstdio>
#include <iostream>
using Catch::Approx;

// The regression limits below were set after measuring (see the table this test prints and
// docs/pitch/STAGE1_REPORT.md): they guard against getting worse, they are not targets.
TEST_CASE ("pYIN on synthetic singing: cent errors", "[pyin]")
{
    mspitch::PYin yin;
    std::string table = mspitch::metricsHeader();
    for (auto& s : mspitch::TestScores::all())
    {
        mspitch::GroundTruth g;
        auto sig = mspitch::synthesize (s, &g);
        auto m = mspitch::evaluate (yin.analyse (sig), g);
        table += mspitch::metricsRow (s.name, m);
        INFO (s.name);
        CHECK (m.octaveErrors < 0.01);
        CHECK (m.voicingRecall > 0.9);
        if (s.name == "stable-microtonal" || s.name == "low-male" || s.name == "high")
        {
            CHECK (m.steadyMedianAbsCents < 2.0);
            CHECK (m.steadyRpa10 > 0.97);
        }
    }
    std::cout << "\n" << table << std::endl;
}

TEST_CASE ("a single steady tone is found to a fraction of a cent", "[pyin]")
{
    mspitch::SynthScore s;
    s.name = "single";
    for (double cents : { 4537.0, 6914.0, 7853.0 })
    {
        s.notes = { mspitch::SynthNote{ 0.05, 0.5, cents } };
        auto sig = mspitch::synthesize (s);
        auto track = mspitch::PYin().analyse (sig);
        int n = 0; double sum = 0;
        for (auto& f : track.frames) if (f.time > 0.15 && f.time < 0.45 && f.voiced) { sum += f.cents; ++n; }
        REQUIRE (n > 40);
        CHECK (sum / n == Approx (cents).margin (1.0));
    }
}

TEST_CASE ("silence and noise are unvoiced", "[pyin]")
{
    mspitch::Signal quiet; quiet.samples.assign (44100, 0.0f);
    for (auto& f : mspitch::PYin().analyse (quiet).frames) CHECK_FALSE (f.voiced);
    mspitch::SynthScore s; s.name = "noise"; s.noiseDb = -20; s.notes = {};
    s.notes.push_back (mspitch::SynthNote{ 5.0, 0.0001, 6900 });   // (no note inside the first second)
    auto sig = mspitch::synthesize (s);
    sig.samples.resize (44100);
    int voiced = 0, total = 0;
    for (auto& f : mspitch::PYin().analyse (sig).frames) { ++total; if (f.voiced) ++voiced; }
    CHECK ((double) voiced / total < 0.05);
}
