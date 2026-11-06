// Writes the synthetic test signals: <dir>/<name>.wav (32-bit float) and <dir>/<name>.json (score + ground truth F0).
//   mspitch_synth <dir> [sampleRate]
#include "mspitch/core/Synth.h"
#include "mspitch/core/WavIO.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 2) { std::fprintf (stderr, "usage: mspitch_synth <dir> [sampleRate]\n"); return 2; }
    const std::string dir = argv[1];
    const double sr = argc > 2 ? std::atof (argv[2]) : 44100.0;
    std::filesystem::create_directories (dir);
    for (auto& s : mspitch::TestScores::all (sr))
    {
        mspitch::GroundTruth g;
        auto sig = mspitch::synthesize (s, &g);
        const auto base = dir + "/" + s.name;
        if (! mspitch::writeWav (base + ".wav", sig) || ! mspitch::writeGroundTruthJson (base + ".json", s, g))
        { std::fprintf (stderr, "could not write %s\n", base.c_str()); return 1; }
        std::printf ("%s  %.2f s  %zu notes\n", base.c_str(), sig.durationSeconds(), s.notes.size());
    }
    return 0;
}
