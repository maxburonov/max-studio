#include "maxengine/Tempo.h"
#include <algorithm>
#include <cmath>

namespace maxengine
{
    namespace
    {
        // y on the quadratic Bezier (x1,y1) - control (xb,yb) - (x2,y2) at x
        double bezierY (double x, double x1, double y1, double xb, double yb, double x2, double y2)
        {
            if (x1 == x2 || y1 == y2) return y1;
            if (x <= x1) return y1;
            if (x >= x2) return y2;
            const double a = x1 - 2 * xb + x2, b = -2 * x1 + 2 * xb, c = x1 - x;
            double t;
            if (a == 0) t = -c / b;
            else
            {
                const double d = std::sqrt (std::max (0.0, b * b - 4 * a * c));
                t = (-b + d) / (2 * a);
                if (t < 0 || t > 1) t = (-b - d) / (2 * a);
            }
            return (1 - t) * (1 - t) * y1 + 2 * t * (1 - t) * yb + t * t * y2;
        }
    }

    double TempoMap::curveBpm (double beat, const TempoPoint& t1, const TempoPoint& t2)
    {
        const double b1 = t1.beat, b2 = t2.beat, y1 = t1.bpm, y2 = t2.bpm, c = t1.curve;
        // the control point: the middle of the line, pushed along it by the curve (toward the next point's beat and
        // this point's tempo for c > 0)
        const double run = b2 - b1, rise = std::abs (y2 - y1);
        const double xb = b1 + run / 2 + run / 2 * c;
        const double yb = y2 > y1 ? y1 + rise / 2 - rise / 2 * c : y2 + rise / 2 + rise / 2 * c;
        if (c >= -0.5 && c <= 0.5) return bezierY (beat, b1, y1, xb, yb, b2, y2);
        // beyond +-0.5: a flat end grows from this point (c > 0) or the next (c < 0), the curve in what is left
        const double mini = (std::abs (c) - 0.5) * 2.0, fr = mini * run, fy = mini * rise;
        double x1e, y1e, x2e, y2e;
        if (c > 0) { x1e = b1 + fr; y1e = y1; x2e = b2; y2e = y1 < y2 ? y2 - fy : y2 + fy; }
        else       { x1e = b1; y1e = y1 < y2 ? y1 + fy : y1 - fy; x2e = b2 - fr; y2e = y2; }
        if (beat >= b1 && beat <= x1e) return y1e;
        if (beat >= x2e && beat <= b2) return y2e;
        return bezierY (beat, x1e, y1e, xb, yb, x2e, y2e);
    }

    TempoMap::TempoMap (std::vector<TempoPoint> tempos, std::vector<TimeSigPoint> sigs, bool sigNote)
    {
        auto byBeat = [] (const auto& a, const auto& b) { return a.beat < b.beat; };
        std::stable_sort (tempos.begin(), tempos.end(), byBeat); std::stable_sort (sigs.begin(), sigs.end(), byBeat);
        if (tempos.empty() || tempos.front().beat > 0) tempos.insert (tempos.begin(), TempoPoint {});
        if (sigs.empty() || sigs.front().beat > 0) sigs.insert (sigs.begin(), TimeSigPoint {});
        std::vector<double> changes;
        for (auto& t : tempos) changes.push_back (t.beat);
        for (auto& s : sigs) changes.push_back (s.beat);
        std::sort (changes.begin(), changes.end());
        changes.erase (std::unique (changes.begin(), changes.end()), changes.end());

        double time = 0, beat = 0;
        size_t ti = 0, si = 0;
        TempoPoint tempo = tempos[ti++]; TimeSigPoint sig = sigs[si++];
        for (size_t i = 0; i < changes.size(); ++i)
        {
            const double here = changes[i];
            while (ti < tempos.size() && tempos[ti].beat == here) tempo = tempos[ti++];
            if (si < sigs.size() && sigs[si].beat == here) sig = sigs[si++];
            const bool next = ti < tempos.size();
            int steps = 1;
            if (next && tempo.curve != -1.0f && tempo.curve != 1.0f)
                steps = (int) std::clamp (4.0 * (tempos[ti].beat - here), 1.0, 100.0);
            const double len = i + 1 < changes.size() ? (changes[i + 1] - here) / steps : 1.0e6;
            double bpm = next ? curveBpm (tempo.beat, tempo, tempos[ti]) : tempo.bpm;
            for (int k = 0; k < steps; ++k)
            {
                Section s;
                s.startBeat = beat; s.startTime = time; s.bpm = bpm;
                s.numerator = sig.numerator; s.denominator = sig.denominator;
                s.secondsPerBeat = sigNote ? 240.0 / (bpm * sig.denominator) : 60.0 / bpm;
                if (sections.empty()) { s.firstBar = 0; s.firstBarBeat = 0; }
                else
                {
                    // the bars go on from the section before: the next bar line at or after this section's start
                    const auto& p = sections.back();
                    const double since = beat - p.firstBarBeat;
                    const int bars = (int) std::ceil (since / p.numerator - 1.0e-5);
                    s.firstBar = p.firstBar + bars;
                    s.firstBarBeat = std::round (p.firstBarBeat) + (double) bars * p.numerator;
                }
                sections.push_back (s);
                time += len * s.secondsPerBeat; beat += len;
                bpm = next ? curveBpm (beat, tempo, tempos[ti]) : tempo.bpm;
            }
        }
    }

    const TempoMap::Section& TempoMap::atBeat (double beat) const
    {
        auto it = std::upper_bound (sections.begin(), sections.end(), beat, [] (double b, const Section& s) { return b < s.startBeat; });
        return it == sections.begin() ? sections.front() : *(it - 1);
    }

    double TempoMap::toTime (double beat) const { const auto& s = atBeat (beat); return s.startTime + (beat - s.startBeat) * s.secondsPerBeat; }
    double TempoMap::bpmAt (double beat) const { return atBeat (beat).bpm; }

    double TempoMap::toBeats (double seconds) const
    {
        auto it = std::upper_bound (sections.begin(), sections.end(), seconds, [] (double t, const Section& s) { return t < s.startTime; });
        const auto& s = it == sections.begin() ? sections.front() : *(it - 1);
        return s.startBeat + (seconds - s.startTime) / s.secondsPerBeat;
    }

    TempoMap::BarBeat TempoMap::toBarBeat (double beat) const
    {
        const auto& s = atBeat (beat);
        const double since = beat - s.firstBarBeat;
        const double bars = std::floor (since / s.numerator);
        return { s.firstBar + (int) bars, since - bars * s.numerator, s.numerator };
    }
}
