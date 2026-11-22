// Match to Reference: the engine on synthetic voices with known answers
#include <catch_amalgamated.hpp>
#include "maxdsp/vocal/Notes.h"
#include "maxdsp/vocal/PYin.h"
#include "maxdsp/vocal/Rebuild.h"
#include "maxdsp/vocal/Synth.h"
#include "maxdsp/vocal/VocalMatch.h"
#include <cmath>
#include <random>

using namespace maxdsp::vocal;

namespace
{
    // a melody in C major (A4 = 440); `offset(i)` = cents added to note i of the vocal; the vocal is another voice,
    // 40 ms late and 5 % slower
    struct Duo { Signal ref, vocal; std::vector<double> refCents; };

    Duo duo (const std::function<double (int)>& offset, double octave = 0.0)
    {
        static const int melody[] = { 60, 62, 64, 65, 67, 65, 64, 62, 64, 67, 69, 67, 65, 64, 62, 60 };
        SynthScore r, v;
        r.formantShift = 1.0; v.formantShift = octave < 0 ? 0.88 : 1.08; v.tilt = 1.1;
        r.seed = 3; v.seed = 4;
        Duo d;
        double t = 0.3;
        for (int i = 0; i < 16; ++i)
        {
            const double dur = (i % 4 == 3) ? 0.7 : 0.35;
            SynthNote n; n.start = t; n.duration = dur; n.cents = melody[i] * 100.0; n.vowel = i % 5;
            n.vibratoDepth = dur > 0.5 ? 25 : 0;
            r.notes.push_back (n);
            d.refCents.push_back (n.cents);
            SynthNote m = n;
            m.start = 0.34 + (t - 0.3) * 1.05; m.duration = dur * 1.05;
            m.cents = n.cents + octave + offset (i);
            m.vibratoDepth = dur > 0.5 ? 35 : 0;
            v.notes.push_back (m);
            t += dur + (i % 4 == 3 ? 0.45 : 0.0);
        }
        d.ref = synthesize (r);
        d.vocal = synthesize (v);
        return d;
    }

    double movedNotes (const MatchAnalysis& a, double moreThan)
    {
        int c = 0;
        for (auto& n : a.notes) if (std::abs (n.shiftCents()) > moreThan) ++c;
        return c;
    }
}

TEST_CASE ("match: a vocal already in tune is left alone")
{
    auto d = duo ([] (int) { return 0.0; });
    auto a = analyseMatch (d.vocal, d.ref);
    REQUIRE (a.notes.size() >= 12);
    CHECK (movedNotes (a, 10.0) <= 1);
    CHECK (a.keyName() == "C major");
    CHECK (std::abs (a.tuningCents) < 5.0);
}

TEST_CASE ("match: out-of-tune notes go to the reference, the vibrato stays")
{
    auto d = duo ([] (int i) { return (i % 2 ? 1.0 : -1.0) * (30.0 + 5.0 * (i % 4)); });
    auto a = analyseMatch (d.vocal, d.ref);
    MatchSettings s; s.amount = 1.0;
    decideMatch (a, s);
    int tuned = 0;
    for (auto& n : a.notes) if (n.decision == MatchDecision::tuned) ++tuned;
    CHECK (tuned >= (int) a.notes.size() * 3 / 4);
    // after the render the notes are within 10 cents of the reference (measured with pYIN on the result)
    const auto out = renderMatch (d.vocal, a, s);
    const auto t = PYin().analyse (out);
    double err = 0; int cnt = 0;
    for (auto& n : a.notes)
    {
        if (n.decision != MatchDecision::tuned) continue;
        std::vector<double> c;
        const int len = n.note.lastFrame - n.note.firstFrame;
        for (int k = n.note.firstFrame + len / 4; k <= n.note.lastFrame - len / 4 && k < (int) t.frames.size(); ++k)
            if (t.frames[(size_t) k].voiced) c.push_back (t.frames[(size_t) k].cents);
        if (c.empty()) continue;
        std::nth_element (c.begin(), c.begin() + (long) c.size() / 2, c.end());
        err += std::abs (c[c.size() / 2] - n.refCents); ++cnt;
    }
    REQUIRE (cnt > 0);
    CHECK (err / cnt < 10.0);
}

TEST_CASE ("match: a harmony line is not pulled onto the melody")
{
    // the whole take a major third (4 semitones) up, with small mistakes
    auto d = duo ([] (int i) { return 400.0 + (i % 3 - 1) * 15.0; });
    auto a = analyseMatch (d.vocal, d.ref);
    int pulled = 0;
    for (auto& n : a.notes) if (n.decision == MatchDecision::tuned && std::abs (n.shiftCents()) > 150) ++pulled;
    CHECK (pulled <= 1);
}

