// maxengine_tool (ours): the yardstick's command line.
//   gen <dir>                      the test sources (deterministic), 48 kHz 32-bit float
//   render <case.json> <out.wav>   our engine's render of a case
//   bench <tracks> [sources dir]   the graph's time per block at 0 / 1 / 3 worker threads
//   tempo <case.json> <out.txt>    the tempo map's table of a tempo case: "beat seconds bar beatInBar" per line
//   tablediff <a.txt> <b.txt> [maxDiff]   the largest difference between two such tables (seconds / beats); exit 1 over maxDiff
//   null <reference.wav> <test.wav> [minUnderDb] [skipFrames]   the residual; exit code 1 when it is not at least minUnderDb under
#include "maxengine/Json.h"
#include "maxengine/Player.h"
#include "maxengine/Render.h"
#include "maxengine/Tempo.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <thread>
#include <random>
#include <stdexcept>
#include <vector>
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
    // sines at 44.1 kHz (for projects at 48 kHz): 1 kHz, 10 kHz and 18 kHz, 4 s, at -6 dBFS
    for (int hz : { 1000, 10000, 18000 })
    {
        Audio a; a.sampleRate = 44100; a.ch.assign (1, std::vector<float> ((size_t) (4 * 44100)));
        for (size_t i = 0; i < a.ch[0].size(); ++i) a.ch[0][i] = 0.5f * (float) std::sin (6.283185307179586 * hz * (double) i / 44100.0);
        writeWavFloat (dir + "/sine" + std::to_string (hz) + "_441.wav", a);
    }
    std::printf ("sources in %s: drums.wav tone.wav noise.wav (8 s, 48 kHz, float), sine1000 / 10000 / 18000_441.wav (4 s, 44.1 kHz)\n", dir.c_str());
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
        if (cmd == "bench" && argc >= 3)
        {
            // how fast the graph plays `tracks` tracks (each a stereo clip with fades) per thread count: the time per
            // 512-frame block (median and worst of 10 s of audio) as a share of the block's own 10.67 ms at 48 kHz
            const int tracks = std::atoi (argv[2]);
            const std::string dir = argc > 3 ? argv[3] : ".";
            Project p; p.length = 10.0; p.panLaw = PanLaw::minus3; p.dir = dir; p.sources["s"] = "noise.wav";
            for (int i = 0; i < tracks; ++i)
            {
                Track t; t.volumeDb = -12.0 - (i % 7); t.pan = -1.0 + 2.0 * (i % 9) / 8.0;
                for (int k = 0; k < 5; ++k) { Clip c; c.source = "s"; c.start = 2.0 * k; c.length = 2.0; c.offset = 0.01 * i; c.fadeIn = 0.02; c.fadeOut = 0.05; t.clips.push_back (c); }
                p.tracks.push_back (t);
            }
            const int hw = (int) std::thread::hardware_concurrency();
            std::printf ("%d tracks, 48 kHz, block 512 (10.67 ms); this machine has %d hardware threads\n", tracks, hw);
            for (int threads : { 0, 1, 3 })
            {
                Player pl (p, 512, threads);
                std::vector<float> l (512), r (512); std::vector<double> ms;
                for (long long b = 0; b + 512 <= 480000; b += 512)
                {
                    const auto t0 = std::chrono::steady_clock::now();
                    pl.process (l.data(), r.data(), 512);
                    ms.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
                }
                std::sort (ms.begin(), ms.end());
                const double block = 512.0 / 48000.0 * 1000.0;
                std::printf ("  %d worker thread(s): median %.3f ms (%.1f %% of a block), worst %.3f ms (%.1f %%)\n",
                             threads, ms[ms.size() / 2], 100.0 * ms[ms.size() / 2] / block, ms.back(), 100.0 * ms.back() / block);
            }
            return 0;
        }
        if (cmd == "tempo" && argc == 4)
        {
            const auto j = Json::parseFile (argv[2]);
            std::vector<TempoPoint> ts; std::vector<TimeSigPoint> ss;
            for (auto& t : j.arr ("tempos")) ts.push_back ({ t.num ("beat", 0), t.num ("bpm", 120), (float) t.num ("curve", 1) });
            for (auto& g : j.arr ("sigs")) ss.push_back ({ g.num ("beat", 0), (int) g.num ("numerator", 4), (int) g.num ("denominator", 4) });
            TempoMap m (ts, ss, j.flag ("beatIsSignatureNote", false));
            FILE* f = std::fopen (argv[3], "w");
            if (f == nullptr) throw std::runtime_error (std::string ("cannot write ") + argv[3]);
            const auto& r = j.arr ("beats");
            for (double b = r.at (0).n; b <= r.at (1).n + 1.0e-9; b += r.at (2).n)
            {
                const auto bb = m.toBarBeat (b);
                std::fprintf (f, "%.6f %.9f %d %.6f\n", b, m.toTime (b), bb.bar, bb.beat);
            }
            std::fclose (f);
            return 0;
        }
        if (cmd == "tablediff" && argc >= 4)
        {
            FILE* a = std::fopen (argv[2], "r"); FILE* b = std::fopen (argv[3], "r");
            if (a == nullptr || b == nullptr) throw std::runtime_error ("cannot open the tables");
            double worstT = 0, worstB = 0; int rows = 0, barsOff = 0;
            double b1, t1, x1, b2, t2, x2; int r1, r2;
            while (std::fscanf (a, "%lf %lf %d %lf", &b1, &t1, &r1, &x1) == 4 && std::fscanf (b, "%lf %lf %d %lf", &b2, &t2, &r2, &x2) == 4)
            {
                ++rows; worstT = std::max (worstT, std::abs (t1 - t2));
                // (a beat right on a bar line may be told as "bar n, beat 0" or "bar n - 1, beat numerator" by rounding)
                if (r1 != r2 && ! (std::abs (x1 - x2) > 0.5)) ++barsOff;
                if (r1 == r2) worstB = std::max (worstB, std::abs (x1 - x2));
            }
            const double lim = argc > 4 ? std::atof (argv[4]) : 1.0e-6;
            std::printf ("%d rows; seconds differ by at most %.3g; beat-in-bar by at most %.3g; bars differ in %d rows\n", rows, worstT, worstB, barsOff);
            return rows > 0 && worstT <= lim && worstB <= 1.0e-4 && barsOff == 0 ? 0 : 1;
        }
        if (cmd == "null" && argc >= 4)
        {
            const long long skip = argc > 5 ? std::atoll (argv[5]) : 0;
            const auto r = nullTest (readWav (argv[2]), readWav (argv[3]), skip);
            const double need = argc > 4 ? std::atof (argv[4]) : 0.0;
            std::printf ("residual rms %.1f dBFS, peak %.1f dBFS; reference rms %.1f dBFS; %.1f dB under the reference%s\n",
                         r.residualRmsDb, r.residualPeakDb, r.referenceRmsDb, r.underReferenceDb, r.sameLength ? "" : "; LENGTHS DIFFER");
            if (skip > 0) std::printf ("  (from frame %lld on)\n", skip);
            return r.sameLength && r.underReferenceDb >= need ? 0 : 1;
        }
        std::fprintf (stderr, "usage: maxengine_tool gen <dir> | render <case.json> <out.wav> | null <ref.wav> <test.wav> [minUnderDb]\n");
        return 2;
    }
    catch (const std::exception& e) { std::fprintf (stderr, "maxengine_tool: %s\n", e.what()); return 3; }
}
