#pragma once
// (2026-11-27, "Audio to midini ham kuchaytir") Clean-up of the notes an audio-to-MIDI conversion finds: what a person would fix
// by hand afterwards. Ours; each step is a plain rule, nothing learned:
//   - joins: the same pitch again after a gap shorter than `mergeGap` is one note (a pitch tracker drops out for a moment);
//   - octave slips: a short note an octave away from both neighbours that agree with each other takes their octave;
//   - short notes: shorter than `minLen` are dropped (clicks, breaths, noise);
//   - ghosts: a note much quieter than a louder note starting at the same moment (a harmonic found as a note) is dropped;
//   - range: notes outside [lowest, highest] are folded by octaves into it (or dropped when `foldRange` is off);
//   - key: a note outside the scale of the key is moved to the nearest note of the scale (off unless a key is given);
//   - mono: one note at a time (a melody): the earlier note ends where the next begins;
//   - grid: starts pulled towards a grid line (QuantizeGrid), the note's end kept.
// Times are seconds, except the grid step, which needs the tempo. Header-only, standard C++20, no JUCE.
#include "QuantizeGrid.h"
#include <functional>
#include <algorithm>
#include <cmath>
#include <vector>

namespace maxdsp::notes
{
    struct Note { double start = 0, len = 0; int pitch = 60, vel = 100; };

    struct Options
    {
        double mergeGap = 0.06;         // s, 0 = off
        bool fixOctaveSlips = true;
        double minLen = 0.06;           // s, 0 = off
        double ghostDb = -18.0;         // a note this far under a louder one starting together goes; 0 = off
        int lowest = 0, highest = 127;
        bool foldRange = true;
        int keyRoot = -1;               // 0 = C ... 11 = B; -1 = no key
        bool keyMinor = false;
        bool mono = false;
        // grid (needs bpm): 0 = off
        double bpm = 0;
        QuantizeGrid grid;              // gridBeats = 0 turns it off
        bool useGrid = false;
        std::function<double (double)> lineAt;      // (2026-12-26, c3-4) a time (s) -> its grid line (s) in the song's tempo map and bars; none: from bpm
    };