TEST_CASE ("match: another note held on purpose stays")
{
    // notes 5 and 10 sung 3 semitones away, steady and in tune
    auto d = duo ([] (int i) { return i == 5 || i == 10 ? 300.0 : (i % 2 ? 25.0 : -25.0); });
    auto a = analyseMatch (d.vocal, d.ref);
    int keptOwn = 0, own = 0;
    for (auto& n : a.notes)
        if (std::abs (n.userCents - n.refCents) > 200)
        {
            ++own;
            if (std::abs (n.shiftCents()) < 50) ++keptOwn;
        }
    CHECK (own >= 2);
    CHECK (keptOwn == own);
}

TEST_CASE ("match: a singer an octave lower is matched in their own octave")
{
    auto d = duo ([] (int i) { return i % 2 ? 35.0 : -35.0; }, -1200.0);
    auto a = analyseMatch (d.vocal, d.ref);
    CHECK (a.octaveCents == -1200.0);
    for (auto& n : a.notes) CHECK (std::abs (n.shiftCents()) < 100.0);
}

TEST_CASE ("match: a note switched by hand")
{
    auto d = duo ([] (int i) { return i % 2 ? 40.0 : -40.0; });
    auto a = analyseMatch (d.vocal, d.ref);
    MatchSettings s;
    REQUIRE (! a.notes.empty());
    int i = 0;
    while (i < (int) a.notes.size() && a.notes[(size_t) i].decision != MatchDecision::tuned) ++i;
    REQUIRE (i < (int) a.notes.size());
    toggleMatchNote (a, i, s);
    CHECK (a.notes[(size_t) i].decision == MatchDecision::kept);
    CHECK (a.notes[(size_t) i].shiftCents() == 0.0);
    decideMatch (a, s);                       // the hand choice survives a settings change
    CHECK (a.notes[(size_t) i].decision == MatchDecision::kept);
    toggleMatchNote (a, i, s);
    CHECK (a.notes[(size_t) i].decision == MatchDecision::tuned);
}

TEST_CASE ("match: timing - late note starts move to the reference's, the length stays")
{
    static const int melody[] = { 60, 62, 64, 65, 67, 65, 64, 62, 64, 67, 69, 67 };
    SynthScore r, v;
    v.formantShift = 1.08; v.seed = 9;
    double t = 0.3;
    for (int i = 0; i < 12; ++i)
    {
        const double dur = i % 4 == 3 ? 0.6 : 0.3;
        SynthNote n; n.start = t; n.duration = dur; n.cents = melody[i] * 100.0; n.vowel = i % 5;
        r.notes.push_back (n);
        SynthNote m = n; m.start = t + (i % 2 ? 0.07 : 0.05); m.duration = dur - 0.04;    // 50..70 ms late
        v.notes.push_back (m);
        t += dur + (i % 4 == 3 ? 0.4 : 0.0);
    }
    const auto rs = synthesize (r), vs = synthesize (v);
    auto a = analyseMatch (vs, rs);
    a.refStartInVocal = 0.0;
    MatchSettings s; s.amount = 0.0; s.steady = 0.0; s.tuneOwnNotes = false; s.nola = 0.0;   // timing only
    s.expression = 0.0; s.expressionPitch = 0.0;
    s.timing = 0;
    CHECK (renderMatch (vs, a, s).samples == vs.samples);     // off: the input bit for bit
    s.timing = 2;
    const auto anchors = matchTiming (a, s, vs.durationSeconds());
    CHECK (anchors.size() >= 8);
    const auto out = renderMatch (vs, a, s);
    CHECK (out.samples.size() == vs.samples.size());
    const auto notes = splitNotes (PYin().analyse (out));
    double before = 0, after = 0; int c = 0;
    for (auto& an : anchors)
    {
        double best = 1e9, got = 0;
        for (auto& n : notes) if (std::abs (n.start - an.to) < best) { best = std::abs (n.start - an.to); got = n.start; }
        if (best > 0.06) continue;
        before += std::abs (an.from - an.refStart); after += std::abs (got - an.refStart); ++c;
    }
    REQUIRE (c >= 6);
    CHECK (after / c < 0.5 * before / c);
    s.timing = 1;                              // gentle: about half way
    for (auto& an : matchTiming (a, s, vs.durationSeconds())) CHECK (std::abs (an.to - an.from) <= std::abs (an.refStart - an.from) * 0.5 + 1e-6);
}

