#include <catch_amalgamated.hpp>
#include "mspitch/analysis/Notes.h"
#include "mspitch/core/Synth.h"
#include <cmath>
using Catch::Approx;

// stage-1 preview of the note split: the counts and centres on clean synthetic material
TEST_CASE ("held notes become one note each, at their centre", "[notes]")
{
    auto s = mspitch::TestScores::stableMicrotonal();
    auto notes = mspitch::splitNotes (mspitch::PYin().analyse (mspitch::synthesize (s)));
    REQUIRE (notes.size() == s.notes.size());
    for (size_t i = 0; i < notes.size(); ++i)
    {
        CHECK (notes[i].centreCents == Approx (s.notes[i].cents).margin (2.0));
        CHECK (std::abs (notes[i].start - s.notes[i].start) < 0.03);
    }
}

TEST_CASE ("vibrato stays inside one note", "[notes]")
{
    auto s = mspitch::TestScores::vibrato();
    auto notes = mspitch::splitNotes (mspitch::PYin().analyse (mspitch::synthesize (s)));
    CHECK (notes.size() == s.notes.size());
    for (size_t i = 0; i < std::min (notes.size(), s.notes.size()); ++i)
        CHECK (notes[i].centreCents == Approx (s.notes[i].cents).margin (8.0));
}

TEST_CASE ("a legato line with slides splits at the new notes", "[notes]")
{
    auto s = mspitch::TestScores::portamento();
    auto notes = mspitch::splitNotes (mspitch::PYin().analyse (mspitch::synthesize (s)));
    CHECK (notes.size() == s.notes.size());
}

TEST_CASE ("a short run keeps its short notes", "[notes]")
{
    auto s = mspitch::TestScores::melisma();
    auto notes = mspitch::splitNotes (mspitch::PYin().analyse (mspitch::synthesize (s)));
    // 12 notes of 90 - 140 ms with 25 ms glides: the split must not swallow them into a few long ones
    CHECK (notes.size() >= s.notes.size());          // (2026-11-08: plateau split - every note of the run is found; it was 10 of 12)
    CHECK (notes.size() <= s.notes.size() + 1);
}