    inline bool inScale (int pitch, int root, bool minor)
    {
        static const bool maj[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 };
        static const bool min[12] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 };      // natural minor
        const int pc = ((pitch - root) % 12 + 12) % 12;
        return (minor ? min : maj)[pc];
    }

    inline int nearestInScale (int pitch, int root, bool minor)
    {
        for (int d = 0; d <= 2; ++d)
        {
            if (inScale (pitch - d, root, minor)) return pitch - d;       // down first: a sharp is more often a passing note
            if (inScale (pitch + d, root, minor)) return pitch + d;
        }
        return pitch;
    }

    struct Report { int merged = 0, octaveFixed = 0, tooShort = 0, ghosts = 0, folded = 0, dropped = 0, keySnapped = 0, quantized = 0; };

    inline std::vector<Note> clean (std::vector<Note> n, const Options& o, Report* rep = nullptr)
    {
        Report r;
        auto byStart = [] (const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; };
        std::sort (n.begin(), n.end(), byStart);

        // octave slips (before joins: the slip splits one note into pieces)
        if (o.fixOctaveSlips)
            for (size_t i = 1; i + 1 < n.size(); ++i)
            {
                const auto& p = n[i - 1]; auto& c = n[i]; const auto& x = n[i + 1];
                const bool near = c.start - (p.start + p.len) < 0.12 && x.start - (c.start + c.len) < 0.12;
                const int dp = c.pitch - p.pitch;
                if (near && c.len < 0.3 && std::abs (p.pitch - x.pitch) <= 2 && (dp == 12 || dp == -12 || dp == 11 || dp == -11 || dp == 13 || dp == -13))
                { c.pitch = p.pitch; ++r.octaveFixed; }
            }

        // joins: per pitch
        if (o.mergeGap > 0)
        {
            std::vector<Note> out;
            std::vector<int> lastOf (128, -1);
            for (auto& c : n)
            {
                const int li = lastOf[(size_t) c.pitch];
                if (li >= 0 && c.start - (out[(size_t) li].start + out[(size_t) li].len) <= o.mergeGap)
                {
                    auto& a = out[(size_t) li];
                    a.len = std::max (a.len, c.start + c.len - a.start);
                    a.vel = std::max (a.vel, c.vel);
                    ++r.merged;
                }
                else { lastOf[(size_t) c.pitch] = (int) out.size(); out.push_back (c); }
            }
            n = std::move (out);
            std::sort (n.begin(), n.end(), byStart);
        }

        // short notes
        if (o.minLen > 0)
        {
            const auto before = n.size();
            n.erase (std::remove_if (n.begin(), n.end(), [&] (const Note& c) { return c.len < o.minLen; }), n.end());
            r.tooShort = (int) (before - n.size());
        }

        // ghosts: harmonics found as notes - much quieter than a louder note that starts with them
        if (o.ghostDb < 0)
        {
            const double ratio = std::pow (10.0, o.ghostDb / 20.0);
            std::vector<char> kill (n.size(), 0);
            for (size_t i = 0; i < n.size(); ++i)
                for (size_t j = 0; j < n.size(); ++j)
                    if (i != j && std::abs (n[i].start - n[j].start) < 0.03 && n[j].vel > n[i].vel
                        && (double) n[i].vel / (double) n[j].vel < ratio * 3.0 /* velocity is not amplitude: a gentler measure */
                        && (n[i].pitch - n[j].pitch == 12 || n[i].pitch - n[j].pitch == 19 || n[i].pitch - n[j].pitch == 24 || n[i].pitch - n[j].pitch == 28))
                    { kill[i] = 1; break; }
            std::vector<Note> out;
            for (size_t i = 0; i < n.size(); ++i) if (kill[i]) ++r.ghosts; else out.push_back (n[i]);
            n = std::move (out);
        }

        // range
        {
            std::vector<Note> out;
            for (auto c : n)
            {
                if (c.pitch < o.lowest || c.pitch > o.highest)
                {
                    if (! o.foldRange) { ++r.dropped; continue; }
                    while (c.pitch < o.lowest && c.pitch + 12 <= 127) c.pitch += 12;
                    while (c.pitch > o.highest && c.pitch - 12 >= 0) c.pitch -= 12;
                    if (c.pitch < o.lowest || c.pitch > o.highest) { ++r.dropped; continue; }
                    ++r.folded;
                }
                out.push_back (c);
            }
            n = std::move (out);
        }

        // key ((2026-12-26, c8-6) at the range's edge: the nearest note of the scale inside the range; none inside: left as it is)
        if (o.keyRoot >= 0)
            for (auto& c : n)
                if (! inScale (c.pitch, o.keyRoot, o.keyMinor))
                {
                    auto fits = [&] (int p) { return p >= o.lowest && p <= o.highest && inScale (p, o.keyRoot, o.keyMinor); };
                    int to = nearestInScale (c.pitch, o.keyRoot, o.keyMinor);
                    if (! fits (to)) { to = c.pitch; for (int d = 1; d < 12; ++d) if (fits (c.pitch - d) || fits (c.pitch + d)) { to = fits (c.pitch - d) ? c.pitch - d : c.pitch + d; break; } }
                    if (to != c.pitch) { c.pitch = to; ++r.keySnapped; }
                }

        // grid
        if (o.useGrid && o.bpm > 0 && o.grid.gridBeats > 0)
            for (auto& c : n)
            {
                const double beat = c.start * o.bpm / 60.0;
                const double line = o.lineAt ? o.lineAt (c.start) * o.bpm / 60.0 : o.grid.lineFor (beat);
                const double target = beat + (line - beat) * o.grid.strength;
                const double ns = std::max (0.0, target * 60.0 / o.bpm);
                if (std::abs (ns - c.start) > 1.0e-6) { const double end = c.start + c.len; c.start = ns; c.len = std::max (0.03, end - ns); ++r.quantized; }
            }
        std::sort (n.begin(), n.end(), byStart);

        // (2026-12-26, dsp-28) the range, the key and the grid can put two notes on one pitch at one time: they are one note
        // when they sound together, else the first one ends where the second begins (a repeated note pulled to the grid)
        if (o.foldRange || o.keyRoot >= 0 || o.useGrid)
        {
            std::vector<Note> out; std::vector<int> lastOf (128, -1);
            for (auto& c : n)
            {
                const int l = c.pitch >= 0 && c.pitch < 128 ? lastOf[(size_t) c.pitch] : -1;
                if (l >= 0 && c.start < out[(size_t) l].start + out[(size_t) l].len - 1.0e-6)
                {
                    auto& p = out[(size_t) l]; const double end = p.start + p.len, both = std::min (end, c.start + c.len) - c.start;
                    if (c.start - p.start < 0.03 || both > 0.5 * std::min (p.len, c.len))
                    { p.len = std::max (end, c.start + c.len) - p.start; p.vel = std::max (p.vel, c.vel); ++r.merged; continue; }
                    p.len = c.start - p.start;
                }
                if (c.pitch >= 0 && c.pitch < 128) lastOf[(size_t) c.pitch] = (int) out.size();
                out.push_back (c);
            }
            n = std::move (out);
        }

        // (2026-12-26, c8-5) mono: two notes that start together (the grid pulls them onto one line) are one place: the longer stays
        if (o.mono)
        {
            std::vector<Note> out;
            for (auto& c : n)
                if (out.empty() || c.start - out.back().start >= 0.03) out.push_back (c);
                else { if (c.len > out.back().len) out.back() = c; ++r.dropped; }
            n = std::move (out);
        }
        // and the earlier note ends where the next one begins
        if (o.mono)
            for (size_t i = 0; i + 1 < n.size(); ++i)
                if (n[i].start + n[i].len > n[i + 1].start) n[i].len = std::max (0.02, n[i + 1].start - n[i].start);

        if (rep != nullptr) *rep = r;
        return n;
    }
}