TEST_CASE ("match: the song's scale is learned in cents - a quarter-tone degree (a Rast-like mode) is kept")
{
    // C D E-half-flat F G A Bb: the third sits 350 c above C, between the semitones
    static const double deg[] = { 0, 200, 350, 500, 700, 900, 1000 };
    static const int order[] = { 0, 1, 2, 3, 4, 3, 2, 1, 0, 2, 4, 5, 6, 5, 4, 2, 3, 2, 1, 0, 4, 2, 1, 0 };
    SynthScore r, v; r.seed = 3; v.seed = 4; v.formantShift = 1.08;
    double t = 0.3;
    for (int i : order)
    {
        SynthNote n; n.start = t; n.duration = 0.45; n.cents = 6000.0 + deg[i]; n.vowel = i % 5;
        r.notes.push_back (n);
        SynthNote m = n; m.cents += (i == 2 ? -25.0 : 10.0);       // the vocal sings the neutral third a little low
        v.notes.push_back (m);
        t += 0.55;
    }
    const auto a = analyseMatch (synthesize (v), synthesize (r));
    REQUIRE (a.scaleLearned);
    bool neutral = false, semitoneThird = false;
    for (double d : a.degrees)
    {
        if (std::abs (std::remainder (d - 350.0, 1200.0)) < 12.0) neutral = true;
        if (std::abs (std::remainder (d - 300.0, 1200.0)) < 12.0 || std::abs (std::remainder (d - 400.0, 1200.0)) < 12.0) semitoneThird = true;
    }
    CHECK (neutral);
    CHECK_FALSE (semitoneThird);
    // a note of the vocal on the neutral third goes to it, not to a semitone
    for (auto& n : a.notes)
        if (std::abs (std::remainder (n.userCents - 6325.0, 1200.0)) < 15.0)
        {
            CHECK (std::abs (n.harmonyCents - 6350.0) < 12.0);
            CHECK (std::abs (n.ownCents - 6350.0) < 12.0);
        }
}

TEST_CASE ("match: a note sung its own way is never moved more than a semitone to reach a degree of a sparse scale")
{
    // a pentatonic reference (C D E G A); the vocal holds F# + 40 c between E and G, on purpose
    static const double deg[] = { 0, 200, 400, 700, 900 };
    static const int order[] = { 0, 1, 2, 3, 4, 3, 2, 1, 0, 2, 4, 3, 1, 0, 2, 3, 4, 2, 1, 0 };
    SynthScore r, v; r.seed = 3; v.seed = 4; v.formantShift = 1.08;
    double t = 0.3;
    for (int k = 0; k < 20; ++k)
    {
        const int i = order[k];
        SynthNote n; n.start = t; n.duration = 0.45; n.cents = 6000.0 + deg[i]; n.vowel = i % 5;
        r.notes.push_back (n);
        SynthNote m = n; if (k == 10) m.cents = 6640.0;
        v.notes.push_back (m);
        t += 0.55;
    }
    const auto a = analyseMatch (synthesize (v), synthesize (r));
    for (auto& n : a.notes) CHECK (std::abs (n.ownCents - n.userCents) <= 100.0);
}

TEST_CASE ("match: a vocal sung a semitone lower keeps its own key, or moves into the reference's when asked")
{
    // the whole vocal 100 c below the reference (another key, the user's second song), some notes 30 c off on top
    auto d = duo ([] (int i) { return -100.0 + ((i % 3 == 0) ? 30.0 : 0.0); });
    auto a = analyseMatch (d.vocal, d.ref);
    REQUIRE (a.notes.size() >= 12);
    CHECK (a.keyShiftCents == Catch::Approx (-100.0));
    CHECK (a.keyName() == "B major");                      // C major moved a semitone down
    MatchSettings s;
    decideMatch (a, s);
    // its own key: every tuned note lands on the reference's note moved down by 100 c (not on the reference's own)
    int onKey = 0, total = 0;
    for (auto& n : a.notes)
    {
        if (n.decision != MatchDecision::tuned && n.decision != MatchDecision::inTune) continue;
        ++total;
        const double off = std::remainder (n.targetCents - a.tuningCents, 100.0);
        if (std::abs (off) < 12.0 && std::abs (std::remainder (n.targetCents - (n.refCents), 1200.0)) < 15.0) ++onKey;
    }
    REQUIRE (total >= 8);
    CHECK (onKey >= total - 1);
    // asked for the reference's key: the whole edit moves up by 100 c more
    MatchSettings up = s; up.toReferenceKey = true;
    const auto e0 = matchEdit (a, s), e1 = matchEdit (a, up);
    REQUIRE (e0.shiftCents.size() == e1.shiftCents.size());
    double diff = 0; int n = 0;
    for (size_t k = 0; k < e0.shiftCents.size(); ++k) if (a.user.frames[k].voiced) { diff += e1.shiftCents[k] - e0.shiftCents[k]; ++n; }
    REQUIRE (n > 0);
    CHECK (diff / n == Catch::Approx (100.0).margin (0.5));
}

TEST_CASE ("match: a singer who is just flat stays in the reference's key")
{
    // 45 c flat everywhere: not another key - the notes are tuned up
    auto d = duo ([] (int) { return -45.0; });
    auto a = analyseMatch (d.vocal, d.ref);
    CHECK (a.keyShiftCents == 0.0);
    CHECK (a.keyName() == "C major");
}

