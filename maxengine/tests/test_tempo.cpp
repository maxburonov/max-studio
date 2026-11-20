// Max Engine part 1 (ours): the tempo map, against values worked out by hand. (Against Tracktion's own map:
// tests/engine/run.sh, the "tempo" tables.)
#include <catch_amalgamated.hpp>
#include "maxengine/Tempo.h"
#include <cmath>

using namespace maxengine;

TEST_CASE ("tempo: one tempo - beats and seconds both ways, bars")
{
    TempoMap m ({ { 0, 120, 1.0f } });
    CHECK (m.toTime (4) == Catch::Approx (2.0));
    CHECK (m.toBeats (2.0) == Catch::Approx (4.0));
    CHECK (m.toTime (-2) == Catch::Approx (-1.0));           // before the start: the first tempo goes on backwards
    auto bb = m.toBarBeat (9.5);
    CHECK (bb.bar == 2); CHECK (bb.beat == Catch::Approx (1.5));
}

TEST_CASE ("tempo: steps - each tempo holds to the next point")
{
    TempoMap m ({ { 0, 120, 1.0f }, { 4, 60, 1.0f }, { 8, 240, 1.0f } });
    CHECK (m.toTime (4) == Catch::Approx (2.0));
    CHECK (m.toTime (6) == Catch::Approx (4.0));
    CHECK (m.toTime (8) == Catch::Approx (6.0));
    CHECK (m.toTime (12) == Catch::Approx (7.0));
    CHECK (m.toBeats (5.0) == Catch::Approx (7.0));
    CHECK (m.bpmAt (5) == 60.0);
    for (double b = 0; b < 12; b += 0.37) CHECK (m.toBeats (m.toTime (b)) == Catch::Approx (b).margin (1e-9));
}

TEST_CASE ("tempo: curve -1 takes the next point's tempo at once; 0 ramps in quarter-beat steps")
{
    TempoMap early ({ { 0, 120, -1.0f }, { 4, 60, 1.0f } });
    CHECK (early.toTime (4) == Catch::Approx (4.0));           // 60 bpm from beat 0
    TempoMap ramp ({ { 0, 120, 0.0f }, { 4, 60, 1.0f } });
    // 16 steps of a quarter beat, the k-th at 120 - 60 k / 16 bpm
    double want = 0; for (int k = 0; k < 16; ++k) want += 0.25 * 60.0 / (120.0 - 60.0 * k / 16.0);
    CHECK (ramp.toTime (4) == Catch::Approx (want).margin (1e-9));
    CHECK (ramp.toTime (4) < 4.0 * std::log (2.0));            // under the smooth ramp's 2.7726 s (each step starts fast)
    CHECK (ramp.toTime (4) > 4.0 * std::log (2.0) * 0.97);
    CHECK (ramp.bpmAt (2.0) == Catch::Approx (90.0));
    CHECK (ramp.toTime (6) == Catch::Approx (want + 2.0));     // then 60 bpm
}

TEST_CASE ("tempo: the curve between two points - straight at 0, bent between, flat ends beyond 0.5")
{
    TempoPoint a { 0, 100, 0.0f }, b { 8, 200, 1.0f };
    CHECK (TempoMap::curveBpm (4, a, b) == Catch::Approx (150.0));
    a.curve = 0.5f;                       // the control point at the next beat and this tempo: slow first, late rise
    CHECK (TempoMap::curveBpm (4, a, b) < 150.0);
    CHECK (TempoMap::curveBpm (0, a, b) == 100.0); CHECK (TempoMap::curveBpm (8, a, b) == 200.0);
    a.curve = -0.5f;
    CHECK (TempoMap::curveBpm (4, a, b) > 150.0);
    a.curve = 0.75f;                      // half the way flat at this tempo
    CHECK (TempoMap::curveBpm (3.9, a, b) == 100.0);
    CHECK (TempoMap::curveBpm (6, a, b) > 100.0);
}

TEST_CASE ("tempo: time signatures - bars after a change, and a beat that follows the denominator")
{
    TempoMap m ({ { 0, 120, 1.0f } }, { { 0, 4, 4 }, { 8, 3, 4 } });
    auto bb = m.toBarBeat (8);   CHECK (bb.bar == 2); CHECK (bb.beat == Catch::Approx (0.0)); CHECK (bb.numerator == 3);
    bb = m.toBarBeat (12.5);     CHECK (bb.bar == 3); CHECK (bb.beat == Catch::Approx (1.5));
    TempoMap six ({ { 0, 120, 1.0f } }, { { 0, 6, 8 } }, true);       // the beat is an eighth: 240 / (120 x 8) = 0.25 s
    CHECK (six.toTime (6) == Catch::Approx (1.5));
    TempoMap sixQ ({ { 0, 120, 1.0f } }, { { 0, 6, 8 } }, false);
    CHECK (sixQ.toTime (6) == Catch::Approx (3.0));
}
