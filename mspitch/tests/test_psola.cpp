#include <catch_amalgamated.hpp>
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/analysis/Quality.h"
#include "mspitch/analysis/Notes.h"
#include "mspitch/edit/NoteEdits.h"
#include "mspitch/core/Synth.h"
#include "mspitch/core/Units.h"
#include <cmath>
#include <chrono>
using Catch::Approx;

namespace
{
    // a PitchEdit from an analysed track: the same shift on every voiced frame
    mspitch::PitchEdit constantShift (const mspitch::F0Track& t, double cents, double formant = 0.0)
    {
        mspitch::PitchEdit e;
        e.hopSeconds = t.hopSeconds;
        for (auto& f : t.frames)
        {
            e.sourceHz.push_back (f.voiced ? f.hz : 0.0);
            e.shiftCents.push_back (f.voiced ? cents : 0.0);
            e.formantCents.push_back (f.voiced ? formant : 0.0);
        }
        return e;
    }
    std::vector<double> shiftsOf (const mspitch::PitchEdit& e) { return e.shiftCents; }
    // the reference without formant care: play the signal faster / slower (moves formants with the pitch)
    mspitch::Signal resampled (const mspitch::Signal& in, double cents)
    {
        const double r = std::pow (2.0, cents / 1200.0);
        mspitch::Signal o; o.sampleRate = in.sampleRate;
        for (double p = 0; p + 1 < (double) in.samples.size(); p += r)
        { const size_t i = (size_t) p; const double f = p - (double) i; o.samples.push_back ((float) (in.samples[i] * (1 - f) + in.samples[i + 1] * f)); }
        return o;
    }
    double snrDb (const mspitch::Signal& a, const mspitch::Signal& b)
    {
        double s = 0, d = 0;
        for (size_t i = 0; i < std::min (a.samples.size(), b.samples.size()); ++i) { s += (double) a.samples[i] * a.samples[i]; d += std::pow ((double) a.samples[i] - b.samples[i], 2.0); }
        return 10.0 * std::log10 (s / (d + 1e-30));
    }
}

TEST_CASE ("PSOLA: nothing asked = the input, bit for bit; a gain only = the input times the gain", "[psola]")
{
    auto sig = mspitch::synthesize (mspitch::TestScores::vibrato());
    auto t = mspitch::PYin().analyse (sig);
    mspitch::PsolaShifter b;
    auto e = constantShift (t, 0.0);
    auto out = b.render (sig, e);
    REQUIRE (out.samples.size() == sig.samples.size());
    CHECK (out.samples == sig.samples);
    e.gainDb.assign (t.frames.size(), -6.0);
    out = b.render (sig, e);
    mspitch::Signal want = sig;
    for (auto& v : want.samples) v *= (float) std::pow (10.0, -6.0 / 20.0);
    const double snr = snrDb (want, out);
    UNSCOPED_INFO ("gain-only SNR " << snr << " dB");
    CHECK (snr > 90.0);       // the grains sum back exactly (float rounding only)
}

TEST_CASE ("PSOLA: pitch marks follow the periods", "[psola]")
{
    auto sig = mspitch::synthesize (mspitch::TestScores::stableMicrotonal());
    auto t = mspitch::PYin().analyse (sig);
    mspitch::PsolaShifter b;
    const auto e = constantShift (t, 0.0);
    const auto marks = b.pitchMarks (sig, e);
    // in the middle of the first note, the distances between marks = the period
    const auto& f = t.frames[(size_t) (0.4 / t.hopSeconds)];
    REQUIRE (f.voiced);
    const double T = sig.sampleRate / f.hz;
    const long c = (long) (0.4 * sig.sampleRate);
    std::vector<double> d;
    for (size_t i = 1; i < marks.size(); ++i) if (std::abs (marks[i] - c) < (long) (0.05 * sig.sampleRate)) d.push_back (marks[i] - marks[i - 1]);
    REQUIRE (d.size() > 5);
    for (double x : d) CHECK (x == Approx (T).margin (1.5));
}

