// maxengine_tool (ours): the yardstick's command line.
//   gen <dir>                      the test sources (deterministic), 48 kHz 32-bit float
//   render <case.json> <out.wav>   our engine's render of a case
//   null <reference.wav> <test.wav> [minUnderDb]   the residual; exit code 1 when it is not at least minUnderDb under
#include "maxengine/Render.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

using namespace maxengine;

static void gen (const std::string& dir)
{
    const double sr = 48000; const size_t n = (size_t) (8 * sr);
    std::mt19937 rng (20261121); std::uniform_real_distribution<float> u (-1, 1);
    // drums: stereo, a kick every 0.5 s (a sine falling 110 -> 50 Hz), a noise hat between, the hat right of centre
    {
        Audio a; a.sampleRate = sr; a.ch.assign (2, std::vector<float> (n, 0.0f));
        for (int k = 0; k < 16; ++k)
        {
            const size_t at = (size_t) (k * 0.5 * sr); double ph = 0;
            for (size_t i = 0; i < (size_t) (0.25 * sr) && at + i < n; ++i)
            {
                const double t = (double) i / sr; ph += 6.283185307179586 * (50.0 + 60.0 * std::exp (-t / 0.03)) / sr;
                const float v = (float) (0.7 * std::exp (-t / 0.08) * std::sin (ph));
                a.ch[0][at + i] += v; a.ch[1][at + i] += v;
            }
            const size_t ah = at + (size_t) (0.25 * sr); float prev = 0;
            for (size_t i = 0; i < (size_t) (0.05 * sr) && ah + i < n; ++i)
            {
                const float w = u (rng), hp = w - prev; prev = w;
                const float v = 0.25f * hp * (float) std::exp (-(double) i / sr / 0.012);
                a.ch[0][ah + i] += 0.6f * v; a.ch[1][ah + i] += v;
            }
        }
        writeWavFloat (dir + "/drums.wav", a);
    }
    // tone: mono, 220 Hz with five harmonics and a slow tremolo
    {
        Audio a; a.sampleRate = sr; a.ch.assign (1, std::vector<float> (n));
        for (size_t i = 0; i < n; ++i)
        {
            const double t = (double) i / sr; double v = 0;
            for (int h = 1; h <= 5; ++h) v += std::sin (6.283185307179586 * 220.0 * h * t) / h;
            a.ch[0][i] = (float) (0.3 * v * (0.8 + 0.2 * std::sin (6.283185307179586 * 0.7 * t)));
        }
        writeWavFloat (dir + "/tone.wav", a);
    }
    // noise: stereo, the two sides unrelated
    {
        Audio a; a.sampleRate = sr; a.ch.assign (2, std::vector<float> (n));
        for (size_t i = 0; i < n; ++i) { a.ch[0][i] = 0.25f * u (rng); a.ch[1][i] = 0.25f * u (rng); }
        writeWavFloat (dir + "/noise.wav", a);
    }
    std::printf ("sources in %s: drums.wav tone.wav noise.wav (8 s, 48 kHz, float)\n", dir.c_str());
}

int main (int argc, char** argv)
{
    try
    {
        const std::string cmd = argc > 1 ? argv[1] : "";
        if (cmd == "gen" && argc == 3) { gen (argv[2]); return 0; }
        if (cmd == "render" && argc == 4)
        {
            auto p = Project::load (argv[2]);
            writeWavFloat (argv[3], render (p));
            return 0;
        }
        if (cmd == "null" && argc >= 4)
        {
            const auto r = nullTest (readWav (argv[2]), readWav (argv[3]));
            const double need = argc > 4 ? std::atof (argv[4]) : 0.0;
            std::printf ("residual rms %.1f dBFS, peak %.1f dBFS; reference rms %.1f dBFS; %.1f dB under the reference%s\n",
                         r.residualRmsDb, r.residualPeakDb, r.referenceRmsDb, r.underReferenceDb, r.sameLength ? "" : "; LENGTHS DIFFER");
            return r.sameLength && r.underReferenceDb >= need ? 0 : 1;
        }
        std::fprintf (stderr, "usage: maxengine_tool gen <dir> | render <case.json> <out.wav> | null <ref.wav> <test.wav> [minUnderDb]\n");
        return 2;
    }
    catch (const std::exception& e) { std::fprintf (stderr, "maxengine_tool: %s\n", e.what()); return 3; }
}
