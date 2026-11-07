// The F0 benchmark on the synthetic signals: cent errors (markdown table) and speed against real time.
//   mspitch_bench [sampleRate]
#include "mspitch/analysis/Evaluate.h"
#include "mspitch/analysis/PYin.h"
#include "mspitch/analysis/Notes.h"
#include <string>
#include <vector>
#include <chrono>
#include <cstdio>
#include <cstdlib>

int main (int argc, char** argv)
{
    const double sr = argc > 1 ? std::atof (argv[1]) : 44100.0;
    mspitch::PYin yin;
    std::printf ("pYIN (mspitch), hop %.1f ms, window %.1f ms, %.0f Hz\n\n%s", yin.getParams().hopSeconds * 1000, yin.getParams().windowSeconds * 1000, sr,
                 mspitch::metricsHeader().c_str());
    double audio = 0, cpu = 0;
    for (auto& s : mspitch::TestScores::all (sr))
    {
        mspitch::GroundTruth g;
        auto sig = mspitch::synthesize (s, &g);
        const auto t0 = std::chrono::steady_clock::now();
        auto track = yin.analyse (sig);
        cpu += std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        audio += sig.durationSeconds();
        std::printf ("%s", mspitch::metricsRow (s.name, mspitch::evaluate (track, g)).c_str());
    }
    std::printf ("\nspeed: %.1f s of audio in %.3f s = %.0fx real time (one core)\n", audio, cpu, audio / cpu);

    // note split
    std::vector<mspitch::SynthScore> sets = mspitch::TestScores::all (sr);
    for (uint32_t seed = 1; seed <= 6; ++seed) sets.push_back (mspitch::TestScores::phrases (seed, sr));
    std::printf ("\nnote split (onsets within 50 ms)\n\n%s", mspitch::noteMetricsHeader().c_str());
    for (auto& s : sets)
    {
        auto notes = mspitch::splitNotes (yin.analyse (mspitch::synthesize (s)));
        std::printf ("%s", mspitch::noteMetricsRow (s.name, mspitch::evaluateNotes (notes, s)).c_str());
    }
    return 0;
}
