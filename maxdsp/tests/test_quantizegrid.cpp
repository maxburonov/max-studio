#include <catch_amalgamated.hpp>
#include "maxdsp/QuantizeGrid.h"
using maxdsp::QuantizeGrid;
using Catch::Approx;

TEST_CASE ("QuantizeGrid: straight 1/16, full strength")
{
    QuantizeGrid q;                                      // 1/16, strength 1
    CHECK (q.target (0.24) == Approx (0.25));
    CHECK (q.target (0.26) == Approx (0.25));
    CHECK (q.target (0.37) == Approx (0.25));
    CHECK (q.target (0.38) == Approx (0.5));
    CHECK (q.target (1.01) == Approx (1.0));
}

TEST_CASE ("QuantizeGrid: strength moves part of the way")
{
    QuantizeGrid q; q.strength = 0.5;
    CHECK (q.target (0.30) == Approx (0.275));          // halfway from 0.30 to 0.25
    q.strength = 0.0;
    CHECK (q.target (0.30) == Approx (0.30));
}

TEST_CASE ("QuantizeGrid: triplet eighths = a 4/4 bar in 6/8 feel")
{
    QuantizeGrid q; q.gridBeats = 0.5; q.triplet = true; // step 1/3 beat
    // straight 16ths of one beat land on the triplet eighths: 0 -> 0, .25 -> 1/3, .5 -> 2/3 (nearest), .75 -> 2/3
    CHECK (q.target (0.0) == Approx (0.0));
    CHECK (q.target (0.25) == Approx (1.0 / 3.0));
    CHECK (q.target (0.5) == Approx (2.0 / 3.0).margin (1e-9));
    CHECK (q.target (0.9) == Approx (1.0));
}

TEST_CASE ("QuantizeGrid: swing moves every second line later")
{
    QuantizeGrid q; q.gridBeats = 0.5; q.swing = 1.0;    // 1/8, full shuffle: offbeat at 2/3 of the beat
    CHECK (q.lineFor (0.5) == Approx (2.0 / 3.0));
    CHECK (q.target (0.6) == Approx (2.0 / 3.0));
    CHECK (q.target (0.1) == Approx (0.0));
    q.swing = 0.0;
    CHECK (q.lineFor (0.55) == Approx (0.5));
}

TEST_CASE ("QuantizeGrid: 6/8 feel by the beat")
{
    CHECK (QuantizeGrid::feelTarget (2.0) == Approx (2.0));
    CHECK (QuantizeGrid::feelTarget (2.5) == Approx (2.0 + 2.0 / 3.0));
    CHECK (QuantizeGrid::feelTarget (2.25) == Approx (2.0 + 1.0 / 3.0));
    CHECK (QuantizeGrid::feelTarget (2.75) == Approx (2.0 + 5.0 / 6.0));
    CHECK (QuantizeGrid::feelTarget (2.5, 0.0) == Approx (2.5));
    CHECK (QuantizeGrid::feelTarget (2.5, 0.5) == Approx (2.0 + (0.5 + 2.0 / 3.0) / 2.0));
}

TEST_CASE ("QuantizeGrid: range picks which hits move")
{
    QuantizeGrid q; q.rangeBeats = 0.05;                 // only hits within 0.05 beat of the line
    CHECK (q.target (0.27) == Approx (0.25));           // 0.02 away: moved
    CHECK (q.target (0.32) == Approx (0.32));           // 0.07 away: left (maybe played on purpose)
    q.rangeBeats = -0.05;                                // only the ones far off (a mostly tight take)
    CHECK (q.target (0.27) == Approx (0.27));
    CHECK (q.target (0.32) == Approx (0.25));
}

TEST_CASE ("QuantizeGrid: lines counted from the bar line, the bar's end is a line (c3-4)")
{
    QuantizeGrid q; q.gridBeats = 2.0;                   // 7/8 (the beat is an eighth), grid 1/4, bar 2 = beats 7 .. 14
    q.origin = 7.0; q.barEnd = 14.0;
    for (double b : { 7.0, 9.0, 11.0, 13.0, 14.0 }) CHECK (q.target (b) == Approx (b));
    CHECK (q.lineFor (13.4) == Approx (13.0));
    CHECK (q.lineFor (13.6) == Approx (14.0));
    CHECK (q.lineFor (7.9) == Approx (7.0));
    q.gridBeats = 1.0; q.swing = 1.0;                    // 1/8 with swing: pairs from the bar line, the last one is cut by the bar
    CHECK (q.lineFor (8.2) == Approx (8.0 + 1.0 / 3.0));
    CHECK (q.lineFor (9.0) == Approx (9.0));
    CHECK (q.lineFor (13.9) == Approx (14.0));
    q.swing = 0.0; q.gridBeats = 1.0e6;                  // bar lines only
    CHECK (q.lineFor (10.0) == Approx (7.0));
    CHECK (q.lineFor (11.0) == Approx (14.0));
    QuantizeGrid a, b; b.origin = 8.0; b.barEnd = 12.0;  // 4/4: the same lines as before
    a.triplet = b.triplet = true; a.gridBeats = b.gridBeats = 0.5; a.swing = b.swing = 0.4;
    for (double t = 8.0; t < 12.0; t += 0.0371) CHECK (a.lineFor (t) == Approx (b.lineFor (t)));
}