TEST_CASE ("match: a neural pitch track replaces ours where both hear a voice, ours stays on a sure octave slip")
{
    F0Track t; t.hopSeconds = 0.005;
    for (int k = 0; k < 400; ++k)
    {
        F0Frame f; f.time = k * 0.005; f.voiced = k >= 100 && k < 300; f.cents = f.voiced ? 6900.0 : 0.0; f.hz = f.voiced ? 440.0 : 0.0; f.confidence = 0.9;
        t.frames.push_back (f);
    }
    std::vector<double> hz (200, 0.0);
    for (int i = 0; i < 200; ++i) hz[(size_t) i] = i < 120 ? 440.0 * std::pow (2.0, 10.0 / 1200.0) : 880.0;      // +10 c, then an octave up
    int changed = 0;
    const auto m = withNeuralPitch (t, hz, 0.01, &changed);
    CHECK (m.frames[150].cents == Catch::Approx (6910.0).margin (0.5));     // the neural pitch
    CHECK (m.frames[260].cents == Catch::Approx (6900.0));                  // an octave apart and ours is sure: ours
    CHECK_FALSE (m.frames[50].voiced);                                      // the voicing stays ours
}

TEST_CASE ("match: a harmony a third above for the whole song is not taken for another key")
{
    // the melody's notes (C major) each moved to the scale's note two steps up: +300 or +400 c (independent test, 2026-11-10)
    static const int melody[] = { 60, 62, 64, 65, 67, 65, 64, 62, 64, 67, 69, 67, 65, 64, 62, 60 };
    static const int scale[] = { 60, 62, 64, 65, 67, 69, 71, 72, 74, 76 };
    auto third = [] (int m) { for (int i = 0; i < 8; ++i) if (scale[i] == m) return (scale[i + 2] - m) * 100.0; return 400.0; };
    auto d = duo ([&] (int i) { return third (melody[i]); });
    auto a = analyseMatch (d.vocal, d.ref);
    CHECK (a.keyShiftCents == 0.0);
    CHECK (a.keyName() == "C major");
}

TEST_CASE ("rebuild: a timbre track changes only its frames, by its correction")
{
    // a steady harmonic tone at 220 Hz, 1 s; frames 80..120 (0.4-0.6 s) get +6 dB at every frequency
    Signal x; x.sampleRate = 48000.0; x.samples.resize (48000);
    for (size_t i = 0; i < x.samples.size(); ++i)
    {
        double v = 0; for (int h = 1; h <= 10; ++h) v += 0.05 / h * std::sin (2 * 3.141592653589793 * 220.0 * h * (double) i / 48000.0);
        x.samples[i] = (float) v;
    }
    PitchEdit e; e.hopSeconds = 0.005;
    const size_t K = 200; e.sourceHz.assign (K, 220.0); e.shiftCents.assign (K, 0.0);
    TimbreTrack t; t.mix.assign (K, 0.0f); t.db.assign (K, {});
    e.timbre = &t;
    HarmonicShifter::Params hp; hp.shiftResidual = false;
    HarmonicShifter c (hp);
    CHECK (c.render (x, e).samples == x.samples);                       // mix 0 everywhere: the input bit for bit
    for (size_t k = 80; k <= 120; ++k) { t.mix[k] = 1.0f; t.db[k].assign (321, 6.0f); }
    CHECK (t.correctionDb (100, 1000.0) == Catch::Approx (6.0f));
    CHECK (t.correctionDb (10, 1000.0) == 0.0f);
    const auto y = c.render (x, e);
    auto rms = [] (const Signal& s, double a, double b) { double q = 0; size_t n = 0;
        for (size_t i = (size_t) (a * 48000); i < (size_t) (b * 48000); ++i) { q += s.samples[i] * s.samples[i]; ++n; } return std::sqrt (q / n); };
    CHECK (20 * std::log10 (rms (y, 0.45, 0.55) / rms (x, 0.45, 0.55)) == Catch::Approx (6.0).margin (0.5));
    CHECK (20 * std::log10 (rms (y, 0.1, 0.3) / rms (x, 0.1, 0.3)) == Catch::Approx (0.0).margin (0.05));
}

