// Trains and measures MaxF0 (our own pitch model, mspitch/ml/HarmonicNet) on our synthetic voices.
//   mspitch_train train <out.json> [minutes]   - makes the data, trains, saves the model
//   mspitch_train eval  <model.json>            - the accuracy table: pYIN / model / hybrid
// Data: song-like phrases (TestScores::phrases / withSibilants) made more varied: transposed (about 55 - 1600 Hz),
// formants x0.75 - 1.35, vowels a / e / i / o per note ("u" is kept out of training: an unseen vowel for the test),
// spectral tilt, 6 - 40 harmonics, white noise 0 - 40 dB SNR, breaths, "s" / "sh", a random room (reverb tail).
// Seeds 1 - 999 train, 9001 - 9012 test (never trained on).
#include "mspitch/ml/HarmonicNet.h"
#include "mspitch/core/Synth.h"
#include "mspitch/core/Units.h"
#include "pocketfft_hdronly.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

namespace
{
    using namespace mspitch;

    struct Variant { double transpose = 0, formant = 1, tilt = 0.9, snrDb = 60, reverbWet = 0, rt60 = 0.3; int harmonics = 24; bool vowelU = false; bool sibilants = true; };

    Variant randomVariant (std::mt19937& rng, bool test)
    {
        std::uniform_real_distribution<double> u (0.0, 1.0);
        Variant v;
        v.transpose = -1700 + 3200 * u (rng);
        v.formant = 0.75 + 0.6 * u (rng);
        v.tilt = 0.4 + 1.2 * u (rng);
        v.harmonics = 6 + (int) (34 * u (rng));
        v.snrDb = u (rng) < 0.25 ? 60 : 40 * u (rng);
        v.reverbWet = u (rng) < 0.5 ? 0.0 : 0.45 * u (rng);
        v.rt60 = 0.15 + 0.9 * u (rng);
        v.vowelU = test;
        return v;
    }

    // a room: exponentially decaying noise, added to the dry voice (FFT convolution)
    void addReverb (Signal& s, double wet, double rt60, uint32_t seed)
    {
        if (wet <= 0) return;
        const size_t n = s.samples.size(), L = (size_t) (rt60 * s.sampleRate);
        std::mt19937 rng (seed); std::normal_distribution<double> g (0, 1);
        std::vector<double> ir (L);
        double e = 0;
        for (size_t i = 0; i < L; ++i) { ir[i] = g (rng) * std::exp (-6.9 * (double) i / (double) L); e += ir[i] * ir[i]; }
        for (auto& x : ir) x /= std::sqrt (e);
        size_t N = 1; while (N < n + L) N *= 2;
        std::vector<double> a (N, 0.0), b (N, 0.0);
        for (size_t i = 0; i < n; ++i) a[i] = s.samples[i];
        for (size_t i = 0; i < L; ++i) b[i] = ir[i];
        std::vector<std::complex<double>> A (N / 2 + 1), B (N / 2 + 1);
        const pocketfft::shape_t sh { N };
        const pocketfft::stride_t sr { sizeof (double) }, sc { sizeof (std::complex<double>) };
        pocketfft::r2c (sh, sr, sc, 0, pocketfft::FORWARD, a.data(), A.data(), 1.0);
        pocketfft::r2c (sh, sr, sc, 0, pocketfft::FORWARD, b.data(), B.data(), 1.0);
        for (size_t i = 0; i < A.size(); ++i) A[i] *= B[i];
        pocketfft::c2r (sh, sc, sr, 0, pocketfft::BACKWARD, A.data(), a.data(), 1.0 / (double) N);
        for (size_t i = 0; i < n; ++i) s.samples[i] = (float) ((1.0 - wet) * s.samples[i] + wet * a[i]);
    }

    SynthScore makeScore (uint32_t seed, const Variant& v)
    {
        auto s = v.sibilants ? TestScores::withSibilants (seed) : TestScores::phrases (seed);
        std::mt19937 rng (seed * 977u + 3u);
        std::uniform_int_distribution<int> vw (0, 3);
        const double lo = hzToCents (55.0) + 50, hi = hzToCents (1600.0) - 50;
        for (auto& n : s.notes)
        {
            n.cents = std::clamp (n.cents + v.transpose, lo, hi);
            n.vowel = v.vowelU ? 4 : vw (rng);
        }
        s.formantShift = v.formant; s.tilt = v.tilt; s.harmonics = v.harmonics;
        s.noiseDb = v.snrDb >= 59 ? -200.0 : -12.0 - v.snrDb;      // the voice is about -12 dB RMS
        return s;
    }

    Signal render (const SynthScore& s, const Variant& v, uint32_t seed, GroundTruth* g)
    {
        auto sig = synthesize (s, g);
        addReverb (sig, v.reverbWet, v.rt60, seed + 77);
        return sig;
    }

