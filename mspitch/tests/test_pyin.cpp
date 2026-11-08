#include <catch_amalgamated.hpp>
#include <limits>
#include <cmath>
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

// Timing: on a glide the analysed F0 must sit on the frame's own time, not half a period later (tester finding,
// 2026-11-08). Method: a sine gliding 110 -> 440 Hz exponentially over 2 s; the mean signed cent error over the
// voiced middle of the glide shows a lag as a positive bias (the F0 measured is the one from later in the glide).
// Measured 2026-11-08: +2.92 cents before the fix, +0.08 after.
TEST_CASE ("pYIN timing: no half-period lag on a glide", "[pyin]")
{
    const double sr = 48000, dur = 2.0, f1 = 110, f2 = 440;
    mspitch::Signal sig; sig.sampleRate = sr; sig.samples.resize ((size_t) (sr * dur));
    double ph = 0;
    auto fAt = [&] (double t) { return f1 * std::pow (f2 / f1, t / dur); };
    for (size_t i = 0; i < sig.samples.size(); ++i) { ph += 2 * 3.14159265358979 * fAt ((double) i / sr) / sr; sig.samples[i] = (float) (0.5 * std::sin (ph)); }
    auto tr = mspitch::PYin().analyse (sig);
    double sum = 0; int n = 0;
    for (auto& f : tr.frames)
        if (f.time > 0.3 && f.time < 1.7 && f.hz > 0) { sum += 1200 * std::log2 (f.hz / fAt (f.time)); ++n; }
    REQUIRE (n > 100);
    const double bias = sum / n;
    std::printf ("pYIN glide bias: %.2f cents over %d frames\n", bias, n);
    CHECK (std::abs (bias) < 1.0);
}

// one inf sample must not make the whole file unvoiced (tester finding 2026-11-08)
TEST_CASE ("pYIN: an inf sample does not silence the analysis", "[pyin]")
{
    mspitch::Signal sig; sig.sampleRate = 48000; sig.samples.resize (48000);
    for (size_t i = 0; i < sig.samples.size(); ++i) sig.samples[i] = (float) (0.5 * std::sin (2 * 3.14159265358979 * 220.0 * (double) i / 48000.0));
    sig.samples[1000] = std::numeric_limits<float>::infinity();
    auto tr = mspitch::PYin().analyse (sig);
    int voiced = 0;
    for (auto& f : tr.frames) if (f.hz > 0) ++voiced;
    CHECK (voiced > (int) tr.frames.size() / 2);
}
