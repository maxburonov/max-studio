#include <catch_amalgamated.hpp>
#include "mspitch/edit/NoteEdits.h"
#include "mspitch/core/Synth.h"
#include <cmath>
using Catch::Approx;

namespace
{
    struct Fixture
    {
        mspitch::SynthScore score = mspitch::TestScores::vibrato();
        mspitch::F0Track track = mspitch::PYin().analyse (mspitch::synthesize (score));
        std::vector<mspitch::Note> notes = mspitch::splitNotes (track);
        mspitch::Scale scale = mspitch::Scale::twelveTet (6000.0);
    };
    double meanIn (const std::vector<double>& c, const mspitch::Note& n)
    {
        double s = 0; int k = 0;
        for (int f = n.firstFrame + 20; f <= n.lastFrame - 20; ++f) if (c[(size_t) f] != 0.0) { s += c[(size_t) f]; ++k; }
        return k ? s / k : 0.0;
    }
    double swing (const std::vector<double>& c, const mspitch::Note& n)       // peak-to-peak in the note's middle
    {
        double lo = 1e9, hi = -1e9;
        for (int f = n.firstFrame + 60; f <= n.lastFrame - 20; ++f) if (c[(size_t) f] != 0.0) { lo = std::min (lo, c[(size_t) f]); hi = std::max (hi, c[(size_t) f]); }
        return hi - lo;
    }
}

TEST_CASE ("untouched notes keep the original curve exactly", "[edit]")
{
    Fixture x;
    mspitch::NoteEdits e;
    auto c = e.apply (x.track, x.notes, x.scale);
    for (size_t f = 0; f < c.shift.size(); ++f) CHECK (c.shift[f] == 0.0);
}

TEST_CASE ("a shift moves the centre and keeps the vibrato", "[edit]")
{
    Fixture x;
    REQUIRE (x.notes.size() >= 3);
    mspitch::NoteEdits e;
    mspitch::NoteEdit ne; ne.firstFrame = x.notes[1].firstFrame; ne.shiftCents = 137.0;
    e.set (ne);
    auto c = e.apply (x.track, x.notes, x.scale);
    std::vector<double> orig (x.track.frames.size(), 0.0);
    for (size_t f = 0; f < orig.size(); ++f) if (x.track.frames[f].voiced) orig[f] = x.track.frames[f].cents;
    CHECK (meanIn (c.cents, x.notes[1]) - meanIn (orig, x.notes[1]) == Approx (137.0).margin (1.0));
    CHECK (swing (c.cents, x.notes[1]) == Approx (swing (orig, x.notes[1])).margin (2.0));
    CHECK (meanIn (c.cents, x.notes[0]) == Approx (meanIn (orig, x.notes[0])).margin (0.01));     // the others stay
}

TEST_CASE ("ornament preserve scales the vibrato, drift preserve flattens the slow part", "[edit]")
{
    Fixture x;
    mspitch::NoteEdits e;
    mspitch::NoteEdit ne; ne.firstFrame = x.notes[2].firstFrame; ne.ornamentPreserve = 0.0;      // 100 cents deep vibrato -> flat
    e.set (ne);
    auto c = e.apply (x.track, x.notes, x.scale);
    std::vector<double> orig (x.track.frames.size(), 0.0);
    for (size_t f = 0; f < orig.size(); ++f) if (x.track.frames[f].voiced) orig[f] = x.track.frames[f].cents;
    INFO ("swing before " << swing (orig, x.notes[2]) << " after " << swing (c.cents, x.notes[2]));
    CHECK (swing (c.cents, x.notes[2]) < 0.35 * swing (orig, x.notes[2]));      // the moving average leaves some
    ne.ornamentPreserve = 2.0; e.set (ne);
    auto d = e.apply (x.track, x.notes, x.scale);
    CHECK (swing (d.cents, x.notes[2]) > 1.6 * swing (orig, x.notes[2]));
}

