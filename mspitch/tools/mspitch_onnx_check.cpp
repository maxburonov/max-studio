// MaxF0 through ONNX Runtime vs our C++ forward pass: same weights, same answers? (and how fast each is)
//   mspitch_onnx_check <model.json> <out.onnx>
#include "mspitch/ml/HarmonicNet.h"
#include "mspitch/core/Synth.h"
#include <onnxruntime_cxx_api.h>
#include <chrono>
#include <cmath>
#include <cstdio>

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: mspitch_onnx_check <model.json> <out.onnx>\n"); return 1; }
    mspitch::HarmonicNet net; std::string err;
    if (! net.load (argv[1], &err)) { std::printf ("%s\n", err.c_str()); return 1; }
    if (! net.exportOnnx (argv[2])) { std::printf ("could not write %s\n", argv[2]); return 1; }
    Ort::Env env (ORT_LOGGING_LEVEL_WARNING, "mspitch");
    Ort::SessionOptions so; so.SetIntraOpNumThreads (1);
    Ort::Session session (env, argv[2], so);
    // the features of every candidate of real frames (a synthetic phrase)
    auto sig = mspitch::synthesize (mspitch::TestScores::phrases (77));
    const auto L = mspitch::logSpectrum (sig);
    const int C = net.candidates();
    double maxDiff = 0, tCpp = 0, tOrt = 0; long frames = 0;
    std::vector<float> x ((size_t) C * mspitch::HarmonicNet::inputs), mine ((size_t) C);
    auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
    const char* inN[] = { "x" }; const char* outN[] = { "y" };
    for (int f = 0; f < L.frames; f += 5)
    {
        for (int b = 0; b < C; ++b) net.features (L.frame (f), net.candLo + b, x.data() + (size_t) b * mspitch::HarmonicNet::inputs);
        auto a = std::chrono::steady_clock::now();
        net.logits (L.frame (f), mine.data());
        auto b2 = std::chrono::steady_clock::now();
        const int64_t shape[] = { C, mspitch::HarmonicNet::inputs };
        auto t = Ort::Value::CreateTensor<float> (mem, x.data(), x.size(), shape, 2);
        auto r = session.Run (Ort::RunOptions { nullptr }, inN, &t, 1, outN, 1);
        auto c = std::chrono::steady_clock::now();
        const float* y = r[0].GetTensorData<float>();
        for (int i = 0; i < C; ++i) maxDiff = std::max (maxDiff, (double) std::abs (y[i] - mine[(size_t) i]));
        tCpp += std::chrono::duration<double> (b2 - a).count(); tOrt += std::chrono::duration<double> (c - b2).count(); ++frames;
    }
    std::printf ("ONNX check: %ld frames x %d candidates, largest difference ONNX Runtime vs C++ = %.3g; per frame C++ %.3f ms, ONNX Runtime (CPU) %.3f ms\n",
                 frames, C, maxDiff, 1000 * tCpp / frames, 1000 * tOrt / frames);
    return maxDiff < 1e-4 ? 0 : 2;
}
