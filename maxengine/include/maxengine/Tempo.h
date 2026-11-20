#pragma once
// The tempo map (ours; standard C++20), docs/engine/PLAN.md part 1: beats <-> seconds through tempo points and time
// signatures. The model is the one Max Studio's projects are stored in, so old projects keep every bar where it is:
//  - a tempo point: a beat, a bpm and a curve toward the next point: +1 = hold this tempo to the next point (a step),
//    -1 = the next point's tempo from here on, 0 = a straight ramp, between: a one-control-point Bezier (bent toward
//    this or the next point), beyond +-0.5 with flat ends;
//  - a ramp is played as steps: 4 per beat (1 .. 100 between two points), each step at the curve's tempo at its start;
//  - a beat is a quarter note, or (the app's setting) the time signature's note: seconds per beat = 240 / (bpm x denominator).
#include <vector>

namespace maxengine
{
    struct TempoPoint   { double beat = 0, bpm = 120; float curve = 1.0f; };
    struct TimeSigPoint { double beat = 0; int numerator = 4, denominator = 4; };

    class TempoMap
    {
    public:
        // the points sorted by beat, the first of each at beat 0 (a missing one is added: 120 bpm, 4/4)
        TempoMap (std::vector<TempoPoint> tempos = {}, std::vector<TimeSigPoint> sigs = {}, bool beatIsSignatureNote = false);

        double toTime (double beat) const;        // seconds
        double toBeats (double seconds) const;
        double bpmAt (double beat) const;         // the tempo being played there (a ramp's current step)

        struct BarBeat { int bar = 0; double beat = 0; int numerator = 4; };      // bar 0 = the first bar
        BarBeat toBarBeat (double beat) const;

        // the curve's tempo at a beat between two points (what a ramp's steps sample)
        static double curveBpm (double beat, const TempoPoint& from, const TempoPoint& to);

    private:
        struct Section { double startBeat, startTime, secondsPerBeat, bpm; int numerator, denominator; double firstBarBeat; int firstBar; };
        std::vector<Section> sections;
        const Section& atBeat (double beat) const;
    };
}