TEST_CASE ("PSOLA: measured pitch, level and formants after a shift", "[psola]")
{
    struct Case { const char* name; mspitch::SynthScore s; };
    std::vector<Case> cases { { "stable", mspitch::TestScores::stableMicrotonal() }, { "low", mspitch::TestScores::lowMaleRegister() },
                              { "high", mspitch::TestScores::highRegister() }, { "vibrato", mspitch::TestScores::vibrato() },
                              { "snr20", mspitch::TestScores::withNoise (20.0) } };
    mspitch::PsolaShifter b;
    for (auto& c : cases)
    {
        auto sig = mspitch::synthesize (c.s);
        auto t = mspitch::PYin().analyse (sig);
        for (double cents : { -1200.0, -700.0, -300.0, 300.0, 700.0, 1200.0 })
        {
            auto e = constantShift (t, cents);
            auto out = b.render (sig, e);
            mspitch::PYinParams wide; wide.fminHz = 40.0; wide.fmaxHz = 2600.0;   // E2 - 1200 c = 41 Hz, A5 + 1200 c = 1760 Hz
            auto q = mspitch::measureShift (sig, t, out, shiftsOf (e), wide);
            UNSCOPED_INFO (c.name << " " << cents << " c: median " << q.medianCents << " p95 " << q.p95Cents << " level " << q.levelDb
                           << " dB envelope " << q.envelopeDb << " dB voiced kept " << q.voicedKept);
            CHECK (q.frames > 50);
            CHECK (q.medianCents < 3.0);
            CHECK (q.p95Cents < 10.0);
            CHECK (std::abs (q.levelDb) < 0.5);
            CHECK (q.voicedKept > 0.95);
            // formants: the harmonics of the render against the voice's true envelope, next to plain resampling
            auto env = [&c] (double hz) { return mspitch::synthEnvelopeDb (hz, c.s.formantShift); };
            auto rs = resampled (sig, cents);
            // (the synthetic voice has `harmonics` partials: nothing above harmonics x its lowest note is compared)
            double lowest = 1e9; for (auto& nn : c.s.notes) lowest = std::min (lowest, mspitch::centsToHz (nn.cents));
            const double hi = std::min (4000.0, 0.9 * c.s.harmonics * lowest);
            const double floorDb = mspitch::harmonicEnvelopeErrorDb (sig, t, env, hi);
            const double psola = mspitch::harmonicEnvelopeErrorDb (out, mspitch::PYin (wide).analyse (out), env, hi);
            const double naive = mspitch::harmonicEnvelopeErrorDb (rs, mspitch::PYin (wide).analyse (rs), env, hi * std::min (1.0, std::pow (2.0, cents / 1200.0)));
            UNSCOPED_INFO ("   formant error: input " << floorDb << " dB, PSOLA " << psola << " dB, resampled " << naive << " dB");
            CHECK (psola < naive);
        }
    }
    WARN ("psola measured");
}

TEST_CASE ("PSOLA: a formant shift moves the envelope and keeps the pitch", "[psola]")
{
    auto s = mspitch::TestScores::stableMicrotonal();
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto e = constantShift (t, 0.0, 300.0);
    auto out = mspitch::PsolaShifter().render (sig, e);
    auto q = mspitch::measureShift (sig, t, out, std::vector<double> (t.frames.size(), 0.0));
    CHECK (q.medianCents < 3.0);
    // the spectral centroid (300 Hz - 4 kHz, from the smoothed average spectrum) moves up; a perfect shift = x 1.19
    auto centroid = [&] (const mspitch::Signal& x)
    {
        const auto env = mspitch::averageEnvelopeDb (x, mspitch::PYin().analyse (x));
        double sw = 0, swf = 0;
        for (size_t k = 0; k < env.size(); ++k)
        {
            const double hz = (double) k * x.sampleRate / 2048.0;
            if (hz < 300 || hz > 4000) continue;
            const double p = std::pow (10.0, env[k] / 10.0);
            sw += p; swf += p * hz;
        }
        return swf / sw;
    };
    double lastUp = 1.0, lastDn = 1.0;
    for (double fc : { 300.0, 700.0, 1200.0 })
    {
        const auto upR = mspitch::PsolaShifter().render (sig, constantShift (t, 0.0, fc));
        const auto dnR = mspitch::PsolaShifter().render (sig, constantShift (t, 0.0, -fc));
        const double up = centroid (upR) / centroid (sig), dn = centroid (dnR) / centroid (sig);
        UNSCOPED_INFO ("formant +-" << fc << " c: centroid x " << up << " / x " << dn << " (exact x " << std::pow (2.0, fc / 1200.0) << " / x " << std::pow (2.0, -fc / 1200.0) << ")");
        CHECK (up > lastUp);                       // the right direction, more for a bigger shift
        CHECK (dn < lastDn);
        lastUp = up; lastDn = dn;
    }
    WARN ("formant shift measured");
}

