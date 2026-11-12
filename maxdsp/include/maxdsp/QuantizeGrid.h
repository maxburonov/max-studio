#pragma once
// (308) Where a hit goes when audio (or MIDI) is quantized: the grid line it is pulled to, with the settings the
// reference DAWs have (Logic Q-Strength / Q-Swing / Q-Range, triplets; 4/4 -> 6/8 feel = triplet eighths).
// Times are in beats. Header-only, standard C++.
#include <cmath>

namespace maxdsp
{
struct QuantizeGrid
{
    double gridBeats = 0.25;   // 1/16 = 0.25 beat
    bool triplet = false;      // the grid in triplets (2/3 of the step): 1/8 triplets turn a straight 4/4 into a 6/8 / 12/8 feel
    double strength = 1.0;     // 0..1: how far the hit moves towards its line (1 = onto it)
    double swing = 0.0;        // 0..1: every second line moves later, at 1 to two thirds of the pair (a full shuffle)
    double rangeBeats = 0.0;   // 0 = every hit; > 0 only hits closer than this to their line; < 0 only hits farther than |range|

    double step() const { return triplet ? gridBeats * 2.0 / 3.0 : gridBeats; }

    // the line a hit at `beat` belongs to
    double lineFor (double beat) const
    {
        const double g = step();
        if (g <= 0) return beat;
        const double pair = 2.0 * g;
        const double start = std::floor (beat / pair) * pair;
        const double off = start + g * (1.0 + swing / 3.0);
        const double cands[3] = { start, off, start + pair };
        double best = cands[0];
        for (double c : cands) if (std::abs (c - beat) < std::abs (best - beat)) best = c;
        return best;
    }

    // true when the range setting leaves this hit alone
    bool leftAlone (double beat) const
    {
        const double d = std::abs (lineFor (beat) - beat);
        if (rangeBeats > 0 && d > rangeBeats) return true;
        if (rangeBeats < 0 && d < -rangeBeats) return true;
        return false;
    }

    // where the hit goes
    double target (double beat) const
    {
        if (leftAlone (beat)) return beat;
        const double s = strength < 0 ? 0.0 : (strength > 1 ? 1.0 : strength);
        return beat + (lineFor (beat) - beat) * s;
    }
};
}
