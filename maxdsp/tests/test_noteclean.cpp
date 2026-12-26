// Note clean-up after audio to MIDI (maxdsp/NoteClean.h): made-up note lists with the faults a pitch tracker has.
#include <catch_amalgamated.hpp>
#include "maxdsp/NoteClean.h"

using namespace maxdsp::notes;

TEST_CASE ("NoteClean: a dropout inside one note joins it, a click goes", "[noteclean]")
{
    std::vector<Note> n { { 0.0, 0.40, 60, 90 }, { 0.43, 0.30, 60, 80 }, { 1.0, 0.02, 64, 70 }, { 1.5, 0.5, 67, 100 } };
    Report r;
    auto out = clean (n, {}, &r);
    REQUIRE (out.size() == 2);
    CHECK (out[0].pitch == 60);
    CHECK (out[0].len == Catch::Approx (0.73).margin (1.0e-9));
    CHECK (out[0].vel == 90);
    CHECK (r.merged == 1);
    CHECK (r.tooShort == 1);
}

TEST_CASE ("NoteClean: an octave slip between two equal notes takes their octave", "[noteclean]")
{
    std::vector<Note> n { { 0.0, 0.4, 62, 90 }, { 0.42, 0.12, 74, 80 }, { 0.56, 0.4, 62, 90 } };
    Report r;
    auto out = clean (n, {}, &r);
    REQUIRE (out.size() == 1);                     // the slip becomes a 62, and the three 62s join
    CHECK (out[0].pitch == 62);
    CHECK (r.octaveFixed == 1);
    // a real octave jump (long note) stays
    std::vector<Note> m { { 0.0, 0.4, 62, 90 }, { 0.42, 0.5, 74, 80 }, { 1.0, 0.4, 62, 90 } };
    auto o2 = clean (m, {});
    REQUIRE (o2.size() == 3);
    CHECK (o2[1].pitch == 74);
}

TEST_CASE ("NoteClean: a quiet harmonic starting with a loud note is a ghost", "[noteclean]")
{
    std::vector<Note> n { { 0.0, 0.5, 48, 110 }, { 0.0, 0.5, 60, 25 }, { 0.0, 0.5, 52, 25 } };
    Report r;
    auto out = clean (n, {}, &r);
    CHECK (out.size() == 2);                       // the octave above goes; the third (52) is a real note
    CHECK (r.ghosts == 1);
}

TEST_CASE ("NoteClean: range folding and key snapping", "[noteclean]")
{
    Options o; o.lowest = 40; o.highest = 70; o.keyRoot = 0; o.keyMinor = false;
    std::vector<Note> n { { 0.0, 0.5, 28, 90 }, { 1.0, 0.5, 85, 90 }, { 2.0, 0.5, 61, 90 }, { 3.0, 0.5, 66, 90 } };   // C#4, F#4 are out of C major
    Report r;
    auto out = clean (n, o, &r);
    REQUIRE (out.size() == 4);
    CHECK (out[0].pitch == 40);                    // 28 -> 40 (E1 -> E2), in C major
    CHECK (out[1].pitch == 61 - 1);                // 85 -> 61 (C#) -> snapped to C
    CHECK (out[2].pitch == 60);
    CHECK (out[3].pitch == 65);                    // F# snapped down to F
    CHECK (r.folded == 2);
    CHECK (r.keySnapped == 3);
    for (auto& c : out) CHECK (inScale (c.pitch, 0, false));
}

TEST_CASE ("NoteClean: grid pulls the start, mono ends a note where the next begins", "[noteclean]")
{
    Options o; o.useGrid = true; o.bpm = 120; o.grid.gridBeats = 0.25; o.grid.strength = 1.0; o.mono = true; o.mergeGap = 0;
    // 120 bpm: a beat is 0.5 s, a 1/16 is 0.125 s
    std::vector<Note> n { { 0.01, 0.60, 60, 90 }, { 0.49, 0.30, 62, 90 } };
    auto out = clean (n, o);
    REQUIRE (out.size() == 2);
    CHECK (out[0].start == Catch::Approx (0.0).margin (1.0e-9));
    CHECK (out[1].start == Catch::Approx (0.5).margin (1.0e-9));
    CHECK (out[0].len == Catch::Approx (0.5).margin (1.0e-9));       // ended where the second begins
    // half strength
    o.grid.strength = 0.5;
    auto half = clean (n, o);
    CHECK (half[1].start == Catch::Approx (0.495).margin (1.0e-9));
}

TEST_CASE ("NoteClean: two notes that the key moves onto one pitch are one note (dsp-28)", "[noteclean]")
{
    Options o; o.keyRoot = 0;
    Report r; auto out = clean ({ { 0.0, 1.0, 60, 80 }, { 0.0, 1.0, 61, 95 }, { 0.2, 1.1, 64, 90 } }, o, &r);
    REQUIRE (out.size() == 2);
    CHECK (out[0].pitch == 60); CHECK (out[0].vel == 95); CHECK (out[0].len == Catch::Approx (1.0)); CHECK (r.merged == 1); CHECK (out[1].pitch == 64);
    // a repeated note stays two notes: the first ends where the second, pulled to the grid, begins
    Options g; g.useGrid = true; g.bpm = 120; g.grid.gridBeats = 0.25; g.grid.strength = 1; g.mergeGap = 0;
    out = clean ({ { 0.0, 0.52, 60, 90 }, { 0.55, 0.4, 60, 90 } }, g);
    REQUIRE (out.size() == 2); CHECK (out[1].start == Catch::Approx (0.5)); CHECK (out[0].len == Catch::Approx (0.5));
}
