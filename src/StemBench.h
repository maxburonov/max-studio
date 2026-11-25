#pragma once
#include "NeuralModels.h"
#include <thread>

//==============================================================================
// Stem Splitter benchmark (TODO 369, 2026-11-26): "Max Studio --stem-bench" (started by "Run stem bench.command") measures, on THIS
// Mac, 1) how long one model run (a 7.8 s piece) takes with different CPU thread counts (and, with --with-ane, on the Neural
// Engine / GPU), 2) what two models side by side give, 3) how clean the stems are: a vocal take and its instrumental (two
// files we know) are mixed, split, and the stems compared with the known parts (SDR in dB, higher = cleaner) for the settings
// the Stem Splitter has or could have. Everything goes to the log file line by line, so a half result survives.
namespace StemBench
{
    struct Log
    {
        File file;
        void line (const String& s) const
        {
            std::cout << s << std::endl;
            file.appendText (Time::getCurrentTime().toString (true, true, true, true) + "  " + s + "\n");
        }
    };

    // 10 log10 (energy of the known part / energy of what is left when the stem is taken off it), both channels
    inline double sdrDb (const std::vector<float>& refL, const std::vector<float>& refR, const std::vector<float>& estL, const std::vector<float>& estR)
    {
        double num = 0, den = 0;
        const size_t n = std::min (std::min (refL.size(), refR.size()), std::min (estL.size(), estR.size()));
        for (size_t i = 0; i < n; ++i)
        {
            num += (double) refL[i] * refL[i] + (double) refR[i] * refR[i];
            const double a = (double) refL[i] - estL[i], b = (double) refR[i] - estR[i];
            den += a * a + b * b;
        }
        return 10.0 * std::log10 (std::max (num, 1.0e-20) / std::max (den, 1.0e-20));
    }

    inline double nowMs() { return Time::getMillisecondCounterHiRes(); }

