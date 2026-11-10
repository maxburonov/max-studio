#pragma once
// Max Studio neural models, run by ONNX Runtime.
//  Mac  : CoreML -> Apple Neural Engine + GPU (falls back to the CPU for what they can't do)
//  else : CPU
// Plain C++ (no JUCE) so the tests can use it too. Models live in a folder (see modelDir in Main.cpp);
// when a model is missing the callers use their old DSP way.
#include <onnxruntime_cxx_api.h>
#if __APPLE__
 #include <coreml_provider_factory.h>
#endif
#include "pocketfft_hdronly.h"
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <algorithm>

namespace Neural
{
    inline Ort::Env& env()
    {
        static Ort::Env e (ORT_LOGGING_LEVEL_WARNING, "MaxStudio");
        return e;
    }

    // where a model runs: "Neural Engine" (CoreML), or "CPU"
    struct Model
    {
        std::unique_ptr<Ort::Session> session;
        std::string device = "CPU", error;
        std::vector<std::string> inNames, outNames;
        std::vector<std::vector<int64_t>> inShapes;

        // fixedDims: a symbolic input dimension fixed to this size (the others to 1: the batch)
        bool load (const std::string& path, bool useNeuralEngine = true, const std::vector<std::pair<std::string, int64_t>>& fixedDims = {})
        {
            try
            {
                Ort::SessionOptions so;
                so.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);
                so.SetIntraOpNumThreads (0);
                // the batch size is left open in these models (-1): CoreML then keeps parts of the graph on the
                // CPU and copies between them (a song took 1.5x its length). Fixed to 1, the whole model compiles
                // for the Neural Engine.
                try
                {
                    Ort::SessionOptions probeOpts;
                    probeOpts.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_DISABLE_ALL);
                    Ort::Session probe (env(), path.c_str(), probeOpts);
                    for (size_t i = 0; i < probe.GetInputCount(); ++i)
                    {
                        auto typeInfo = probe.GetInputTypeInfo (i);          // (owns what info points into)
                        auto info = typeInfo.GetTensorTypeAndShapeInfo();
                        auto shape = info.GetShape();
                        std::vector<const char*> names (shape.size(), nullptr);
                        info.GetSymbolicDimensions (names.data(), names.size());
                        for (size_t d = 0; d < shape.size(); ++d)
                            if (shape[d] < 0 && names[d] != nullptr && names[d][0] != 0)
                            {
                                int64_t size = 1;
                                for (auto& [n, v] : fixedDims) if (n == names[d]) size = v;
                                if (auto* st = Ort::GetApi().AddFreeDimensionOverrideByName (so, names[d], size)) Ort::GetApi().ReleaseStatus (st);
                            }
                    }
                }
                catch (...) {}
               #if __APPLE__
                if (useNeuralEngine)
                {
                    // MLProgram runs on the Neural Engine and the GPU; static shapes let CoreML compile once
                    uint32_t flags = COREML_FLAG_CREATE_MLPROGRAM | COREML_FLAG_ONLY_ALLOW_STATIC_INPUT_SHAPES;
                    if (auto* st = OrtSessionOptionsAppendExecutionProvider_CoreML (so, flags))
                        Ort::GetApi().ReleaseStatus (st);
                    else
                        device = "Neural Engine";
                }
               #else
                (void) useNeuralEngine;
               #endif
                session = std::make_unique<Ort::Session> (env(), path.c_str(), so);
                Ort::AllocatorWithDefaultOptions al;
                for (size_t i = 0; i < session->GetInputCount(); ++i)
                {
                    inNames.push_back (session->GetInputNameAllocated (i, al).get());
                    inShapes.push_back (session->GetInputTypeInfo (i).GetTensorTypeAndShapeInfo().GetShape());
                }
                for (size_t i = 0; i < session->GetOutputCount(); ++i)
                    outNames.push_back (session->GetOutputNameAllocated (i, al).get());
                return true;
            }
            catch (const std::exception& e) { error = e.what(); session.reset(); return false; }
        }

        bool ok() const { return session != nullptr; }

        // one input, one output (float)
        bool run (std::vector<float>& in, const std::vector<int64_t>& shape, std::vector<float>& out)
        {
            try
            {
                auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
                auto t = Ort::Value::CreateTensor<float> (mem, in.data(), in.size(), shape.data(), shape.size());
                const char* inN[] = { inNames[0].c_str() };
                const char* outN[] = { outNames[0].c_str() };
                auto r = session->Run (Ort::RunOptions { nullptr }, inN, &t, 1, outN, 1);
                auto n = r[0].GetTensorTypeAndShapeInfo().GetElementCount();
                auto* p = r[0].GetTensorData<float>();
                out.assign (p, p + n);
                return true;
            }
            catch (const std::exception& e) { error = e.what(); return false; }
        }
    };

    //==========================================================================
    // RMVPE (the RVC project's vocal pitch model, MIT): 16 kHz mono in, the voice's pitch per 10 ms out - robust under
    // reverb, doubles and a backing. The model file (rmvpe.onnx) takes a 128-band log-mel spectrogram; the front end is
    // written here from its published parameters: n_fft = window = 1024, hop 160, centred (reflected edges), Hann,
    // mel 30..8000 Hz on the HTK scale with area-normalised (Slaney) bands, log of the magnitude with a 1e-5 floor.
    // Decoded as published: the strongest of 360 bins (20 c apart from 1997.38 c above 10 Hz), the weighted mean of
    // it and 4 neighbours each side, unvoiced under 0.03.
    struct Rmvpe
    {
        static constexpr int sr = 16000, hop = 160, nFft = 1024, nMel = 128, bins = 360;
        static constexpr int frames = 3264, context = 128;      // one run: 32.6 s (a multiple of 32), 1.3 s overlap each side
        Model model;
        std::vector<float> melW;                                 // nMel x (nFft / 2 + 1)

        bool load (const std::string& path, bool useNeuralEngine = true)
        {
            if (! model.load (path, useNeuralEngine, { { "time", frames } })) return false;
            const int nb = nFft / 2 + 1;
            melW.assign ((size_t) nMel * nb, 0.0f);
            auto toMel = [] (double hz) { return 2595.0 * std::log10 (1.0 + hz / 700.0); };
            auto toHz = [] (double m) { return 700.0 * (std::pow (10.0, m / 2595.0) - 1.0); };
            const double m0 = toMel (30.0), m1 = toMel (8000.0);
            std::vector<double> pts (nMel + 2);
            for (int i = 0; i < nMel + 2; ++i) pts[(size_t) i] = toHz (m0 + (m1 - m0) * i / (nMel + 1));
            for (int m = 0; m < nMel; ++m)
            {
                const double lo = pts[(size_t) m], c = pts[(size_t) m + 1], hi = pts[(size_t) m + 2], norm = 2.0 / (hi - lo);
                for (int b = 0; b < nb; ++b)
                {
                    const double f = (double) b * sr / nFft;
                    const double w = std::max (0.0, std::min ((f - lo) / (c - lo), (hi - f) / (hi - c)));
                    melW[(size_t) m * nb + (size_t) b] = (float) (w * norm);
                }
            }
            return true;
        }

        // x: mono at 16 kHz. hz: one value per 10 ms (0 = unvoiced), confidence 0..1
        bool pitch (const std::vector<float>& x, std::vector<float>& hz, std::vector<float>& conf, std::function<bool (float)> progress = {})
        {
            if (! model.ok() || x.empty()) return false;
            const int n = (int) (x.size() / hop) + 1, nb = nFft / 2 + 1;
            const float silence = std::log (1e-5f);
            std::vector<float> mel ((size_t) n * nMel, silence);       // [frame][band]
            {
                std::vector<float> win ((size_t) nFft), buf ((size_t) nFft);
                std::vector<std::complex<float>> spec ((size_t) nb);
                for (int i = 0; i < nFft; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (6.283185307179586f * (float) i / (float) nFft);
                const long N = (long) x.size();
                auto at = [&] (long i) { if (N == 1) return x[0]; while (i < 0 || i >= N) i = i < 0 ? -i : 2 * (N - 1) - i; return x[(size_t) i]; };
                std::vector<float> mag ((size_t) nb);
                for (int f = 0; f < n; ++f)
                {
                    const long start = (long) f * hop - nFft / 2;
                    for (int i = 0; i < nFft; ++i) buf[(size_t) i] = at (start + i) * win[(size_t) i];
                    pocketfft::r2c<float> ({ (size_t) nFft }, { sizeof (float) }, { sizeof (std::complex<float>) }, 0, true, buf.data(), spec.data(), 1.0f);
                    for (int b = 0; b < nb; ++b) mag[(size_t) b] = std::abs (spec[(size_t) b]);
                    for (int m = 0; m < nMel; ++m)
                    {
                        const float* w = melW.data() + (size_t) m * nb;
                        float sum = 0; for (int b = 0; b < nb; ++b) sum += w[b] * mag[(size_t) b];
                        mel[(size_t) f * nMel + (size_t) m] = std::log (std::max (sum, 1e-5f));
                    }
                }
            }
            hz.assign ((size_t) n, 0.0f); conf.assign ((size_t) n, 0.0f);
            const int core = frames - 2 * context;
            std::vector<float> in ((size_t) nMel * frames), out;
            for (int s0 = 0; s0 < n; s0 += core)
            {
                const int a = s0 - context;
                for (int m = 0; m < nMel; ++m)
                    for (int t = 0; t < frames; ++t)
                    {
                        const int f = a + t;
                        in[(size_t) m * frames + (size_t) t] = (f >= 0 && f < n) ? mel[(size_t) f * nMel + (size_t) m] : silence;
                    }
                if (! model.run (in, { 1, nMel, frames }, out) || out.size() < (size_t) frames * bins) return false;
                for (int t = context; t < context + core && a + t < n; ++t)
                {
                    const float* sal = out.data() + (size_t) t * bins;
                    const int c = (int) (std::max_element (sal, sal + bins) - sal);
                    double ws = 0, cs = 0;
                    for (int k = std::max (0, c - 4); k <= std::min (bins - 1, c + 4); ++k) { ws += sal[k]; cs += sal[k] * (20.0 * k + 1997.3794084376191); }
                    const float top = sal[c];
                    conf[(size_t) (a + t)] = top;
                    if (top > 0.03f && ws > 0) hz[(size_t) (a + t)] = (float) (10.0 * std::pow (2.0, (cs / ws) / 1200.0));
                }
                if (progress && ! progress ((float) std::min (n, s0 + core) / (float) n)) return false;
            }
            return true;
        }
    };

    //==========================================================================
    // ContentVec (the RVC project's content model, hubert_base.pt; MIT): what is sung, per 20 ms, 768 values (layer 9).
    // The ONNX files are written by maxdsp/tools/vocalmatch/neural/cv_onnx.py from the checkpoint (checked against the
    // numpy reference: cosine 1.000000). Two models: `stats` (the first conv's output summed, to normalise with the
    // whole take's statistics, as the model does over a clip) and `features` (fixed runs of 1800 frames: 1500 used,
    // 150 of context each side; padding past the audio is masked out, so a run equals the unpadded model).
    struct ContentVec
    {
        static constexpr int sr = 16000, hop = 320, dim = 768;
        static constexpr int frames = 1800, core = 1500, context = 150;
        static constexpr int64_t runSamples = (int64_t) (frames - 1) * hop + 400;
        static constexpr int64_t statsSamples = 160000;           // 10 s per stats run (a multiple of 5)
        Model feat, stats;

        bool load (const std::string& featPath, const std::string& statsPath, bool useNeuralEngine = true)
        {
            return feat.load (featPath, useNeuralEngine, { { "N", runSamples }, { "T", frames } })
                && stats.load (statsPath, false, { { "N", statsSamples } });
        }

        // x: mono at 16 kHz -> out: rows x 768 (row r at r * 20 ms)
        bool features (const std::vector<float>& x, std::vector<float>& out, int& rows, std::function<bool (float)> progress = {})
        {
            rows = 0; out.clear();
            if (! feat.ok() || ! stats.ok() || x.size() < 400) return false;
            const int64_t N = (int64_t) x.size();
            const int T = (int) ((N - 400) / hop + 1);
            try
            {
                auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
                // 1. the first conv's statistics over the whole take (kernel 10, stride 5: runs step L - 5 samples)
                std::vector<double> s1 (512, 0.0), s2 (512, 0.0);
                std::vector<float> buf ((size_t) statsSamples);
                const int64_t step = statsSamples - 5;
                for (int64_t a = 0; a < N - 5; a += step)
                {
                    std::fill (buf.begin(), buf.end(), 0.0f);
                    std::copy (x.begin() + a, x.begin() + std::min (N, a + statsSamples), buf.begin());
                    const int64_t shp[] = { 1, 1, statsSamples };
                    auto t = Ort::Value::CreateTensor<float> (mem, buf.data(), buf.size(), shp, 3);
                    const char* inN[] = { stats.inNames[0].c_str() };
                    const char* outN[] = { stats.outNames[0].c_str(), stats.outNames[1].c_str() };
                    auto r = stats.session->Run (Ort::RunOptions { nullptr }, inN, &t, 1, outN, 2);
                    const float* a1 = r[0].GetTensorData<float>(); const float* a2 = r[1].GetTensorData<float>();
                    for (int c = 0; c < 512; ++c) { s1[(size_t) c] += a1[c]; s2[(size_t) c] += a2[c]; }
                    if (progress && ! progress (0.1f * (float) std::min (N, a + step) / (float) N)) return false;
                }
                const double n0 = (double) ((N - 10) / 5 + 1);
                std::vector<float> mean (512), var (512);
                for (int c = 0; c < 512; ++c)
                {
                    const double m = s1[(size_t) c] / n0;
                    mean[(size_t) c] = (float) m; var[(size_t) c] = (float) std::max (0.0, s2[(size_t) c] / n0 - m * m);
                }
                // 2. the features, in runs
                out.assign ((size_t) T * dim, 0.0f);
                std::vector<float> audio ((size_t) runSamples), mask ((size_t) frames);
                for (int s0 = 0; s0 < T; s0 += core)
                {
                    int a = std::max (0, s0 - context);
                    if (T >= frames) a = std::min (a, T - frames);              // the last run ends at the take's end
                    std::fill (audio.begin(), audio.end(), 0.0f);
                    const int64_t from = (int64_t) a * hop;
                    std::copy (x.begin() + from, x.begin() + std::min (N, from + runSamples), audio.begin());
                    for (int f = 0; f < frames; ++f) mask[(size_t) f] = a + f < T ? 1.0f : 0.0f;
                    const int64_t sa[] = { 1, 1, runSamples }, sm[] = { 1, 512, 1 }, sk[] = { 1, frames, 1 };
                    std::array<Ort::Value, 4> ins { Ort::Value::CreateTensor<float> (mem, audio.data(), audio.size(), sa, 3),
                                                    Ort::Value::CreateTensor<float> (mem, mean.data(), mean.size(), sm, 3),
                                                    Ort::Value::CreateTensor<float> (mem, var.data(), var.size(), sm, 3),
                                                    Ort::Value::CreateTensor<float> (mem, mask.data(), mask.size(), sk, 3) };
                    // by name: audio, norm_mean, norm_var, frame_mask
                    std::array<const char*, 4> inN { "audio", "norm_mean", "norm_var", "frame_mask" };
                    const char* outN[] = { feat.outNames[0].c_str() };
                    auto r = feat.session->Run (Ort::RunOptions { nullptr }, inN.data(), ins.data(), 4, outN, 1);
                    const float* p = r[0].GetTensorData<float>();
                    const int use = std::min (core, T - s0);
                    std::copy (p + (size_t) (s0 - a) * dim, p + (size_t) (s0 - a + use) * dim, out.begin() + (size_t) s0 * dim);
                    if (progress && ! progress (0.1f + 0.9f * (float) (s0 + use) / (float) T)) return false;
                }
            }
            catch (const std::exception& e) { feat.error = e.what(); out.clear(); return false; }
            rows = T;
            return true;
        }
    };

    //==========================================================================
    // Audio -> notes with Spotify's Basic Pitch (Apache 2.0): polyphonic, 22.05 kHz mono in, per frame (86/s)
    // note / onset activations for 88 keys out; the notes are decoded like basic_pitch/note_creation.py.
    struct BasicPitch
    {
        Model model;
        struct Note { double start, len; int pitch; float amp; };
        static constexpr int sr = 22050, hop = 256, nSamples = sr * 2 - hop, nFrames = 172, overlap = 30;

        bool load (const std::string& path, bool neuralEngine = true) { return model.load (path, neuralEngine); }

        // x: mono at 22050 Hz
        bool notes (const std::vector<float>& x, std::vector<Note>& out, std::function<bool (float)> progress = {},
                    float onsetThresh = 0.5f, float frameThresh = 0.3f, int minLen = 11, bool dropOctaveGhosts = true)
        {
            out.clear();
            const int olapLen = overlap * hop, hopSize = nSamples - olapLen, half = overlap / 2;
            std::vector<float> a ((size_t) olapLen / 2, 0.0f);
            a.insert (a.end(), x.begin(), x.end());
            std::vector<float> frames, onsets;   // [time][88]
            std::vector<float> win ((size_t) nSamples);
            const std::vector<int64_t> shape { 1, nSamples, 1 };
            const char* outN[] = { "StatefulPartitionedCall:1", "StatefulPartitionedCall:2" };   // note, onset
            const size_t steps = (a.size() + (size_t) hopSize - 1) / (size_t) hopSize;
            try
            {
                auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
                const char* inN[] = { model.inNames[0].c_str() };
                for (size_t k = 0; k < steps; ++k)
                {
                    const size_t i0 = k * (size_t) hopSize;
                    for (int i = 0; i < nSamples; ++i) win[(size_t) i] = i0 + (size_t) i < a.size() ? a[i0 + (size_t) i] : 0.0f;
                    auto t = Ort::Value::CreateTensor<float> (mem, win.data(), win.size(), shape.data(), shape.size());
                    auto r = model.session->Run (Ort::RunOptions { nullptr }, inN, &t, 1, outN, 2);
                    auto* nt = r[0].GetTensorData<float>(); auto* on = r[1].GetTensorData<float>();
                    const int nf = (int) r[0].GetTensorTypeAndShapeInfo().GetShape()[1];
                    for (int f = half; f < nf - half; ++f)
                    {
                        frames.insert (frames.end(), nt + f * 88, nt + f * 88 + 88);
                        onsets.insert (onsets.end(), on + f * 88, on + f * 88 + 88);
                    }
                    if (progress && ! progress ((float) (k + 1) / (float) steps)) return false;
                }
            }
            catch (const std::exception& e) { model.error = e.what(); return false; }

            // trim to the audio's length
            const double perWindow = nFrames - overlap;
            const size_t expected = (size_t) ((double) x.size() / hopSize * perWindow);
            const size_t T = std::min (expected, frames.size() / 88);
            frames.resize (T * 88); onsets.resize (T * 88);
            auto F = [&] (size_t t, int p) -> float& { return frames[t * 88 + (size_t) p]; };

            // inferred onsets: rises in the frame activations
            {
                std::vector<float> diff (T * 88, 0.0f);
                float maxOn = 0, maxD = 0;
                for (auto v : onsets) maxOn = std::max (maxOn, v);
                for (size_t t = 2; t < T; ++t)
                    for (int p = 0; p < 88; ++p)
                    {
                        auto d = std::min (F (t, p) - F (t - 1, p), F (t, p) - F (t - 2, p));
                        diff[t * 88 + (size_t) p] = std::max (0.0f, d);
                        maxD = std::max (maxD, diff[t * 88 + (size_t) p]);
                    }
                if (maxD > 0) for (size_t i = 0; i < diff.size(); ++i) onsets[i] = std::max (onsets[i], maxOn * diff[i] / maxD);
            }

            // onset peaks over time, latest first
            struct Peak { size_t t; int p; };
            std::vector<Peak> peaks;
            for (size_t t = 1; t + 1 < T; ++t)
                for (int p = 0; p < 88; ++p)
                {
                    auto v = onsets[t * 88 + (size_t) p];
                    if (v >= onsetThresh && v > onsets[(t - 1) * 88 + (size_t) p] && v > onsets[(t + 1) * 88 + (size_t) p]) peaks.push_back ({ t, p });
                }
            std::vector<float> energy = frames;
            auto E = [&] (size_t t, int p) -> float& { return energy[t * 88 + (size_t) p]; };
            const int tol = 11;
            struct Ev { size_t s, e; int p; };
            std::vector<Ev> evs;
            for (auto it = peaks.rbegin(); it != peaks.rend(); ++it)
            {
                const size_t s = it->t; const int p = it->p;
                if (s >= T - 1) continue;
                size_t i = s + 1; int k = 0;
                while (i < T - 1 && k < tol) { if (E (i, p) < frameThresh) ++k; else k = 0; ++i; }
                i -= (size_t) k;
                if ((int) (i - s) <= minLen) continue;
                for (size_t t = s; t < i; ++t) { E (t, p) = 0; if (p < 87) E (t, p + 1) = 0; if (p > 0) E (t, p - 1) = 0; }
                evs.push_back ({ s, i, p });
            }
            // the "melodia trick": notes without a clear onset, grown from the strongest remaining energy
            // energy only ever drops to 0, so the strongest remaining cell is the next one in a sorted list still non-zero
            std::vector<size_t> cand;
            for (size_t i = 0; i < energy.size(); ++i) if (energy[i] > frameThresh) cand.push_back (i);
            std::sort (cand.begin(), cand.end(), [&] (size_t x, size_t y) { return energy[x] > energy[y] || (energy[x] == energy[y] && x < y); });
            for (auto best : cand)
            {
                if (energy[best] <= frameThresh) continue;
                const size_t mid = best / 88; const int p = (int) (best % 88);
                E (mid, p) = 0;
                auto clear = [&] (size_t t) { E (t, p) = 0; if (p < 87) E (t, p + 1) = 0; if (p > 0) E (t, p - 1) = 0; };
                long i = (long) mid + 1; int k = 0;
                while (i < (long) T - 1 && k < tol) { if (E ((size_t) i, p) < frameThresh) ++k; else k = 0; clear ((size_t) i); ++i; }
                const long iEnd = i - 1 - k;
                i = (long) mid - 1; k = 0;
                while (i > 0 && k < tol) { if (E ((size_t) i, p) < frameThresh) ++k; else k = 0; clear ((size_t) i); --i; }
                const long iStart = i + 1 + k;
                if (iEnd - iStart <= minLen) continue;
                evs.push_back ({ (size_t) iStart, (size_t) iEnd, p });
            }
            // (2026-11-09) a held note "struck again" by a new note an octave (or a twelfth, two octaves) above it is not a
            // new note: an onset at p while p was already sounding just before, with a louder note starting at p+12 / p+19
            // / p+24 within 3 frames, is dropped (measured: most of the extra notes in a chord + melody test were these)
            if (dropOctaveGhosts)
            {
                auto ampOf = [&] (const Ev& e) { float s = 0; for (size_t t = e.s; t < std::min (e.e, e.s + 6); ++t) s += frames[t * 88 + (size_t) e.p]; return s; };
                std::vector<bool> drop (evs.size(), false);
                for (size_t i = 0; i < evs.size(); ++i)
                {
                    const auto& g = evs[i];
                    if (g.s < 3 || frames[(g.s - 2) * 88 + (size_t) g.p] < frameThresh) continue;     // it was not sounding before
                    for (size_t j = 0; j < evs.size() && ! drop[i]; ++j)
                    {
                        const auto& h = evs[j];
                        const int d = h.p - g.p;
                        if (j != i && (d == 12 || d == 19 || d == 24) && (h.s > g.s ? h.s - g.s : g.s - h.s) <= 3 && ampOf (h) >= ampOf (g)) drop[i] = true;
                    }
                }
                std::vector<Ev> kept;
                for (size_t i = 0; i < evs.size(); ++i) if (! drop[i]) kept.push_back (evs[i]);
                evs.swap (kept);
            }
            // frame -> seconds (basic_pitch model_frames_to_time)
            const double offset = (double) hop / sr * (nFrames - (double) nSamples / hop) + 0.0018;
            auto timeOf = [&] (size_t f) { return (double) f * hop / sr - offset * std::floor ((double) f / nFrames); };
            for (auto& e : evs)
            {
                float amp = 0;
                for (size_t t = e.s; t < e.e; ++t) amp += frames[t * 88 + (size_t) e.p];
                amp /= (float) std::max<size_t> (1, e.e - e.s);
                auto t0 = timeOf (e.s), t1 = timeOf (e.e);
                out.push_back ({ t0, std::max (0.01, t1 - t0), e.p + 21, amp });
            }
            std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.start < b.start || (a.start == b.start && a.pitch < b.pitch); });
            return true;
        }
    };

    //==========================================================================
    // Stem split with an MDX-Net model (UVR): stereo 44.1 kHz in, the model's stem out (vocals or instrumental);
    // the other stem is the mix minus it. Spectrogram in / spectrogram out, 4 channels (L re, L im, R re, R im).
    struct MdxSplitter
    {
        Model model;
        int nFft = 7680, hop = 1024, dimF = 3072, dimT = 256;
        float compensate = 1.009f;
        bool primaryIsVocals = true;

        bool load (const std::string& path, int fft, float comp, bool vocals, bool neuralEngine = true)
        {
            nFft = fft; compensate = comp; primaryIsVocals = vocals;
            if (! model.load (path, neuralEngine)) return false;
            auto& s = model.inShapes[0];                     // [batch, 4, dim_f, dim_t]
            if (s.size() == 4) { if (s[2] > 0) dimF = (int) s[2]; if (s[3] > 0) dimT = (int) s[3]; }
            return true;
        }

        // L, R: the mix (44.1 kHz). Fills vocals and instrumental (same length). progress 0..1; cancel -> false.
        bool split (const std::vector<float>& L, const std::vector<float>& R,
                    std::vector<float>& vocL, std::vector<float>& vocR, std::vector<float>& insL, std::vector<float>& insR,
                    std::function<bool (float)> progress = {})
        {
            const size_t n = L.size();
            const int chunk = hop * (dimT - 1), trim = nFft / 2, gen = chunk - 2 * trim;
            const size_t pad = (size_t) gen - n % (size_t) gen;
            const size_t total = (size_t) trim + n + pad + (size_t) trim;
            std::vector<float> pl (total, 0.0f), pr (total, 0.0f);
            std::copy (L.begin(), L.end(), pl.begin() + trim);
            std::copy (R.begin(), R.end(), pr.begin() + trim);

            const int bins = nFft / 2 + 1;
            std::vector<float> win ((size_t) nFft);
            for (int i = 0; i < nFft; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * (float) i / (float) nFft);   // periodic Hann

            std::vector<float> outL (n + pad, 0.0f), outR (n + pad, 0.0f);
            std::vector<float> spec ((size_t) 4 * dimF * dimT), res;
            std::vector<std::complex<float>> cbuf ((size_t) bins);
            std::vector<float> frame ((size_t) nFft);
            const pocketfft::shape_t shp { (size_t) nFft };
            const pocketfft::stride_t sr { sizeof (float) }, sc { sizeof (std::complex<float>) };

            // window sum for the inverse (center=True, the same window twice)
            std::vector<float> wsum ((size_t) chunk + nFft, 0.0f);
            for (int t = 0; t < dimT; ++t) for (int i = 0; i < nFft; ++i) wsum[(size_t) (t * hop + i)] += win[(size_t) i] * win[(size_t) i];

            const size_t steps = (n + pad) / (size_t) gen;
            for (size_t k = 0; k < steps; ++k)
            {
                const size_t off = k * (size_t) gen;
                // STFT, center=True: reflect-pad nFft/2 on both sides of the chunk
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* x = (ch == 0 ? pl : pr).data() + off;
                    auto at = [&] (int i) { if (i < 0) i = -i; if (i >= chunk) i = 2 * (chunk - 1) - i; return x[i]; };
                    for (int t = 0; t < dimT; ++t)
                    {
                        const int s0 = t * hop - nFft / 2;
                        for (int i = 0; i < nFft; ++i) frame[(size_t) i] = at (s0 + i) * win[(size_t) i];
                        pocketfft::r2c (shp, sr, sc, 0, pocketfft::FORWARD, frame.data(), cbuf.data(), 1.0f);
                        for (int f = 0; f < dimF; ++f)
                        {
                            spec[(((size_t) (ch * 2 + 0) * dimF) + f) * dimT + t] = cbuf[(size_t) f].real();
                            spec[(((size_t) (ch * 2 + 1) * dimF) + f) * dimT + t] = cbuf[(size_t) f].imag();
                        }
                    }
                }
                if (! model.run (spec, { 1, 4, dimF, dimT }, res) || res.size() != spec.size()) return false;

                // ISTFT, center=True, overlap-add, divided by the window sum
                for (int ch = 0; ch < 2; ++ch)
                {
                    std::vector<float> y ((size_t) chunk + nFft, 0.0f);
                    for (int t = 0; t < dimT; ++t)
                    {
                        for (int f = 0; f < bins; ++f)
                            cbuf[(size_t) f] = f < dimF ? std::complex<float> (res[(((size_t) (ch * 2) * dimF) + f) * dimT + t],
                                                                               res[(((size_t) (ch * 2 + 1) * dimF) + f) * dimT + t])
                                                        : std::complex<float> {};
                        pocketfft::c2r (shp, sc, sr, 0, pocketfft::BACKWARD, cbuf.data(), frame.data(), 1.0f / (float) nFft);
                        for (int i = 0; i < nFft; ++i) y[(size_t) (t * hop + i)] += frame[(size_t) i] * win[(size_t) i];
                    }
                    auto& o = ch == 0 ? outL : outR;
                    // y index j corresponds to chunk sample j - nFft/2; keep chunk samples trim .. chunk-trim
                    for (int j = trim; j < chunk - trim; ++j)
                    {
                        const size_t yi = (size_t) (j + nFft / 2);
                        const float w = wsum[yi];
                        o[off + (size_t) (j - trim)] = w > 1.0e-8f ? y[yi] / w : 0.0f;
                    }
                }
                if (progress && ! progress ((float) (k + 1) / (float) steps)) return false;
            }

            auto& pL = primaryIsVocals ? vocL : insL; auto& pR = primaryIsVocals ? vocR : insR;
            auto& sL = primaryIsVocals ? insL : vocL; auto& sR = primaryIsVocals ? insR : vocR;
            pL.assign (n, 0); pR.assign (n, 0); sL.assign (n, 0); sR.assign (n, 0);
            for (size_t i = 0; i < n; ++i)
            {
                pL[i] = outL[i] * compensate; pR[i] = outR[i] * compensate;
                sL[i] = L[i] - pL[i];         sR[i] = R[i] - pR[i];
            }
            return true;
        }
    };

    //==========================================================================
    // Stem split with HT-Demucs (Meta, MIT; ONNX export by hi-ogawa/demucs-onnx): stereo 44.1 kHz waveform in,
    // 4 stems out (drums, bass, other, vocals), 7.8 s at a time. Done like demucs.apply_model: the whole song is
    // normalised (mean / std of its mono mix), cut into segments that overlap by a quarter, every segment's output
    // weighted by a triangle and added up, divided by the summed weights. A short last segment borrows audio from
    // before it (centred padding) and only its own part is kept.
    struct DemucsSplitter
    {
        Model model;
        static constexpr int segment = 343980;           // the model's fixed input length (7.8 s)
        static constexpr int numStems = 4;
        static const char* stemName (int k) { static const char* n[] = { "Drums", "Bass", "Other", "Vocals" }; return n[k]; }

        bool load (const std::string& path, bool neuralEngine = true)
        {
            if (! model.load (path, neuralEngine)) return false;
            auto& s = model.inShapes[0];
            if (s.size() != 3 || s[2] != segment) { model.error = "unexpected model input"; model.session.reset(); return false; }
            return true;
        }

        // one segment (2 x segment, planar L then R) -> 4 x 2 x segment
        bool runSegment (std::vector<float>& in, std::vector<float>& out)
        {
            return model.run (in, { 1, 2, segment }, out) && out.size() == (size_t) numStems * 2 * segment;
        }

        // L, R: the mix. wanted[k]: which stems to fill (all are computed; the others are left empty).
        // out[k * 2 + ch]. progress 0..1; returning false cancels.
        bool separate (const std::vector<float>& L, const std::vector<float>& R, const bool wanted[numStems],
                       std::vector<float> out[numStems * 2], std::function<bool (float)> progress = {})
        {
            const size_t n = std::min (L.size(), R.size());
            if (n == 0) return false;
            // normalise like demucs/separate.py: by the mono mix's mean and std
            double sum = 0, sq = 0;
            for (size_t i = 0; i < n; ++i) { const double m = 0.5 * ((double) L[i] + (double) R[i]); sum += m; sq += m * m; }
            const double mean = sum / (double) n;
            const double var = n > 1 ? (sq - (double) n * mean * mean) / (double) (n - 1) : 0.0;
            const float mu = (float) mean, sd = (float) std::sqrt (std::max (var, 1.0e-12)) + 1.0e-8f;

            const int stride = (int) (0.75 * segment);
            const int half = segment / 2;
            std::vector<float> weight ((size_t) segment);
            for (int i = 0; i < segment; ++i) weight[(size_t) i] = (float) (i < half ? i + 1 : segment - i) / (float) half;

            std::vector<float> acc[numStems * 2];
            for (int k = 0; k < numStems; ++k) if (wanted[k]) { acc[k * 2].assign (n, 0.0f); acc[k * 2 + 1].assign (n, 0.0f); }
            std::vector<float> wsum (n, 0.0f), in ((size_t) 2 * segment), res;

            const size_t steps = (n + (size_t) stride - 1) / (size_t) stride;
            for (size_t s = 0; s < steps; ++s)
            {
                const int64_t off = (int64_t) (s * (size_t) stride);
                const int64_t len = std::min<int64_t> (segment, (int64_t) n - off);
                const int64_t start = off - (segment - len) / 2;            // centred padding (TensorChunk.padded)
                for (int64_t i = 0; i < segment; ++i)
                {
                    const int64_t j = start + i;
                    const bool inside = j >= 0 && j < (int64_t) n;
                    in[(size_t) i]           = inside ? (L[(size_t) j] - mu) / sd : 0.0f;
                    in[(size_t) (segment + i)] = inside ? (R[(size_t) j] - mu) / sd : 0.0f;
                }
                if (! runSegment (in, res)) return false;
                const int64_t trim = off - start;                           // centre_trim back to this chunk
                for (int k = 0; k < numStems; ++k)
                {
                    if (! wanted[k]) continue;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* o = res.data() + ((size_t) k * 2 + (size_t) ch) * segment + trim;
                        float* a = acc[k * 2 + ch].data() + off;
                        for (int64_t i = 0; i < len; ++i) a[i] += weight[(size_t) i] * o[i];
                    }
                }
                for (int64_t i = 0; i < len; ++i) wsum[(size_t) (off + i)] += weight[(size_t) i];
                if (progress && ! progress ((float) (s + 1) / (float) steps)) return false;
            }
            for (int k = 0; k < numStems * 2; ++k)
            {
                if (! wanted[k / 2]) { out[k].clear(); continue; }
                auto& a = acc[k];
                for (size_t i = 0; i < n; ++i) a[i] = a[i] / std::max (wsum[i], 1.0e-8f) * sd + mu;
                out[k] = std::move (a);
            }
            return true;
        }
    };
}