TEST_CASE ("centre correction pulls to the nearest scale centre", "[edit]")
{
    mspitch::SynthScore s; s.name = "off"; s.notes = { mspitch::SynthNote{ 0.1, 0.6, 6927.0 } };      // A4 +27
    auto track = mspitch::PYin().analyse (mspitch::synthesize (s));
    auto notes = mspitch::splitNotes (track);
    REQUIRE (notes.size() == 1);
    auto scale = mspitch::Scale::twelveTet (6000.0);
    mspitch::NoteEdits e;
    e.correctPitch (notes, 1.0, 1.0);
    CHECK (e.editedCentre (notes[0], scale) == Approx (6900.0).margin (0.01));
    e.correctPitch (notes, 0.5, 1.0);
    CHECK (e.editedCentre (notes[0], scale) == Approx (6913.5).margin (0.6));
    // a microtonal scale: the centre is its own (6950 here), not 12-TET
    mspitch::Scale q; q.rootCents = 6000; q.degrees = { { "a", 0 }, { "b", 950 } };
    e.correctPitch (notes, 1.0, 1.0);
    CHECK (e.editedCentre (notes[0], q) == Approx (6950.0).margin (0.01));
}

TEST_CASE ("uncertain notes are not corrected automatically", "[edit]")
{
    mspitch::Note sure, unsure;
    sure.firstFrame = 0; sure.lastFrame = 10; sure.centreCents = 6927; sure.confidence = 0.9;
    unsure.firstFrame = 20; unsure.lastFrame = 30; unsure.centreCents = 6927; unsure.confidence = 0.1;
    mspitch::NoteEdits e;
    e.correctPitch ({ sure, unsure }, 1.0, 1.0);
    CHECK_FALSE (e.get (sure).isIdentity());
    CHECK (e.get (unsure).isIdentity());
}

TEST_CASE ("a legato boundary fades instead of jumping", "[edit]")
{
    auto s = mspitch::TestScores::portamento();
    auto track = mspitch::PYin().analyse (mspitch::synthesize (s));
    auto notes = mspitch::splitNotes (track);
    REQUIRE (notes.size() >= 2);
    mspitch::NoteEdits e;
    mspitch::NoteEdit ne; ne.firstFrame = notes[1].firstFrame; ne.shiftCents = -200.0;
    e.set (ne);
    auto c = e.apply (track, notes, mspitch::Scale::twelveTet());
    double maxStep = 0;
    for (int f = notes[0].lastFrame - 15; f <= notes[1].firstFrame + 15; ++f)
        maxStep = std::max (maxStep, std::abs (c.shift[(size_t) f + 1] - c.shift[(size_t) f]));
    CHECK (maxStep < 60.0);         // 200 cents spread over the 30 ms join, not one step
}

TEST_CASE ("edits round-trip through JSON and undo / redo", "[edit]")
{
    mspitch::NoteEdits e;
    mspitch::NoteEdit a; a.firstFrame = 12; a.shiftCents = 33.5; a.ornamentPreserve = 0.4; a.gainDb = -2;
    e.set (a);
    auto back = mspitch::NoteEdits::fromJson (e.toJson());
    REQUIRE (back.has_value());
    REQUIRE (back->edits.size() == 1);
    CHECK (back->edits[0].shiftCents == Approx (33.5));
    CHECK (back->edits[0].ornamentPreserve == Approx (0.4));
    mspitch::EditHistory h;
    mspitch::NoteEdits now = e;
    h.push (now);
    mspitch::NoteEdit b = a; b.shiftCents = 100; now.set (b);
    CHECK (h.canUndo());
    now = h.undo (now);
    CHECK (now.edits[0].shiftCents == Approx (33.5));
    now = h.redo (now);
    CHECK (now.edits[0].shiftCents == Approx (100.0));
    a.shiftCents = 0; a.ornamentPreserve = 1; a.gainDb = 0;     // back to identity: dropped
    now.set (a);
    CHECK (now.empty());
}