    // ---- accuracy on the frames the truth calls voiced (and the tracker too): the pitch choice, not the voicing
    struct Acc { long n = 0, gross = 0, octave = 0, within10 = 0; std::vector<double> err; };
    void score (Acc& a, const F0Track& t, const GroundTruth& g)
    {
        const size_t n = std::min (t.frames.size(), g.cents.size());
        for (size_t f = 0; f < n; ++f)
        {
            if (! g.voiced[f] || ! t.frames[f].voiced) continue;
            const double e = t.frames[f].cents - g.cents[f];
            ++a.n;
            if (std::abs (e) > 50) ++a.gross;
            if (std::abs (std::abs (e) - 1200) < 100 || std::abs (std::abs (e) - 2400) < 100) ++a.octave;
            if (std::abs (e) <= 10) ++a.within10;
            a.err.push_back (std::abs (e));
        }
    }
    std::string row (const char* name, Acc a)
    {
        std::sort (a.err.begin(), a.err.end());
        auto pct = [&a] (double q) { return a.err.empty() ? 0.0 : a.err[(size_t) (q * (double) (a.err.size() - 1))]; };
        char b[300];
        std::snprintf (b, sizeof b, "| %s | %ld | %.2f | %.2f | %.2f%% | %.2f%% | %.1f%% |\n", name, a.n, pct (0.5), pct (0.95),
                       a.n ? 100.0 * a.gross / a.n : 0.0, a.n ? 100.0 * a.octave / a.n : 0.0, a.n ? 100.0 * a.within10 / a.n : 0.0);
        return b;
    }

