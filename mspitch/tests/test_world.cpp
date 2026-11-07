#include <catch_amalgamated.hpp>
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/analysis/Quality.h"
#include "mspitch/core/Synth.h"
#include "mspitch/core/Units.h"
#include <cmath>

namespace
{
    mspitch::PitchEdit shiftWhere (const mspitch::F0Track& t, double cents, double from = 0.0, double to = 1e9)
    {
        mspitch::PitchEdit e;
        e.hopSeconds = t.hopSeconds;
        for (auto& f : t.frames)
        {
            const bool in = f.voiced && f.time >= from && f.time < to;
            e.sourceHz.push_back (f.voiced ? f.hz : 0.0);
            e.shiftCents.push_back (in ? cents : 0.0);
        }
        return e;
    }
}

TEST_CASE ("Path A (WORLD-type): nothing asked = the input bit for bit", "[world]")
{
    auto sig = mspitch::synthesize (mspitch::TestScores::vibrato());
    auto t = mspitch::PYin().analyse (sig);
    auto out = mspitch::WorldShifter().render (sig, shiftWhere (t, 0.0));
    CHECK (out.samples == sig.samples);
}

TEST_CASE ("Path A: the pitch lands where asked, the level and the formants stay (stable and low voices)", "[world]")
{
    mspitch::PYinParams wide; wide.fminHz = 40.0; wide.fmaxHz = 2600.0;
    for (auto score : { mspitch::TestScores::stableMicrotonal(), mspitch::TestScores::lowMaleRegister() })
        for (double c : { -700.0, 300.0, 1200.0 })
        {
            auto sig = mspitch::synthesize (score);
            auto t = mspitch::PYin().analyse (sig);
            auto e = shiftWhere (t, c);
            auto out = mspitch::WorldShifter().render (sig, e);
            const auto q = mspitch::measureShift (sig, t, out, e.shiftCents, wide);
            double lowest = 1e9; for (auto& n : score.notes) lowest = std::min (lowest, mspitch::centsToHz (n.cents));
            const double hi = std::min (4000.0, 0.9 * score.harmonics * lowest);
            auto env = [&score] (double hz) { return mspitch::synthEnvelopeDb (hz, score.formantShift); };
            const double fe = mspitch::harmonicEnvelopeErrorDb (out, mspitch::PYin (wide).analyse (out), env, hi);
            const double hnr = mspitch::meanHnrDb (out, mspitch::PYin (wide).analyse (out));
            UNSCOPED_INFO (score.name << " " << c << " c: median " << q.medianCents << " p95 " << q.p95Cents << " level " << q.levelDb << " formant err " << fe << " HNR " << hnr);
            CHECK (q.medianCents < 1.0);
            CHECK (std::abs (q.levelDb) < 0.5);
            CHECK (fe < 2.0);
            CHECK (hnr > 30.0);
        }
}

TEST_CASE ("Path A: only the moved part changes; the rest is the input exactly", "[world]")
{
    auto score = mspitch::TestScores::stableMicrotonal();
    auto sig = mspitch::synthesize (score);
    auto t = mspitch::PYin().analyse (sig);
    const double mid = sig.durationSeconds() * 0.5;
    auto e = shiftWhere (t, 500.0, mid, 1e9);              // only the second half
    auto out = mspitch::WorldShifter().render (sig, e);
    // up to the margin (30 ms) + the analysis hop before the edit: unchanged, bit for bit
    const size_t safe = (size_t) ((mid - 0.05) * sig.sampleRate);
    bool same = true;
    for (size_t i = 0; i < safe; ++i) same = same && out.samples[i] == sig.samples[i];
    CHECK (same);
}

TEST_CASE ("Path A: a formant shift moves the spectral centroid the right way", "[world]")
{
    auto sig = mspitch::synthesize (mspitch::TestScores::stableMicrotonal());
    auto t = mspitch::PYin().analyse (sig);
    // the spectral centroid below 5 kHz (a plain DFT of 4096-sample frames, averaged)
    auto centroid = [] (const mspitch::Signal& s)
    {
        const size_t N = 4096; double num = 0, den = 0;
        for (size_t a = 0; a + N < s.samples.size(); a += N * 4)
            for (size_t k = 1; k < N / 2 && (double) k * s.sampleRate / N < 5000.0; ++k)
            {
                double re = 0, im = 0;
                for (size_t i = 0; i < N; i += 1) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (double) i / N); const double ph = 2 * M_PI * (double) k * (double) i / N; re += w * s.samples[a + i] * std::cos (ph); im -= w * s.samples[a + i] * std::sin (ph); }
                const double p = re * re + im * im, hz = (double) k * s.sampleRate / N;
                num += p * hz; den += p;
            }
        return num / (den + 1e-30);
    };
    auto e = shiftWhere (t, 0.0);
    for (auto& f : t.frames) e.formantCents.push_back (f.voiced ? 400.0 : 0.0);
    auto up = mspitch::WorldShifter().render (sig, e);
    for (auto& v : e.formantCents) v = v > 0 ? -400.0 : 0.0;
    auto down = mspitch::WorldShifter().render (sig, e);
    CHECK (centroid (up) > centroid (sig));
    CHECK (centroid (down) < centroid (sig));
}