// ---- transitions between touching notes (the user: "a note moved far must not sound robotic in the middle")
namespace
{
    struct Legato
    {
        mspitch::SynthScore score = mspitch::TestScores::portamento();
        mspitch::F0Track track = mspitch::PYin().analyse (mspitch::synthesize (score));
        std::vector<mspitch::Note> notes = mspitch::splitNotes (track);
        mspitch::Scale scale = mspitch::Scale::twelveTet (6000.0);
        // the first touching pair
        size_t pair() const
        {
            for (size_t i = 0; i + 1 < notes.size(); ++i)
                if (notes[i + 1].firstFrame - notes[i].lastFrame <= 2) return i;
            return notes.size();
        }
    };
    struct Glide { double peakCentsPerMs = 0, seconds = 0; int changedOutside = 0; };
    // the glide from note a to note b in an edited curve: its steepest step and how long 10% -> 90% takes
    Glide measure (const Legato& x, const mspitch::EditedCurve& c, size_t i, const mspitch::NoteEdits& e)
    {
        Glide g;
        const auto& a = x.notes[i]; const auto& b = x.notes[i + 1];
        const double na = e.editedCentre (a, x.scale), nb = e.editedCentre (b, x.scale);
        const int lo = a.firstFrame + (a.lastFrame - a.firstFrame) / 2, hi = b.firstFrame + (b.lastFrame - b.firstFrame) / 2;
        int f10 = -1, f90 = -1;
        for (int f = lo; f < hi; ++f)
        {
            g.peakCentsPerMs = std::max (g.peakCentsPerMs, std::abs (c.cents[(size_t) f + 1] - c.cents[(size_t) f]) / (x.track.hopSeconds * 1000.0));
            const double u = (c.cents[(size_t) f] - na) / (nb - na);
            if (f10 < 0 && u > 0.1) f10 = f;
            if (u > 0.9 && f90 < 0) f90 = f;
        }
        g.seconds = (f90 - f10) * x.track.hopSeconds;
        return g;
    }
}

TEST_CASE ("a note moved far glides into place: no step in the middle", "[edit][transition]")
{
    Legato x;
    const size_t i = x.pair();
    REQUIRE (i < x.notes.size());
    const double sungInterval = x.notes[i + 1].centreCents - x.notes[i].centreCents;
    mspitch::NoteEdits none;
    const auto sung = measure (x, none.apply (x.track, x.notes, x.scale), i, none);
    for (double move : { 300.0, 700.0, 1200.0 })
    {
        mspitch::NoteEdits e;
        mspitch::NoteEdit ne; ne.firstFrame = x.notes[i + 1].firstFrame; ne.shiftCents = (sungInterval >= 0 ? move : -move);
        e.set (ne);
        const auto c = e.apply (x.track, x.notes, x.scale);
        const auto g = measure (x, c, i, e);
        const double interval = std::abs (sungInterval) + move;
        UNSCOPED_INFO ("move " << move << " c: interval " << interval << " c, peak " << g.peakCentsPerMs << " c/ms, 10-90% "
                       << g.seconds * 1000 << " ms (sung: " << std::abs (sungInterval) << " c, peak " << sung.peakCentsPerMs << " c/ms, " << sung.seconds * 1000 << " ms)");
        // a voice: the glide gets longer with the interval, its steepest point stays near the sung one
        CHECK (g.seconds >= sung.seconds * 0.9);
        CHECK (g.peakCentsPerMs <= std::max (sung.peakCentsPerMs * 1.6, 12.0));
        // no plateau or reversal in the middle: progress only goes one way between 10% and 90%
        const double na = e.editedCentre (x.notes[i], x.scale), nb = e.editedCentre (x.notes[i + 1], x.scale);
        int back = 0; double prev = -1;
        for (int f = x.notes[i].lastFrame - 30; f <= x.notes[i + 1].firstFrame + 30; ++f)
        {
            const double u = (c.cents[(size_t) f] - na) / (nb - na);
            if (u > 0.1 && u < 0.9) { if (prev >= 0 && u < prev - 0.02) ++back; prev = u; }
        }
        CHECK (back == 0);
    }
    WARN ("transition check done");
}