TEST_CASE ("rebuild: a badly sung frame takes the timbre its sound has where it is sung well")
{
    // 8 s: 0.5 s segments of two sounds - "a" (bright: harmonics fall slowly) and "u" (dark: they fall fast); content
    // features say which sound each segment is. Segment 6 is an "a" sung dark and 1.5 semitones off (moved 150 c).
    const double sr = 48000.0, f0 = 220.0, seg = 0.5;
    Signal x; x.sampleRate = sr; x.samples.resize ((size_t) (8 * sr));
    auto isA = [] (int s) { return s % 2 == 0; };
    for (size_t i = 0; i < x.samples.size(); ++i)
    {
        const int s = (int) ((double) i / sr / seg);
        const bool bright = isA (s) && s != 6;
        const double f = s == 6 ? f0 * std::exp2 (-1.5 / 12) : f0;
        double v = 0;
        for (int h = 1; h <= 40; ++h) v += 0.05 * std::pow (bright ? 0.9 : 0.6, h - 1) * std::sin (2 * 3.141592653589793 * f * h * (double) i / sr);
        x.samples[i] = (float) v;
    }
    PitchEdit e; e.hopSeconds = 0.005;
    const size_t K = (size_t) (8.0 / e.hopSeconds);
    e.sourceHz.resize (K); e.shiftCents.assign (K, 0.0);
    for (size_t k = 0; k < K; ++k)
    {
        const int s = (int) ((double) k * e.hopSeconds / seg);
        e.sourceHz[k] = s == 6 ? f0 * std::exp2 (-1.5 / 12) : f0;
        if (s == 6) e.shiftCents[k] = 150.0;
    }
    ContentFeatures cf; cf.dim = 4; cf.frameSeconds = 0.02;
    const int rows = (int) (8.0 / cf.frameSeconds);
    std::mt19937 rng (3); std::normal_distribution<float> nz (0.0f, 0.05f);
    for (int r = 0; r < rows; ++r)
    {
        const int s = (int) (r * cf.frameSeconds / seg);
        const float a = isA (s) ? 1.0f : 0.0f;
        for (float v : { a, 1.0f - a, 0.0f, 0.0f }) cf.data.push_back (v + nz (rng));
    }
    RebuildReport rep;
    const auto t = buildTimbre (x, e, {}, cf, {}, &rep);
    CHECK (rep.rebuiltFrames > 50);
    // inside segment 6: full mix, and the correction lifts the highs (dark -> bright) by about what the bright sound has
    const size_t k = (size_t) (3.25 / e.hopSeconds);
    CHECK (t.mix[k] == Catch::Approx (1.0f));
    // the 4th harmonic against the 1st: bright vs dark is 3 x 20 log10 (0.9 / 0.6) = 10.6 dB more; the level is kept (the
    // bright sound's harmonics sum to 5.3 dB more, so the fundamental goes down by that)
    CHECK (t.correctionDb (k, 4 * f0) - t.correctionDb (k, f0) == Catch::Approx (3 * 20 * std::log10 (0.9 / 0.6)).margin (2.0));
    CHECK (t.correctionDb (k, f0) == Catch::Approx (-10 * std::log10 ((1 - 0.36) / (1 - 0.81) * 1.0)).margin (1.5));
    CHECK (t.correctionDb (k, 20 * f0) == Catch::Approx (15.0).margin (0.1));      // clipped at 15 dB
    // a well sung segment is left alone
    CHECK (t.mix[(size_t) (1.25 / e.hopSeconds)] == 0.0f);
}

TEST_CASE ("match: a note dragged by hand goes exactly there; the stretch render splices into the whole one")
{
    static const int melody[] = { 60, 62, 64, 65, 67, 65, 64, 62 };
    SynthScore r, v; v.formantShift = 1.06; v.seed = 4; v.breathDb = -60;
    double t = 0.3;
    for (int i = 0; i < 8; ++i)
    {
        SynthNote n; n.start = t; n.duration = 0.4; n.cents = melody[i] * 100.0; n.vowel = i % 5; n.vibratoDepth = 25;
        r.notes.push_back (n);
        SynthNote m = n; m.cents += (i % 2 ? 30.0 : -35.0); v.notes.push_back (m);
        t += i % 4 == 3 ? 0.8 : 0.45;                       // a pause after every 4th note
    }
    const auto rs = synthesize (r), vs = synthesize (v);
    auto a = analyseMatch (vs, rs);
    MatchSettings s; s.expression = 0.0; s.expressionPitch = 0.0;
    decideMatch (a, s);
    REQUIRE (a.notes.size() >= 6);
    const int i = 2;
    const double want = a.notes[(size_t) i].userCents + 200.0;
    setMatchNoteTarget (a, i, want, s);
    CHECK (a.notes[(size_t) i].targetCents == Catch::Approx (want));
    decideMatch (a, s);                                      // a control moves: the hand's note stays
    CHECK (a.notes[(size_t) i].targetCents == Catch::Approx (want));
    // the render: the note's middle 200 c higher than the original there
    const auto whole = renderMatch (vs, a, s);
    double from = -1;
    const auto& nt = a.notes[(size_t) i].note;
    const auto part = renderMatchRegion (vs, { vs }, a, s, nt.start, nt.end, &from);
    REQUIRE (from >= 0.0);
    REQUIRE (from <= nt.start);
    const size_t f0 = (size_t) std::lround (from * vs.sampleRate);
    double err = 0, ref = 0;
    for (size_t k = 0; k < part[0].samples.size() && f0 + k < whole.samples.size(); ++k)
    {
        const double d = part[0].samples[k] - whole.samples[f0 + k];
        err += d * d; ref += (double) whole.samples[f0 + k] * whole.samples[f0 + k];
    }
    CHECK (10 * std::log10 ((err + 1e-20) / (ref + 1e-20)) < -40.0);   // the same as the whole render there
    clearMatchNoteTarget (a, i, s);
    CHECK (std::isnan (a.notes[(size_t) i].manualCents));
    CHECK (std::abs (a.notes[(size_t) i].targetCents - want) > 100.0);
}