    int train (const std::string& out, double minutes, int scores)
    {
        std::mt19937 rng (12345);
        std::vector<TrainFrame> data;
        const auto t0 = std::chrono::steady_clock::now();
        double audio = 0;
        for (uint32_t seed = 1; seed <= (uint32_t) scores; ++seed)
        {
            auto v = randomVariant (rng, false);
            auto s = makeScore (seed, v);
            GroundTruth g;
            auto sig = render (s, v, seed, &g);
            audio += sig.durationSeconds();
            const auto L = logSpectrum (sig, g.hopSeconds);
            std::uniform_real_distribution<double> u (0, 1);
            for (int f = 0; f < std::min (L.frames, (int) g.cents.size()); ++f)
            {
                if (! g.voiced[(size_t) f] || u (rng) > 0.35) continue;
                const double hz = centsToHz (g.cents[(size_t) f]);
                if (hz < 55 || hz > 1600) continue;
                TrainFrame tf; tf.cents = g.cents[(size_t) f];
                tf.spectrum.assign (L.frame (f), L.frame (f) + LogSpectrum::bins);
                data.push_back (std::move (tf));
            }
        }
        // a held-out set from other seeds (for watching the training)
        std::vector<TrainFrame> val;
        for (uint32_t seed = 5001; seed <= 5010; ++seed)
        {
            auto v = randomVariant (rng, false);
            auto s = makeScore (seed, v); GroundTruth g;
            auto sig = render (s, v, seed, &g);
            const auto L = logSpectrum (sig, g.hopSeconds);
            for (int f = 0; f < std::min (L.frames, (int) g.cents.size()); f += 7)
                if (g.voiced[(size_t) f]) { TrainFrame tf; tf.cents = g.cents[(size_t) f]; tf.spectrum.assign (L.frame (f), L.frame (f) + LogSpectrum::bins); val.push_back (std::move (tf)); }
        }
        std::printf ("data: %zu training frames from %.0f s of audio, %zu held-out frames (%.0f s to make)\n", data.size(), audio, val.size(),
                     std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
        HarmonicNet net; net.init (7);
        HarmonicNetTrainer tr (net, 3);
        std::printf ("model: %d parameters\n", net.parameters());
        std::vector<size_t> idx (data.size()); for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
        const auto tStart = std::chrono::steady_clock::now();
        auto elapsedMin = [&] { return std::chrono::duration<double> (std::chrono::steady_clock::now() - tStart).count() / 60.0; };
        auto validate = [&] (double* octave)
        {
            std::vector<float> lg ((size_t) net.candidates()); std::vector<double> e; long oc = 0;
            for (auto& f : val)
            {
                net.logits (f.spectrum.data(), lg.data());
                const double c = HarmonicNet::pitchFromLogits (lg.data(), net.candidates(), net.candLo);
                const double d = std::abs (c - f.cents); e.push_back (d);
                if (d > 50) ++oc;
            }
            std::sort (e.begin(), e.end());
            *octave = 100.0 * oc / std::max<size_t> (1, val.size());
            return e[e.size() / 2];
        };
        int epoch = 0;
        double bestGross = 1e9, bestScore = 1e18, bestMedian = 0; int bestEpoch = 0;
        HarmonicNet best = net;
        while (elapsedMin() < minutes)
        {
            std::shuffle (idx.begin(), idx.end(), rng);
            double loss = 0; int steps = 0;
            for (size_t i = 0; i + 64 <= idx.size() && elapsedMin() < minutes; i += 64)
            {
                std::vector<const TrainFrame*> b;
                for (size_t k = i; k < i + 64; ++k) b.push_back (&data[idx[k]]);
                loss += tr.step (b); ++steps;
            }
            ++epoch;
            // the step size falls with the time spent: 1e-3, then 5e-4 after 35%, 2e-4 after 70%
            tr.learningRate = elapsedMin() > 0.7 * minutes ? 2e-4 : elapsedMin() > 0.35 * minutes ? 5e-4 : 1e-3;
            double gross = 0; const double med = validate (&gross);
            std::printf ("epoch %d: loss %.4f, held-out median %.2f c, gross (>50 c) %.2f%%, %.1f min\n", epoch, loss / std::max (1, steps), med, gross, elapsedMin());
            std::fflush (stdout);
            // the kept model: fewest gross errors, then the finest median (a few frames of gross errors are noise,
            // so they count as 10 cents of median each 0.1%)
            const double sc = gross * 100.0 + med;
            if (sc < bestScore) { bestScore = sc; bestGross = gross; bestMedian = med; bestEpoch = epoch; best = net; }
        }
        char info[400];
        std::snprintf (info, sizeof info, "synthetic voices (mspitch_synth): %zu frames from %.0f s, %d varied phrase scores; epoch %d of %d kept; held-out median %.2f c, gross error %.2f%%",
                       data.size(), audio, scores, bestEpoch, epoch, bestMedian, bestGross);
        best.trainedOn = info;
        if (! best.save (out)) { std::printf ("could not write %s\n", out.c_str()); return 1; }
        std::printf ("saved %s\n", out.c_str());
        return 0;
    }

    int eval (const std::string& path)
    {
        HarmonicNet net; std::string err;
        if (! net.load (path, &err)) { std::printf ("%s\n", err.c_str()); return 1; }
        std::printf ("MaxF0 (%s, %d parameters): %s\n\n", net.version.c_str(), net.parameters(), net.trainedOn.c_str());
        struct Set { std::string name; std::vector<std::pair<SynthScore, Variant>> items; };
        std::vector<Set> sets;
        {
            Set s { "stage-1 test voices (clean)", {} };
            for (auto& sc : TestScores::all()) s.items.push_back ({ sc, Variant {} });
            sets.push_back (s);
        }
        std::mt19937 rng (424242);
        {
            Set s { "unseen phrases, vowel u, varied (seeds 9001-9012)", {} };
            for (uint32_t seed = 9001; seed <= 9012; ++seed) { auto v = randomVariant (rng, true); s.items.push_back ({ makeScore (seed, v), v }); }
            sets.push_back (s);
        }
        for (double snr : { 10.0, 5.0, 0.0 })
        {
            Set s { "unseen phrases, white noise " + std::to_string ((int) snr) + " dB SNR", {} };
            for (uint32_t seed = 9101; seed <= 9106; ++seed) { Variant v; v.snrDb = snr; v.vowelU = true; s.items.push_back ({ makeScore (seed, v), v }); }
            sets.push_back (s);
        }
        {
            Set s { "unseen phrases, reverb (RT60 0.8 s, wet 0.4)", {} };
            for (uint32_t seed = 9201; seed <= 9206; ++seed) { Variant v; v.reverbWet = 0.4; v.rt60 = 0.8; v.vowelU = true; s.items.push_back ({ makeScore (seed, v), v }); }
            sets.push_back (s);
        }
        {
            Set s { "unseen phrases, low voice (transposed -1500 c), few harmonics (8)", {} };
            for (uint32_t seed = 9301; seed <= 9306; ++seed) { Variant v; v.transpose = -1500; v.harmonics = 8; v.vowelU = true; s.items.push_back ({ makeScore (seed, v), v }); }
            sets.push_back (s);
        }
        std::printf ("pitch accuracy on frames that the truth and the tracker both call voiced (the pitch choice; voicing is pYIN's in all three)\n\n");
        double tPy = 0, tNn = 0, audio = 0;
        for (auto& set : sets)
        {
            Acc py, nn, hy;
            for (auto& [sc, v] : set.items)
            {
                GroundTruth g;
                auto sig = render (sc, v, 1, &g);
                audio += sig.durationSeconds();
                auto a = std::chrono::steady_clock::now();
                auto p = PYin().analyse (sig);
                auto b = std::chrono::steady_clock::now();
                auto m = neuralTrack (sig, p, net, NeuralMode::model);
                auto c = std::chrono::steady_clock::now();
                auto h = neuralTrack (sig, p, net, NeuralMode::hybrid);
                tPy += std::chrono::duration<double> (b - a).count(); tNn += std::chrono::duration<double> (c - b).count();
                score (py, p, g); score (nn, m, g); score (hy, h, g);
            }
            std::printf ("%s\n\n| tracker | frames | median c | p95 c | gross >50 c | octave | within 10 c |\n|---|---|---|---|---|---|---|\n", set.name.c_str());
            std::printf ("%s%s%s\n", row ("pYIN", py).c_str(), row ("MaxF0 (model)", nn).c_str(), row ("hybrid", hy).c_str());
        }
        std::printf ("speed (one core + the trainer's threads off): pYIN %.0fx real time, MaxF0 on top of it %.0fx real time\n", audio / tPy, audio / tNn);

        // voicing assist: frames pYIN leaves unvoiced, voiced when the model is sure enough
        std::printf ("\nvoicing: recall = truth-voiced frames called voiced; false alarm = truth-unvoiced frames (silence, breath, \"s\" / \"sh\", noise) called voiced;"
                     " assisted frames: their pitch error\n\n| set | tracker | recall | false alarm | assisted frames | their median c | their gross >50 c |\n|---|---|---|---|---|---|---|\n");
        for (auto& set : sets)
        {
            const double taus[] = { 0.0, 0.5, 0.6, 0.7, 0.8 };
            long tv = 0, tu = 0; long rec[5] = {}, fa[5] = {}, asN[5] = {}, asG[5] = {};
            std::vector<double> asE[5];
            for (auto& [sc, v] : set.items)
            {
                GroundTruth g;
                auto sig = render (sc, v, 1, &g);
                auto p = PYin().analyse (sig);
                for (int k = 0; k < 5; ++k)
                {
                    auto h = k == 0 ? p : neuralTrack (sig, p, net, NeuralMode::hybrid, taus[k]);
                    const size_t n = std::min (h.frames.size(), g.cents.size());
                    for (size_t f = 0; f < n; ++f)
                    {
                        if (k == 0) { if (g.voiced[f]) ++tv; else ++tu; }
                        if (h.frames[f].voiced && g.voiced[f]) ++rec[k];
                        if (h.frames[f].voiced && ! g.voiced[f]) ++fa[k];
                        if (k > 0 && h.frames[f].voiced && ! p.frames[f].voiced && g.voiced[f])
                        {
                            ++asN[k]; const double e = std::abs (h.frames[f].cents - g.cents[f]); asE[k].push_back (e); if (e > 50) ++asG[k];
                        }
                    }
                }
            }
            for (int k = 0; k < 5; ++k)
            {
                std::sort (asE[k].begin(), asE[k].end());
                char name[60]; std::snprintf (name, sizeof name, k == 0 ? "pYIN" : "assist %.1f", taus[k]);
                std::printf ("| %s | %s | %.1f%% | %.2f%% | %ld | %.2f | %.1f%% |\n", set.name.c_str(), name, 100.0 * rec[k] / std::max (1L, tv), 100.0 * fa[k] / std::max (1L, tu),
                             asN[k], asE[k].empty() ? 0.0 : asE[k][asE[k].size() / 2], asN[k] ? 100.0 * asG[k] / asN[k] : 0.0);
            }
        }
        return 0;
    }
}

int main (int argc, char** argv)
{
    if (argc >= 3 && std::string (argv[1]) == "train") return train (argv[2], argc > 3 ? std::atof (argv[3]) : 20.0, argc > 4 ? std::atoi (argv[4]) : 220);
    if (argc >= 3 && std::string (argv[1]) == "eval") return eval (argv[2]);
    if (argc >= 4 && std::string (argv[1]) == "builtin")
    {   // the weights as C++ (ml/src/MaxF0Weights.cpp), so the app needs no model file
        mspitch::HarmonicNet net; std::string err;
        if (! net.load (argv[2], &err)) { std::printf ("%s\n", err.c_str()); return 1; }
        if (argc >= 5) net.voicingAssist = std::atof (argv[4]);         // the threshold chosen from the eval table
        FILE* f = std::fopen (argv[3], "w");
        if (f == nullptr) return 1;
        const auto src = net.builtInSource();
        std::fwrite (src.data(), 1, src.size(), f); std::fclose (f);
        std::printf ("wrote %s\n", argv[3]);
        return 0;
    }
    std::printf ("usage: mspitch_train train <out.json> [minutes] [scores] | eval <model.json> | builtin <model.json> <out.cpp> [voicing assist]\n");
    return 1;
}