TEST_CASE ("moving one note leaves its neighbours' bodies alone", "[edit][transition]")
{
    Legato x;
    const size_t i = x.pair();
    REQUIRE (i < x.notes.size());
    mspitch::NoteEdits e;
    mspitch::NoteEdit ne; ne.firstFrame = x.notes[i + 1].firstFrame; ne.shiftCents = 900.0;
    e.set (ne);
    const auto c = e.apply (x.track, x.notes, x.scale);
    const auto tr = e.transitionAt (x.track, x.notes, i, x.scale);
    REQUIRE (tr.legato);
    const auto& a = x.notes[i];
    CHECK (tr.first - a.firstFrame >= (int) (0.5 * (a.lastFrame - a.firstFrame)));   // at most 45% of the note
    for (int f = a.firstFrame; f < tr.first; ++f) CHECK (c.shift[(size_t) f] == 0.0);  // before the transition: untouched
    if (i + 2 < x.notes.size())
    {
        const auto tr2 = e.transitionAt (x.track, x.notes, i + 1, x.scale);
        const auto& n2 = x.notes[i + 2];
        const int from = tr2.legato ? tr2.last + 1 : n2.firstFrame;
        for (int f = from; f <= n2.lastFrame; ++f) CHECK (c.shift[(size_t) f] == 0.0);
    }
}

TEST_CASE ("the transition length follows the handle", "[edit][transition]")
{
    Legato x;
    const size_t i = x.pair();
    REQUIRE (i < x.notes.size());
    auto lengthWith = [&] (double factor)
    {
        mspitch::NoteEdits e;
        mspitch::NoteEdit ne; ne.firstFrame = x.notes[i + 1].firstFrame; ne.shiftCents = 400.0; ne.transition = factor;
        e.set (ne);
        return measure (x, e.apply (x.track, x.notes, x.scale), i, e).seconds;
    };
    const double fast = lengthWith (0.5), normal = lengthWith (1.0), slow = lengthWith (2.0);
    UNSCOPED_INFO ("10-90% with handle 0.5 / 1 / 2: " << fast * 1000 << " / " << normal * 1000 << " / " << slow * 1000 << " ms");
    CHECK (fast < normal);
    CHECK (slow > normal);
    CHECK (slow / fast > 2.5);
    WARN ("transition length check done");
}

TEST_CASE ("both notes moved together keep the sung slide exactly", "[edit][transition]")
{
    Legato x;
    const size_t i = x.pair();
    REQUIRE (i < x.notes.size());
    mspitch::NoteEdits e;
    for (size_t k : { i, i + 1 }) { mspitch::NoteEdit ne; ne.firstFrame = x.notes[k].firstFrame; ne.shiftCents = 300.0; e.set (ne); }
    const auto c = e.apply (x.track, x.notes, x.scale);
    for (int f = x.notes[i].lastFrame - 10; f <= x.notes[i + 1].firstFrame + 10; ++f)
        if (x.track.frames[(size_t) f].voiced) CHECK (c.shift[(size_t) f] == Approx (300.0).margin (0.5));
    // and the handle goes through JSON
    mspitch::NoteEdit t; t.firstFrame = 5; t.transition = 2.5;
    mspitch::NoteEdits j; j.set (t);
    auto back = mspitch::NoteEdits::fromJson (j.toJson());
    REQUIRE (back.has_value());
    CHECK (back->get (mspitch::Note { 5 }).transition == Approx (2.5));
}
