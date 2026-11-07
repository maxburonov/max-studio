#include <catch_amalgamated.hpp>
#include "mspitch/ml/HarmonicNet.h"
#include "mspitch/core/Synth.h"
#include "mspitch/core/Units.h"
#include <cmath>
#include <cstdio>
#include <random>
using Catch::Approx;

TEST_CASE ("MaxF0: the log spectrum of a harmonic voice peaks at its harmonics", "[ml]")
{
    mspitch::SynthScore s; s.name = "one"; mspitch::SynthNote n; n.start = 0.05; n.duration = 0.5; n.cents = 5700; s.notes.push_back (n);   // A3, 220 Hz
    auto sig = mspitch::synthesize (s);
    auto L = mspitch::logSpectrum (sig);
    const float* f = L.frame ((int) (0.3 / L.hopSeconds));
    const int b220 = (int) std::lround (mspitch::LogSpectrum::centsToBin (5700.0));
    // at the fundamental and at 2 x: near the top; half-way between (x 1.5 is a harmonic too: check 1.25 x)
    CHECK (f[b220] > -0.25f);
    CHECK (f[b220 + 60] > -0.25f);
    CHECK (f[b220 + (int) std::lround (60 * std::log2 (1.25))] < f[b220] - 0.2f);
}

TEST_CASE ("MaxF0: training lowers the loss; save / load keeps the answers", "[ml]")
{
    std::vector<mspitch::TrainFrame> data;
    for (uint32_t seed = 1; seed <= 3; ++seed)
    {
        mspitch::GroundTruth g;
        auto sig = mspitch::synthesize (mspitch::TestScores::phrases (seed), &g);
        auto L = mspitch::logSpectrum (sig, g.hopSeconds);
        for (int f = 0; f < std::min (L.frames, (int) g.cents.size()); f += 3)
            if (g.voiced[(size_t) f]) { mspitch::TrainFrame t; t.cents = g.cents[(size_t) f]; t.spectrum.assign (L.frame (f), L.frame (f) + mspitch::LogSpectrum::bins); data.push_back (t); }
    }
    REQUIRE (data.size() > 500);
    mspitch::HarmonicNet net; net.init (11);
    mspitch::HarmonicNetTrainer tr (net, 5);
    std::mt19937 rng (1);
    std::uniform_int_distribution<size_t> pick (0, data.size() - 1);
    auto batch = [&] { std::vector<const mspitch::TrainFrame*> b; for (int i = 0; i < 32; ++i) b.push_back (&data[pick (rng)]); return b; };
    double first = 0, last = 0;
    for (int i = 0; i < 10; ++i) first += tr.step (batch());
    for (int i = 0; i < 150; ++i) tr.step (batch());
    for (int i = 0; i < 10; ++i) last += tr.step (batch());
    UNSCOPED_INFO ("loss " << first / 10 << " -> " << last / 10);
    CHECK (last < first * 0.8);
    const std::string path = "/tmp/mspitch_test_model.json";
    REQUIRE (net.save (path));
    mspitch::HarmonicNet back;
    REQUIRE (back.load (path));
    std::vector<float> a ((size_t) net.candidates()), b ((size_t) net.candidates());
    net.logits (data[7].spectrum.data(), a.data());
    back.logits (data[7].spectrum.data(), b.data());
    for (size_t i = 0; i < a.size(); ++i) CHECK (a[i] == Approx (b[i]).margin (1e-6));
    // and as ONNX: a file that starts like a protobuf model (ONNX Runtime itself: tools/mspitch_onnx_check)
    REQUIRE (net.exportOnnx ("/tmp/mspitch_test_model.onnx"));
    std::remove (path.c_str()); std::remove ("/tmp/mspitch_test_model.onnx");
}

TEST_CASE ("MaxF0: the built-in model on clean and noisy voices", "[ml]")
{
    mspitch::HarmonicNet net;
    REQUIRE (net.loadBuiltIn());
    UNSCOPED_INFO ("built in: " << net.version << " - " << net.trainedOn);
    for (double snr : { 60.0, 5.0 })
    {
        auto s = mspitch::TestScores::phrases (4242);
        if (snr < 59) s.noiseDb = -12.0 - snr;
        mspitch::GroundTruth g;
        auto sig = mspitch::synthesize (s, &g);
        auto py = mspitch::PYin().analyse (sig);
        auto h = mspitch::neuralTrack (sig, py, net, mspitch::NeuralMode::hybrid);
        auto m = mspitch::neuralTrack (sig, py, net, mspitch::NeuralMode::model);
        long n = 0, grossP = 0, grossM = 0, grossH = 0;
        for (size_t f = 0; f < std::min (py.frames.size(), g.cents.size()); ++f)
        {
            if (! g.voiced[f] || ! py.frames[f].voiced) continue;
            ++n;
            if (std::abs (py.frames[f].cents - g.cents[f]) > 50) ++grossP;
            if (std::abs (m.frames[f].cents - g.cents[f]) > 50) ++grossM;
            if (std::abs (h.frames[f].cents - g.cents[f]) > 50) ++grossH;
        }
        UNSCOPED_INFO ("SNR " << snr << ": frames " << n << ", gross errors pYIN " << grossP << ", MaxF0 " << grossM << ", hybrid " << grossH);
        CHECK (n > 1000);
        CHECK (grossM <= grossP);
        CHECK (grossH <= grossP);
    }
    WARN ("MaxF0 checked");
}
