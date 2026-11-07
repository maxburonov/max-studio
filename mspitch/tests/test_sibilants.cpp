#include <catch_amalgamated.hpp>
#include "mspitch/analysis/Sibilants.h"
#include "mspitch/analysis/Quality.h"
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/core/Synth.h"
#include "mspitch/edit/NoteEdits.h"
#include <cmath>

TEST_CASE ("sibilants: found on the synthetic phrases, breaths and vowels left alone", "[sibilant]")
{
    for (uint32_t seed : { 1u, 2u, 3u, 4u })
    {
        mspitch::GroundTruth g;
        auto s = mspitch::TestScores::withSibilants (seed);
        auto sig = mspitch::synthesize (s, &g);
        auto t = mspitch::PYin().analyse (sig);
        auto d = mspitch::detectSibilants (sig, t);
        auto m = mspitch::evaluateSibilants (d, g.sibilant, t.hopSeconds);
        UNSCOPED_INFO ("seed " << seed << ": segments " << m.truthSegments << " / found " << m.foundSegments << ", recall " << m.segmentRecall << " precision " << m.segmentPrecision
                       << ", frames P " << m.framePrecision << " R " << m.frameRecall << ", onset " << m.onsetMedianMs << " ms offset " << m.offsetMedianMs << " ms");
        CHECK (m.segmentRecall >= 0.9);
        CHECK (m.segmentPrecision >= 0.9);
        CHECK (m.frameRecall >= 0.8);
        CHECK (m.framePrecision >= 0.85);
        // no sibilant found inside a note (a vowel)
        int inVowel = 0;
        for (size_t f = 0; f < d.sibilant.size() && f < g.voiced.size(); ++f) if (d.sibilant[f] && g.voiced[f] && ! g.sibilant[f]) ++inVowel;
        CHECK (inVowel <= 2);
    }
    WARN ("sibilant detection measured");
}

TEST_CASE ("sibilants: no false ones in material without them", "[sibilant]")
{
    auto sets = mspitch::TestScores::all();
    for (uint32_t seed = 1; seed <= 3; ++seed) sets.push_back (mspitch::TestScores::phrases (seed));
    int falseSegments = 0;
    for (auto& s : sets)
    {
        auto sig = mspitch::synthesize (s);
        auto d = mspitch::detectSibilants (sig, mspitch::PYin().analyse (sig));
        UNSCOPED_INFO (s.name << ": " << d.segments.size() << " found");
        falseSegments += (int) d.segments.size();
    }
    CHECK (falseSegments == 0);
}

namespace
{
    // SNR of the render against the input inside the true sibilants (15 ms in from each edge: the notes next to them
    // fade in / out over 12 ms, and that voice is moved, as it should be)
    double sibilantSnrDb (const mspitch::Signal& in, const mspitch::Signal& out, const mspitch::SynthScore& s)
    {
        double sig = 0, err = 0;
        for (auto& sb : s.sibilants)
            for (long i = (long) ((sb.start + 0.015) * in.sampleRate); i < (long) ((sb.start + sb.duration - 0.015) * in.sampleRate); ++i)
            {
                if (i < 0 || i >= (long) in.samples.size()) continue;
                sig += (double) in.samples[(size_t) i] * in.samples[(size_t) i];
                err += std::pow ((double) out.samples[(size_t) i] - in.samples[(size_t) i], 2.0);
            }
        return 10.0 * std::log10 (sig / (err + 1e-30));
    }
}

TEST_CASE ("sibilants: kept as they are under extreme pitch and formant moves", "[sibilant]")
{
    auto s = mspitch::TestScores::withSibilants (1);
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto d = mspitch::detectSibilants (sig, t);
    for (double cents : { -2400.0, -1200.0, 1200.0, 2400.0 })
    {
        mspitch::PitchEdit e; e.hopSeconds = t.hopSeconds;
        for (size_t f = 0; f < t.frames.size(); ++f)
        {
            e.sourceHz.push_back (t.frames[f].voiced ? t.frames[f].hz : 0.0);
            e.shiftCents.push_back (t.frames[f].voiced ? cents : 0.0);
            e.formantCents.push_back (t.frames[f].voiced ? cents / 2 : 0.0);
            e.protect.push_back (d.sibilant[f]);
        }
        auto out = mspitch::PsolaShifter().render (sig, e);
        auto unprotected = e; unprotected.protect.clear();
        auto out2 = mspitch::PsolaShifter().render (sig, unprotected);
        const double snr = sibilantSnrDb (sig, out, s), snr2 = sibilantSnrDb (sig, out2, s);
        UNSCOPED_INFO ("shift " << cents << " c, formant " << cents / 2 << " c: sibilants SNR " << snr << " dB protected, " << snr2 << " dB without protection");
        CHECK (snr > 40.0);
    }
    WARN ("sibilant protection measured");
}

TEST_CASE ("sibilants: their own level", "[sibilant]")
{
    auto s = mspitch::TestScores::withSibilants (2);
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto d = mspitch::detectSibilants (sig, t);
    mspitch::PitchEdit e; e.hopSeconds = t.hopSeconds;
    for (size_t f = 0; f < t.frames.size(); ++f)
    {
        e.sourceHz.push_back (t.frames[f].voiced ? t.frames[f].hz : 0.0);
        e.shiftCents.push_back (0.0);
        e.gainDb.push_back (d.sibilant[f] ? -9.0 : 0.0);
        e.protect.push_back (d.sibilant[f]);
    }
    auto out = mspitch::PsolaShifter().render (sig, e);
    double a = 0, b = 0;
    for (auto& sb : s.sibilants)
        for (long i = (long) ((sb.start + 0.012) * sig.sampleRate); i < (long) ((sb.start + sb.duration - 0.012) * sig.sampleRate); ++i)
        { a += (double) sig.samples[(size_t) i] * sig.samples[(size_t) i]; b += (double) out.samples[(size_t) i] * out.samples[(size_t) i]; }
    const double change = 10.0 * std::log10 (b / a);
    UNSCOPED_INFO ("sibilants at -9 dB: measured " << change << " dB");
    CHECK (change == Catch::Approx (-9.0).margin (0.5));
    WARN ("sibilant level measured");
}

TEST_CASE ("sibilant edits: stored, applied to the curve, round-trip through JSON", "[sibilant][edit]")
{
    auto s = mspitch::TestScores::withSibilants (3);
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto d = mspitch::detectSibilants (sig, t);
    REQUIRE (d.segments.size() >= 2);
    mspitch::NoteEdits e;
    CHECK (e.empty());
    e.setSibilantGain (d.segments[1], -6.0);
    CHECK_FALSE (e.empty());
    auto notes = mspitch::splitNotes (t);
    auto c = e.apply (t, notes, mspitch::Scale::twelveTet (6000.0));
    e.applySibilants (c, d, t.hopSeconds);
    CHECK (c.gainDb[(size_t) d.segments[1].firstFrame] == Catch::Approx (-6.0));
    CHECK (c.gainDb[(size_t) d.segments[0].firstFrame] == 0.0);
    auto back = mspitch::NoteEdits::fromJson (e.toJson());
    REQUIRE (back.has_value());
    CHECK (back->sibilantGain (d.segments[1]) == Catch::Approx (-6.0));
    e.setSibilantGain (d.segments[1], 0.0);
    CHECK (e.empty());
    const auto prot = mspitch::NoteEdits::protectedFrames (d, t.frames.size(), t.hopSeconds);
    CHECK (prot[(size_t) d.segments[0].firstFrame]);
}