TEST_CASE ("PSOLA: a whole edit (correct pitch + one note moved) is rendered as asked", "[psola]")
{
    auto s = mspitch::TestScores::phrases (1);
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto notes = mspitch::splitNotes (t);
    REQUIRE (notes.size() > 6);
    mspitch::NoteEdits ed;
    ed.correctPitch (notes, 1.0, 1.0);
    auto n5 = ed.get (notes[5]); n5.shiftCents = 500.0; ed.set (n5);
    const auto curve = ed.apply (t, notes, mspitch::Scale::twelveTet (6000.0));
    mspitch::PitchEdit e; e.hopSeconds = t.hopSeconds;
    for (size_t f = 0; f < t.frames.size(); ++f) { e.sourceHz.push_back (t.frames[f].voiced ? t.frames[f].hz : 0.0); e.shiftCents.push_back (curve.shift[f]); }
    const auto out = mspitch::PsolaShifter().render (sig, e);
    const auto q = mspitch::measureShift (sig, t, out, curve.shift);
    UNSCOPED_INFO ("phrase edit: median " << q.medianCents << " p95 " << q.p95Cents << " level " << q.levelDb << " voiced kept " << q.voicedKept);
    CHECK (q.medianCents < 3.0);
    CHECK (q.p95Cents < 20.0);
    CHECK (std::abs (q.levelDb) < 0.5);
    // no clicks: the biggest sample-to-sample step of the render is not bigger than the input's
    double din = 0, dout = 0;
    for (size_t i = 1; i < sig.samples.size(); ++i)
    {
        din = std::max (din, (double) std::abs (sig.samples[i] - sig.samples[i - 1]));
        dout = std::max (dout, (double) std::abs (out.samples[i] - out.samples[i - 1]));
    }
    UNSCOPED_INFO ("largest step: input " << din << ", render " << dout);
    CHECK (dout < din * 1.5);
    WARN ("phrase edit measured");
}

TEST_CASE ("PSOLA: voiced parts that end mid-hop (review finding): marks stay ordered, no scan from the start", "[psola]")
{
    // a vowel cut every 137 ms by noise: many voiced segments that end inside a hop
    mspitch::SynthScore s; s.name = "chopped"; s.breathDb = -30;
    for (int i = 0; i < 70; ++i) { mspitch::SynthNote n; n.start = 0.05 + i * 0.274; n.duration = 0.137; n.cents = 5700 + (i % 5) * 100; s.notes.push_back (n); }
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto e = constantShift (t, 300.0);
    mspitch::PsolaShifter b;
    const auto marks = b.pitchMarks (sig, e);
    for (size_t i = 1; i < marks.size(); ++i) REQUIRE (marks[i] > marks[i - 1]);
    const auto t0 = std::chrono::steady_clock::now();
    auto out = b.render (sig, e);
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    UNSCOPED_INFO ("19 s chopped voice rendered in " << secs << " s");
    CHECK (out.samples.size() == sig.samples.size());
    CHECK (secs < 2.0);
}
