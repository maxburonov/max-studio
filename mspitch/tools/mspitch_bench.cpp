// The F0 benchmark on the synthetic signals: cent errors (markdown table) and speed against real time.
//   mspitch_bench [sampleRate]
#include "mspitch/analysis/Evaluate.h"
#include "mspitch/analysis/PYin.h"
#include "mspitch/analysis/Notes.h"
#include "mspitch/analysis/Quality.h"
#include "mspitch/analysis/Sibilants.h"
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/core/Units.h"
#include <cmath>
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

    // path B (PSOLA): every voiced frame moved by the same interval; the render analysed again
    std::printf ("\npitch shift, path A (WORLD-type) and path B (PSOLA): pitch error of the render (pYIN 40 - 2600 Hz), level, formants\n"
                 "(formant error = RMS dB of the harmonics against the voice's true envelope; input = the measuring floor)\n\n"
                 "| signal | shift c | path | median c | p95 c | level dB | voiced kept | formant err dB: input / render / resampled | HNR dB: input / render |\n|---|---|---|---|---|---|---|---|---|\n");
    mspitch::PsolaShifter psola;
    mspitch::WorldShifter world;
    double wAudio = 0, wCpu = 0;
    mspitch::PYinParams wide; wide.fminHz = 40.0; wide.fmaxHz = 2600.0;
    double pAudio = 0, pCpu = 0;
    std::vector<mspitch::SynthScore> ps { mspitch::TestScores::stableMicrotonal (sr), mspitch::TestScores::lowMaleRegister (sr), mspitch::TestScores::highRegister (sr),
                                          mspitch::TestScores::vibrato (sr), mspitch::TestScores::withNoise (20.0, sr), mspitch::TestScores::withNoise (10.0, sr) };
    for (auto& s : ps)
    {
        auto sig = mspitch::synthesize (s);
        auto t = yin.analyse (sig);
        double lowest = 1e9; for (auto& n : s.notes) lowest = std::min (lowest, mspitch::centsToHz (n.cents));
        const double hi = std::min (4000.0, 0.9 * s.harmonics * lowest);
        auto env = [&s] (double hz) { return mspitch::synthEnvelopeDb (hz, s.formantShift); };
        const double floorDb = mspitch::harmonicEnvelopeErrorDb (sig, t, env, hi);
        const double hnrIn = mspitch::meanHnrDb (sig, t);
        double highest = 0; for (auto& n : s.notes) highest = std::max (highest, mspitch::centsToHz (n.cents));
        for (double c : { -2400.0, -1900.0, -1200.0, -700.0, -300.0, 300.0, 700.0, 1200.0, 1900.0, 2400.0 })
        {
            if (lowest * std::pow (2.0, c / 1200.0) < 45.0 || highest * std::pow (2.0, c / 1200.0) > 2400.0) continue;   // outside what pYIN can measure
            mspitch::PitchEdit e; e.hopSeconds = t.hopSeconds;
            for (auto& f : t.frames) { e.sourceHz.push_back (f.voiced ? f.hz : 0.0); e.shiftCents.push_back (f.voiced ? c : 0.0); }
            // the reference: plain resampling (formants move with the pitch)
            const double r = std::pow (2.0, c / 1200.0);
            mspitch::Signal rs; rs.sampleRate = sig.sampleRate;
            for (double p = 0; p + 1 < (double) sig.samples.size(); p += r) { const size_t i = (size_t) p; const double f = p - (double) i; rs.samples.push_back ((float) (sig.samples[i] * (1 - f) + sig.samples[i + 1] * f)); }
            const double fr = mspitch::harmonicEnvelopeErrorDb (rs, mspitch::PYin (wide).analyse (rs), env, hi * std::min (1.0, r));
            for (int path = 0; path < 2; ++path)
            {
                const auto t0 = std::chrono::steady_clock::now();
                auto out = path == 0 ? world.render (sig, e) : psola.render (sig, e);
                const double cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                (path == 0 ? wCpu : pCpu) += cpu;
                (path == 0 ? wAudio : pAudio) += sig.durationSeconds();
                const auto q = mspitch::measureShift (sig, t, out, e.shiftCents, wide);
                const double fe = mspitch::harmonicEnvelopeErrorDb (out, mspitch::PYin (wide).analyse (out), env, hi);
                const double hnrOut = mspitch::meanHnrDb (out, mspitch::PYin (wide).analyse (out));
                std::printf ("| %s | %+.0f | %s | %.2f | %.2f | %+.2f | %.1f%% | %.2f / %.2f / %.2f | %.1f / %.1f |\n", s.name.c_str(), c, path == 0 ? "A" : "B",
                             q.medianCents, q.p95Cents, q.levelDb, q.voicedKept * 100.0, floorDb, fe, fr, hnrIn, hnrOut);
            }
        }
    }
    std::printf ("\nspeed: A (WORLD-type) %.0fx real time, B (PSOLA) %.0fx real time (one core)\n", wAudio / wCpu, pAudio / pCpu);

    // sibilants: detection against the synthetic truth, and how unchanged they stay under extreme moves
    std::printf ("\nsibilants (\"s\" / \"sh\" before / after notes, -26 .. -14 dB RMS)\n\n| signal | true / found | segment recall | segment precision | frame precision | frame recall | onset median ms | offset median ms | SNR in sibilants at -2400 / +2400 c (formant half) |\n|---|---|---|---|---|---|---|---|---|\n");
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        mspitch::GroundTruth g;
        auto sc = mspitch::TestScores::withSibilants (seed, sr);
        auto sig = mspitch::synthesize (sc, &g);
        auto t = yin.analyse (sig);
        auto d = mspitch::detectSibilants (sig, t);
        auto m = mspitch::evaluateSibilants (d, g.sibilant, t.hopSeconds);
        double snr[2] = { 0, 0 }; int k = 0;
        for (double c : { -2400.0, 2400.0 })
        {
            mspitch::PitchEdit e; e.hopSeconds = t.hopSeconds;
            for (size_t f = 0; f < t.frames.size(); ++f)
            {
                e.sourceHz.push_back (t.frames[f].voiced ? t.frames[f].hz : 0.0);
                e.shiftCents.push_back (t.frames[f].voiced ? c : 0.0);
                e.formantCents.push_back (t.frames[f].voiced ? c / 2 : 0.0);
                e.protect.push_back (d.sibilant[f]);
            }
            auto out = psola.render (sig, e);
            double a = 0, b = 0;
            for (auto& sb : sc.sibilants)
                for (long i = (long) ((sb.start + 0.015) * sr); i < (long) ((sb.start + sb.duration - 0.015) * sr); ++i)
                    if (i >= 0 && i < (long) sig.samples.size()) { a += (double) sig.samples[(size_t) i] * sig.samples[(size_t) i]; b += std::pow ((double) out.samples[(size_t) i] - sig.samples[(size_t) i], 2.0); }
            snr[k++] = 10.0 * std::log10 (a / (b + 1e-30));
        }
        std::printf ("| %s | %d / %d | %.2f | %.2f | %.3f | %.3f | %.1f | %.1f | %s / %s |\n", sc.name.c_str(), m.truthSegments, m.foundSegments, m.segmentRecall, m.segmentPrecision,
                     m.framePrecision, m.frameRecall, m.onsetMedianMs, m.offsetMedianMs, snr[0] > 150 ? "exact" : std::to_string ((int) snr[0]).c_str(), snr[1] > 150 ? "exact" : std::to_string ((int) snr[1]).c_str());
    }
    return 0;
}
