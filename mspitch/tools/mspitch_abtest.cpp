// Stage 2d: the material for the blind listening test of the two sound engines (A: WORLD-type, B: PSOLA).
//   mspitch_abtest <out folder> <song.wav> [<song.wav> ...]
// From each song (the user's own vocals, songs held out of every training): one phrase of about 7 s where the voice
// sings most, and three edits a person makes every day, each rendered by A and by B (and the phrase as it was):
//   tune  - every note's centre pulled onto the nearest 12-TET note (the curve inside the note - vibrato, slides -
//           kept: the shift is the note's own median, not the frame's)
//   up3   - the phrase 300 cents up (a minor third)
//   down5 - the phrase 500 cents down (a fourth)
// Files: <song>_<edit>_A.wav, <song>_<edit>_B.wav, <song>_orig.wav (16-bit, mono = the mix of the channels).
#include "mspitch/analysis/Notes.h"
#include "mspitch/analysis/PYin.h"
#include "mspitch/core/Units.h"
#include "mspitch/core/WavIO.h"
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/ml/HarmonicNet.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace mspitch;

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: mspitch_abtest <out folder> <song.wav> ...\n"); return 1; }
    const fs::path outDir = argv[1];
    fs::create_directories (outDir);
    HarmonicNet net; net.loadBuiltIn();
    const double segSeconds = 7.0;
    for (int a = 2; a < argc; ++a)
    {
        const fs::path in = argv[a];
        Signal sig; std::string err;
        if (! readWav (in.string(), sig, -1, &err)) { std::printf ("%s: %s\n", in.filename().string().c_str(), err.c_str()); continue; }
        auto py = PYin().analyse (sig);
        auto t = neuralTrack (sig, py, net, NeuralMode::model);
        const double hop = t.hopSeconds;
        // the phrase: the 7 s window with the most voiced frames (not the first or last 10 %)
        const size_t win = (size_t) (segSeconds / hop), nf = t.frames.size();
        if (nf < win + 10) continue;
        std::vector<int> c (nf + 1, 0);
        for (size_t k = 0; k < nf; ++k) c[k + 1] = c[k] + (t.frames[k].voiced ? 1 : 0);
        size_t best = nf / 10; int bestV = -1;
        for (size_t k = nf / 10; k + win < nf - nf / 10; k += 20)
            if (c[k + win] - c[k] > bestV) { bestV = c[k + win] - c[k]; best = k; }
        const size_t s0 = (size_t) ((double) best * hop * sig.sampleRate), len = (size_t) (segSeconds * sig.sampleRate);
        Signal seg; seg.sampleRate = sig.sampleRate;
        seg.samples.assign (sig.samples.begin() + (long) s0, sig.samples.begin() + (long) std::min (sig.samples.size(), s0 + len));
        auto st = neuralTrack (seg, PYin().analyse (seg), net, NeuralMode::model);
        auto notes = splitNotes (st);
        const std::string stem = in.stem().string();
        writeWav ((outDir / (stem + "_orig.wav")).string(), seg, 16);
        for (const char* edit : { "tune", "up3", "down5" })
        {
            PitchEdit e; e.hopSeconds = st.hopSeconds;
            for (auto& f : st.frames) { e.sourceHz.push_back (f.voiced ? f.hz : 0.0); e.shiftCents.push_back (0.0); }
            const std::string ed = edit;
            for (size_t k = 0; k < st.frames.size(); ++k)
                if (st.frames[k].voiced) e.shiftCents[k] = ed == "up3" ? 300.0 : ed == "down5" ? -500.0 : 0.0;
            if (ed == "tune")
                for (auto& n : notes)
                {
                    const double centre = n.centreCents;
                    const double target = std::round (centre / 100.0) * 100.0;
                    for (size_t k = (size_t) n.firstFrame; k <= (size_t) n.lastFrame && k < e.shiftCents.size(); ++k)
                        if (st.frames[k].voiced) e.shiftCents[k] = target - centre;
                }
            auto outA = WorldShifter().render (seg, e);
            auto outB = PsolaShifter().render (seg, e);
            writeWav ((outDir / (stem + "_" + ed + "_A.wav")).string(), outA, 16);
            writeWav ((outDir / (stem + "_" + ed + "_B.wav")).string(), outB, 16);
        }
        std::printf ("%s: phrase at %.1f s, %d notes\n", stem.c_str(), (double) s0 / sig.sampleRate, (int) notes.size());
    }
    return 0;
}