TEST_CASE ("voice: the reference takes the singer's timbre on the same sound")
{
    // two takes of "the same song": sounds "a" / "u" in turn (content features say which); the singer bright, the
    // reference dark - the track must lift the reference's highs on "a" frames by about the bright/dark difference
    const double sr = 48000.0, f0 = 220.0;
    auto take = [&] (double roll)
    {
        Signal x; x.sampleRate = sr; x.samples.resize ((size_t) (4 * sr));
        for (size_t i = 0; i < x.samples.size(); ++i)
        {
            double v = 0; for (int h = 1; h <= 30; ++h) v += 0.05 * std::pow (roll, h - 1) * std::sin (2 * 3.141592653589793 * f0 * h * (double) i / sr);
            x.samples[i] = (float) v;
        }
        return x;
    };
    const auto ref = take (0.6), sing = take (0.9);
    const size_t K = (size_t) (4.0 / 0.005);
    std::vector<double> hz (K, f0), conf (K, 0.95);
    ContentFeatures c; c.dim = 4; c.frameSeconds = 0.02;
    std::mt19937 rng (5); std::normal_distribution<float> nz (0.0f, 0.05f);
    for (int r = 0; r < 200; ++r) { const float a = (r / 25) % 2 == 0 ? 1.0f : 0.0f; for (float v : { a, 1.0f - a, 0.0f, 0.0f }) c.data.push_back (v + nz (rng)); }
    RebuildReport rep;
    const auto t = buildVoiceTimbre (ref, hz, c, sing, hz, conf, c, 0.005, {}, &rep);
    CHECK (rep.rebuiltFrames > K * 9 / 10);
    const size_t k = (size_t) (2.25 / 0.005);
    CHECK (t.mix[k] == Catch::Approx (1.0f));
    CHECK (t.correctionDb (k, 4 * f0) - t.correctionDb (k, f0) == Catch::Approx (3 * 20 * std::log10 (0.9 / 0.6)).margin (2.0));
}

TEST_CASE ("voice: the singer's pulse shape and breath (275)")
{
    // the reference: harmonics in sine phase and much breath; the singer: every 2nd harmonic a quarter turn on, little
    // breath. Rendered with the track, the reference's harmonics take the singer's relative phases and its breath goes down
    const double sr = 48000.0, f0 = 200.0, pi = 3.141592653589793;
    auto take = [&] (double turn, double breath, unsigned seed)
    {
        Signal x; x.sampleRate = sr; x.samples.resize ((size_t) (3 * sr));
        std::mt19937 rng (seed); std::normal_distribution<double> nz (0.0, 1.0);
        double lp = 0;
        for (size_t i = 0; i < x.samples.size(); ++i)
        {
            double v = 0; const double t = (double) i / sr;
            for (int h = 1; h <= 20; ++h) v += 0.1 / h * std::sin (2 * pi * f0 * h * t + (h % 2 == 0 ? turn : 0.0));
            lp = 0.7 * lp + 0.3 * nz (rng);
            x.samples[i] = (float) (v + breath * lp);
        }
        return x;
    };
    const auto ref = take (0.0, 0.03, 1), sing = take (pi / 2, 0.003, 2);
    const size_t K = (size_t) (3.0 / 0.005);
    std::vector<double> hz (K, f0), conf (K, 0.95);
    ContentFeatures c; c.dim = 2; c.frameSeconds = 0.02;
    for (int r = 0; r < 150; ++r) { c.data.push_back (1.0f + 0.01f * (float) (r % 7)); c.data.push_back (0.01f * (float) (r % 5)); }
    const auto t = buildVoiceTimbre (ref, hz, c, sing, hz, conf, c, 0.005);
    REQUIRE (t.residualToo);
    CHECK (t.residualDb < -6.0f);
    PitchEdit e; e.hopSeconds = 0.005; e.sourceHz = hz; e.shiftCents.assign (K, 0.0); e.timbre = &t;
    HarmonicShifter hs; const auto out = hs.render (ref, e);
    // the relative phase of harmonic 2 (against 2 x the fundamental's) in the middle
    std::vector<double> a, p;
    const long mid = (long) (1.5 * sr);
    auto rel2 = [&] (const Signal& x) { harmonicFrame (x.samples, sr, mid, f0, 3.0, 16000.0, a, p); return std::remainder (p[1] - 2 * p[0], 2 * pi); };
    const double want = rel2 (sing), had = rel2 (ref), got = rel2 (out);
    CHECK (std::abs (std::remainder (got - want, 2 * pi)) < 0.3);
    CHECK (std::abs (std::remainder (had - want, 2 * pi)) > 1.0);
    // the breath: what the harmonics leave in the middle second, against the reference's
    auto resid = [&] (const Signal& x)
    {
        double e2 = 0, s2 = 0;
        for (long c0 = (long) sr; c0 < (long) (2 * sr); c0 += 2400)
        {
            harmonicFrame (x.samples, sr, c0, f0, 3.0, 16000.0, a, p);
            for (long n = -100; n <= 100; ++n)
            {
                double y = 0; for (size_t h = 0; h < a.size(); ++h) y += a[h] * std::cos (p[h] + 2 * pi * (double) (h + 1) * f0 / sr * (double) n);
                const double v = x.samples[(size_t) (c0 + n)]; e2 += (v - y) * (v - y); s2 += v * v;
            }
        }
        return 10 * std::log10 (e2 / s2);
    };
    CHECK (resid (out) < resid (ref) - 6.0);
}