    inline void run (const File& logFile, const File& vocalFile, const File& instFile, bool withAne)
    {
        Log log { logFile };
        log.line ("STEM BENCH START  Max Studio, " + SystemStats::getCpuModel() + ", " + String (SystemStats::getNumCpus()) + " cores, "
                  + SystemStats::getOperatingSystemName());
       #if MAXSTUDIO_NEURAL
        using Splitter = Neural::DemucsSplitter;
        if (! NeuralModels::have (NeuralModels::demucs) || ! NeuralModels::have (NeuralModels::demucsData))
        { log.line ("STEM BENCH STOP  the htdemucs model is not downloaded"); return; }
        const auto path = NeuralModels::fileOf (NeuralModels::demucs).getFullPathName().toStdString();

        // the test audio: the vocal take + its instrumental (30 s from 60 s in), mixed at half level each (so the sum stays under full
        // scale); the known parts are the same files at the same half level
        std::vector<float> vL, vR, iL, iR;
        const bool haveRefs = vocalFile != File() && instFile != File()
                              && NeuralModels::readStereo (vocalFile, 60.0, 30.0, 1.0, vL, vR) && NeuralModels::readStereo (instFile, 60.0, 30.0, 1.0, iL, iR);
        std::vector<float> mixL, mixR;
        if (haveRefs)
        {
            const size_t n = std::min (std::min (vL.size(), iL.size()), std::min (vR.size(), iR.size()));
            for (auto* v : { &vL, &vR, &iL, &iR }) v->resize (n);
            mixL.resize (n); mixR.resize (n);
            for (size_t i = 0; i < n; ++i)
            {
                vL[i] *= 0.5f; vR[i] *= 0.5f; iL[i] *= 0.5f; iR[i] *= 0.5f;
                mixL[i] = vL[i] + iL[i]; mixR[i] = vR[i] + iR[i];
            }
            log.line ("TEST AUDIO  vocal: " + vocalFile.getFileName() + " + instrumental: " + instFile.getFileName() + ", " + String ((double) n / 44100.0, 1) + " s");
        }
        else
        {
            mixL.resize ((size_t) Splitter::segment * 2); mixR = mixL;
            Random rnd (7);
            for (size_t i = 0; i < mixL.size(); ++i) mixL[i] = mixR[i] = 0.1f * (rnd.nextFloat() - 0.5f) + 0.2f * std::sin ((float) i * 0.02f);
            log.line ("TEST AUDIO  none given (MAXSTUDIO_BENCH_VOCAL / MAXSTUDIO_BENCH_INST): timings only, with a synthetic signal");
        }

        std::vector<float> one ((size_t) 2 * Splitter::segment, 0.0f);
        for (int i = 0; i < Splitter::segment && (size_t) i < mixL.size(); ++i) { one[(size_t) i] = mixL[(size_t) i] * 2.0f; one[(size_t) (Splitter::segment + i)] = mixR[(size_t) i] * 2.0f; }

        // 1. one model run (7.8 s of audio) with different settings
        struct Cfg { String name; int threads; bool ane; uint32_t extra; };
        std::vector<Cfg> cfgs { { "CPU, onnxruntime's own thread count", 0, false, 0 } };
        for (int t : { 2, 4, 6, 8, 10 }) if (t <= SystemStats::getNumCpus()) cfgs.push_back ({ "CPU, " + String (t) + " threads", t, false, 0 });
        if (withAne)
        {
            cfgs.push_back ({ "Neural Engine + GPU (CoreML, all units)", 0, true, 0 });
            cfgs.push_back ({ "GPU + CPU (CoreML, no Neural Engine)", 0, true, 0x020 });      // COREML_FLAG_USE_CPU_AND_GPU
        }
        double bestMs = 1.0e12; int bestThreads = 0;
        for (auto& c : cfgs)
        {
            auto d = std::make_unique<Splitter>();
            const auto t0 = nowMs();
            if (! d->load (path, c.ane, c.threads, c.extra)) { log.line ("RAW  " + c.name + ": could not load - " + String (d->model.error)); continue; }
            const auto loadMs = nowMs() - t0;
            std::vector<float> in = one, out;
            const auto t1 = nowMs();
            const bool first = d->runSegment (in, out);
            const auto firstMs = nowMs() - t1;
            if (! first) { log.line ("RAW  " + c.name + ": the first run failed - " + String (d->model.error)); continue; }
            double sum = 0, mn = 1.0e12;
            const int reps = firstMs > 20000 ? 1 : 3;
            for (int r = 0; r < reps; ++r)
            {
                in = one; const auto t2 = nowMs();
                d->runSegment (in, out);
                const auto ms = nowMs() - t2; sum += ms; mn = std::min (mn, ms);
            }
            const double mean = sum / reps;
            log.line ("RAW  " + c.name + " (" + String (d->model.device) + "): load " + String (loadMs, 0) + " ms, first run " + String (firstMs, 0)
                      + " ms, then " + String (mean, 0) + " ms on average (best " + String (mn, 0) + ") per 7.8 s piece");
            if (! c.ane && mean < bestMs) { bestMs = mean; bestThreads = c.threads; }
        }
        log.line ("RAW  fastest CPU setting: " + (bestThreads == 0 ? String ("onnxruntime's own") : String (bestThreads) + " threads") + ", " + String (bestMs, 0) + " ms per piece");

        // 2. two models side by side, each with half the threads: pieces per second against one model with all of them
        {
            const int cores = std::max (2, SystemStats::getNumCpus());
            const int each = std::max (1, cores / 2);
            auto a = std::make_unique<Splitter>(), b = std::make_unique<Splitter>();
            if (a->load (path, false, each) && b->load (path, false, each))
            {
                std::vector<float> w = one, o;
                a->runSegment (w, o); w = one; b->runSegment (w, o);                                   // (warm up)
                const int per = 3;
                const auto t0 = nowMs();
                auto work = [&] (Splitter* m) { std::vector<float> in2 = one, o2; for (int r = 0; r < per; ++r) { in2 = one; m->runSegment (in2, o2); } };
                std::thread ta (work, a.get()), tb (work, b.get());
                ta.join(); tb.join();
                const auto wall = nowMs() - t0;
                log.line ("PAIR  2 models x " + String (each) + " threads: " + String (wall / (2.0 * per), 0) + " ms per piece (" + String (2 * per)
                          + " pieces in " + String (wall, 0) + " ms) - compare with the single-model lines above");
            }
            else log.line ("PAIR  could not load two models");
        }

        // 3. how clean: the known parts against the stems (only with test audio)
        if (haveRefs)
        {
            const size_t n = mixL.size();
            bool all[4] = { true, true, true, true };
            auto report = [&] (const String& name, std::vector<float> st[8], double ms)
            {
                std::vector<float> aL (n, 0.0f), aR (n, 0.0f);
                for (size_t i = 0; i < n; ++i)
                    for (int k = 0; k < 3; ++k) { aL[i] += i < st[k * 2].size() ? st[k * 2][i] : 0.0f; aR[i] += i < st[k * 2 + 1].size() ? st[k * 2 + 1][i] : 0.0f; }
                double sumErr = 0, mixE = 0;
                for (size_t i = 0; i < n; ++i)
                {
                    const double sl = (double) aL[i] + (i < st[6].size() ? st[6][i] : 0.0f), sr = (double) aR[i] + (i < st[7].size() ? st[7][i] : 0.0f);
                    sumErr += (sl - mixL[i]) * (sl - mixL[i]) + (sr - mixR[i]) * (sr - mixR[i]);
                    mixE += (double) mixL[i] * mixL[i] + (double) mixR[i] * mixR[i];
                }
                log.line ("QUALITY  " + name + ": vocals " + String (sdrDb (vL, vR, st[6], st[7]), 2) + " dB, instrumental " + String (sdrDb (iL, iR, aL, aR), 2)
                          + " dB, parts add up to the mix within " + String (10.0 * std::log10 (std::max (sumErr, 1.0e-20) / std::max (mixE, 1.0e-20)), 1)
                          + " dB, " + String (ms / 1000.0, 1) + " s");
            };

            // the 4-stem model at different chunk overlaps (what Fast and Balanced use: 25 % and 50 %)
            for (float overlap : { 0.25f, 0.5f, 0.75f })
            {
                auto d = std::make_unique<Splitter>();
                if (! d->load (path, false, bestThreads)) continue;
                std::vector<float> st[8];
                const auto t0 = nowMs();
                const bool ok = d->separate (mixL, mixR, all, st, {}, overlap);
                const auto ms = nowMs() - t0;
                if (ok) report ("4-stem model, overlap " + String ((int) (overlap * 100)) + " %", st, ms);
                else log.line ("QUALITY  4-stem model, overlap " + String ((int) (overlap * 100)) + " %: failed");
            }

            // the same at overlap 50 %, run twice with the song moved by 0.25 s and the two results averaged
            {
                auto d = std::make_unique<Splitter>();
                if (d->load (path, false, bestThreads))
                {
                    const size_t off = 11025;
                    std::vector<float> sL (off + n, 0.0f), sR (off + n, 0.0f);
                    std::copy (mixL.begin(), mixL.end(), sL.begin() + (std::ptrdiff_t) off);
                    std::copy (mixR.begin(), mixR.end(), sR.begin() + (std::ptrdiff_t) off);
                    std::vector<float> a[8], b[8], avg[8];
                    const auto t0 = nowMs();
                    const bool ok = d->separate (mixL, mixR, all, a, {}, 0.5f) && d->separate (sL, sR, all, b, {}, 0.5f);
                    const auto ms = nowMs() - t0;
                    if (ok)
                    {
                        for (int k = 0; k < 8; ++k)
                        {
                            avg[k].resize (n);
                            for (size_t i = 0; i < n; ++i) avg[k][i] = 0.5f * (a[k][i] + b[k][off + i]);
                        }
                        report ("4-stem model, overlap 50 %, two runs moved by 0.25 s, averaged", avg, ms);
                    }
                }
            }

            // Best: the fine-tuned model of each stem (all four, then the vocals alone)
            for (bool vocalsOnly : { false, true })
            {
                bool want[4] = { ! vocalsOnly, ! vocalsOnly, ! vocalsOnly, true };
                std::vector<float> st[8];
                String err;
                const auto t0 = nowMs();
                const bool ok = NeuralModels::separateStems (mixL, mixR, want, 2, st, {}, err);
                const auto ms = nowMs() - t0;
                if (! ok) { log.line (String ("QUALITY  Best (fine-tuned models") + (vocalsOnly ? ", vocals only" : "") + "): failed - " + err); continue; }
                if (vocalsOnly)
                    log.line ("QUALITY  Best, vocals only: vocals " + String (sdrDb (vL, vR, st[6], st[7]), 2) + " dB, " + String (ms / 1000.0, 1) + " s");
                else
                    report ("Best (a fine-tuned model per stem, overlap 50 %)", st, ms);
            }
        }
        log.line ("STEM BENCH DONE");
       #else
        log.line ("STEM BENCH STOP  this build has no ONNX Runtime");
       #endif
    }
}