TEST_CASE ("engine C: where the tracker's voicing ends before the voice does, the change fades out (v14)")
{
    // a steady voice-like tone for 0.6 s; the edit calls it voiced only up to 0.3 s and moves it +60 c there
    const double sr = 48000.0, f0 = 180.0, pi = 3.141592653589793;
    Signal x; x.sampleRate = sr; x.samples.resize ((size_t) (0.6 * sr));
    for (size_t i = 0; i < x.samples.size(); ++i)
    {
        double s = 0;
        for (int h = 1; h <= 12; ++h) s += std::sin (2 * pi * h * f0 * (double) i / sr + 0.3 * h) / h;
        x.samples[i] = (float) (0.2 * s);
    }
    PitchEdit e; e.hopSeconds = 0.005;
    const size_t K = (size_t) (0.6 / e.hopSeconds);
    e.sourceHz.assign (K, 0.0); e.shiftCents.assign (K, 0.0);
    for (size_t k = 0; k < K / 2; ++k) { e.sourceHz[k] = f0; e.shiftCents[k] = 60.0; }
    auto step = [&] (const HarmonicShifter::Params& p)
    {
        const Signal y = HarmonicShifter (p).render (x, e);
        // the energy far above the tone's top harmonic (2.3 kHz) within 30 ms of the edge: the tone has none there, a
        // click has. Taken with a fourth difference (x 0.007 at 2.2 kHz, x 1 and more from 8 kHz up).
        const long c = (long) (0.3 * sr), w = (long) (0.03 * sr);
        double worst = 0;
        for (long i = c - w; i < c + w; ++i)
        {
            auto v = [&] (long j) { return (double) y.samples[(size_t) j]; };
            const double d4 = v (i + 2) - 4 * v (i + 1) + 6 * v (i) - 4 * v (i - 1) + v (i - 2);
            worst += d4 * d4;
        }
        // far past the edge: the input bit for bit
        for (long i = c + (long) (0.06 * sr); i < (long) x.samples.size(); ++i) REQUIRE (y.samples[(size_t) i] == x.samples[(size_t) i]);
        return worst;
    };
    HarmonicShifter::Params old; old.edgeHops = 0; old.fadeEdges = false;
    const double before = step (old), now = step (HarmonicShifter::Params());
    INFO ("energy above the tone at the edge: before " << before << ", now " << now);
    CHECK (now < 0.1 * before);
}

TEST_CASE ("match: one sung note over two of the reference's takes the one the singer is on (v14)")
{
    // the reference sings E for 0.6 s then F for 0.3 s; the singer holds one long F, 20 c flat, over both. The median
    // of the reference over the note is E: without the rule the note is tuned a semitone down, away from its F
    static const int melody[] = { 60, 62, 64, 65, 67, 65, 64, 62, 64, 67, 69, 67, 65, 64, 62, 60 };
    SynthScore r, v;
    r.formantShift = 1.0; v.formantShift = 1.08; v.tilt = 1.1; r.seed = 3; v.seed = 4;
    double t = 0.3, longStart = 0, longEnd = 0;
    for (int i = 0; i < 16; ++i)
    {
        const bool pair = i == 4 || i == 5;
        const double dur = i == 4 ? 0.6 : i == 5 ? 0.3 : (i % 4 == 3) ? 0.7 : 0.35;
        SynthNote n; n.start = t; n.duration = dur; n.cents = (i == 4 ? 64 : i == 5 ? 65 : melody[i]) * 100.0; n.vowel = pair ? 1 : i % 5;
        r.notes.push_back (n);
        if (i == 4) { SynthNote m = n; m.duration = 0.9; m.cents = 6500.0 - 20.0; v.notes.push_back (m); longStart = t; longEnd = t + 0.9; }
        else if (i != 5) v.notes.push_back (n);
        t += dur + (i % 4 == 3 ? 0.45 : 0.0);
    }
    const Signal ref = synthesize (r), vocal = synthesize (v);
    auto target = [&]
    {
        auto a = analyseMatch (vocal, ref);
        MatchSettings s;
        decideMatch (a, s);
        double best = std::nan (""), len = 0;
        for (auto& n : a.notes)
        {
            const double ov = std::min (n.note.end, longEnd) - std::max (n.note.start, longStart);
            if (ov > len) { len = ov; best = n.targetCents; }
        }
        REQUIRE (len > 0.5);
        return best;
    };
    const double now = target();
    INFO ("the long note's target " << now);
    CHECK (std::abs (now - 6500.0) < 15.0);
}

TEST_CASE ("match: where the reference is silent the note is cleaned by the song's key; with no reference the key is the vocal's own (v14)")
{
    // the melody in C major, every third note of the vocal 30 c sharp
    auto d = duo ([] (int i) { return i % 3 == 0 ? 30.0 : 0.0; });
    // (1) the reference silent from 7.2 s on (over 5 s of its voice are left): the notes there have no reference
    Signal half = d.ref;
    for (size_t i = (size_t) (7.2 * half.sampleRate); i < half.samples.size(); ++i) half.samples[i] = 0.0f;
    {
        auto a = analyseMatch (d.vocal, half);
        CHECK_FALSE (a.keyFromVocal);
        MatchSettings s;
        decideMatch (a, s);
        int none = 0, moved = 0, onGrid = 0;
        for (auto& n : a.notes)
        {
            if (n.decision != MatchDecision::noReference || n.note.end - n.note.start < 0.15) continue;
            ++none;
            if (std::abs (n.targetCents - n.userCents) > 15.0) ++moved;
            if (std::abs (std::remainder (n.targetCents - a.tuningCents, 100.0)) < 10.0) ++onGrid;
        }
        INFO ("notes without a reference " << none << ", moved " << moved << ", on the scale " << onGrid);
        REQUIRE (none >= 2);
        CHECK (moved >= 1);                 // the sharp ones among them
        CHECK (onGrid == none);
        s.tuneByKey = false;                // off: they stay as sung
        decideMatch (a, s);
        for (auto& n : a.notes) if (n.decision == MatchDecision::noReference) CHECK (n.targetCents == n.userCents);
    }
    // (2) no reference at all (silence): the key is found on the vocal itself and every held note lands on its scale
    {
        Signal none = d.ref;
        std::fill (none.samples.begin(), none.samples.end(), 0.0f);
        auto a = analyseMatch (d.vocal, none);
        CHECK (a.keyFromVocal);
        CHECK (a.keyName() == "C major");
        MatchSettings s;
        decideMatch (a, s);
        int held = 0, onGrid = 0;
        for (auto& n : a.notes)
        {
            if (n.note.end - n.note.start < 0.15) continue;
            ++held;
            if (std::abs (std::remainder (n.targetCents - a.tuningCents, 100.0)) < 10.0) ++onGrid;
        }
        INFO ("held notes " << held << ", on the scale " << onGrid << ", tuning " << a.tuningCents);
        REQUIRE (held >= 10);
        CHECK (onGrid >= held - 1);
        CHECK (std::abs (a.tuningCents) < 15.0);       // (a third of the notes are 30 c sharp: the tuning leans a little)
    }
}

TEST_CASE ("match: with no reference the backing track's tuning is the grid - a vocal 25 c sharp all through is brought down (v14)")
{
    auto d = duo ([] (int) { return 25.0; });
    Signal none = d.ref;
    std::fill (none.samples.begin(), none.samples.end(), 0.0f);
    auto offGrid = [] (MatchAnalysis& a)
    {
        MatchSettings s;
        decideMatch (a, s);
        double sum = 0; int n = 0;
        for (auto& m : a.notes) if (m.note.end - m.note.start >= 0.15) { sum += std::remainder (m.targetCents, 100.0); ++n; }      // against A = 440
        REQUIRE (n >= 10);
        return sum / n;
    };
    // by itself the vocal is its own measure: it stays where it is, 25 c sharp
    auto alone = analyseMatch (d.vocal, none);
    CHECK (alone.keyFromVocal);
    CHECK (offGrid (alone) == Catch::Approx (25.0).margin (6.0));
    // told the track's tuning (A = 440) and key: the notes go onto the track's pitch
    MatchExtras ex;
    ex.song.valid = true; ex.song.root = 0; ex.song.minor = false; ex.song.tuningCents = 0.0; ex.song.confidence = 0.4;
    auto withSong = analyseMatch (d.vocal, none, {}, ex);
    CHECK (withSong.keyFromSong);
    CHECK (withSong.keyName() == "C major");
    CHECK (std::abs (withSong.tuningCents) < 1e-9);
    CHECK (offGrid (withSong) == Catch::Approx (0.0).margin (4.0));
    // a finder that is not sure gives its tuning only: the key stays the vocal's own
    ex.song.root = 7; ex.song.confidence = 0.05;
    auto unsure = analyseMatch (d.vocal, none, {}, ex);
    CHECK_FALSE (unsure.keyFromSong);
    CHECK (unsure.keyName() == "C major");
}
