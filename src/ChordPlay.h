#pragma once
// Chord players (plain C++, no JUCE: tested by tests/chordplay_test.cpp).
//
// The chord track says WHAT harmony is where; a player says HOW an instrument plays it.
// Every style is a pattern written over a C major chord (C = root, E = third, G = fifth, B/Bb = seventh,
// D = ninth ...). When played, each pattern note becomes the same degree of the chord that is sounding at that
// moment, in the same register: so "C E G" over Am becomes "A C E", the root of C/E in a bass becomes E.
// A user's own MIDI clip is used exactly the same way (written over C), so any rhythm or figure follows the chords.
// Piano / pluck chords are voice-led: each chord takes the inversion closest to the previous one.
#include "ChordAI.h"
#include <map>
#include <random>

namespace ChordPlay
{
    struct Note { double beat = 0, length = 0; int pitch = 60, velocity = 100; };
    struct Span { double start = 0, length = 0; int root = 0, quality = 0, bass = -1; };   // a chord on the chord track

    enum class Role { bass, piano, pluck, arp };
    inline const char* roleName (Role r) { return r == Role::bass ? "Bass" : r == Role::piano ? "Piano" : r == Role::pluck ? "Pluck" : "Arp"; }

    //==============================================================================
    // the chord's own interval for a degree of the C major pattern (pc relative to C)
    inline int intervalFor (int patternPc, int quality)
    {
        const auto& iv = ChordAI::allQualities()[(size_t) quality].iv;
        auto has = [&] (int i) { return std::find (iv.begin(), iv.end(), i) != iv.end(); };
        const int third = has (4) ? 4 : has (3) ? 3 : has (5) ? 5 : has (2) ? 2 : 7;   // sus chords: their 4th / 2nd stands in; a power chord: its fifth
        const int fifth = has (7) ? 7 : has (6) ? 6 : has (8) ? 8 : 7;
        const bool sixth = has (9) && ! has (10) && ! has (11);         // (2026-12-26, midi-21) 6, m6, dim7: the sixth where the pattern has a seventh
        const bool minorish = has (3);
        switch (((patternPc % 12) + 12) % 12)
        {
            case 0:  return 0;
            case 3: case 4: return third;
            case 7:  return fifth;
            case 10: case 11: return sixth ? 9 : has (10) ? 10 : has (11) ? 11 : (minorish ? 10 : (patternPc % 12 == 11 ? 11 : 10));
            case 2:  return 2;                       // ninth
            case 5:  return has (5) ? 5 : 5;         // fourth (passing)
            case 9:  return fifth == 6 ? 9 : 9;      // sixth
            default: return ((patternPc % 12) + 12) % 12;   // chromatic: kept as an interval from the root
        }
    }

    // one pattern note over a chord: same degree, nearest octave to where it was written
    inline int mapPitch (int patternPitch, const Span& c, bool bassRole)
    {
        const int pc = ((patternPitch % 12) + 12) % 12;
        int target;
        if (pc == 0 && bassRole && c.bass >= 0) target = c.bass;            // slash chord: the bass plays the slash note
        else target = (c.root + intervalFor (pc, c.quality)) % 12;
        // the octave nearest to what was written (relative to the pattern's C)
        const int written = patternPitch - pc;                               // the C below the note
        int p = written + target + (pc > 6 && target < 6 ? 12 : 0) - (pc < 6 && target > 6 ? 12 : 0);
        while (p - patternPitch > 6) p -= 12;
        while (patternPitch - p > 6) p += 12;
        if (bassRole && pc == 0)   // a bass root never jumps above where it was written by more than a 5th
            while (p > patternPitch + 7) p -= 12;
        return std::clamp (p, 0, 127);
    }

    inline const Span* chordAt (const std::vector<Span>& chords, double beat)
    {
        const Span* best = nullptr;
        for (auto& c : chords)
            if (c.start <= beat + 1.0e-6 && beat < c.start + c.length - 1.0e-6) best = &c;
        return best;
    }

    //==============================================================================
    // A style: a pattern over C major, its length in beats, and how chords are voiced
    struct Style
    {
        std::string name;
        Role role {};
        double lengthBeats = 4;
        std::vector<Note> pattern;      // over C major
        bool voiceLead = false;          // chord notes (pitch 60 / 64 / 67 ...) are re-voiced each chord
        enum class Arp { none, up, down, upDown, random } arp = Arp::none;
        double arpRate = 0.25; int arpOctaves = 1;
    };

    inline std::vector<Style> styles (Role r)
    {
        std::vector<Style> s;
        auto add = [&] (std::string name, double len, std::vector<Note> p, bool vl = false) { Style st; st.name = std::move (name); st.role = r; st.lengthBeats = len; st.pattern = std::move (p); st.voiceLead = vl; s.push_back (st); };
        auto chord = [] (double b, double l, int v) { return std::vector<Note> { { b, l, 60, v }, { b, l, 64, v - 4 }, { b, l, 67, v - 6 } }; };
        auto cat = [] (std::vector<std::vector<Note>> parts) { std::vector<Note> o; for (auto& p : parts) o.insert (o.end(), p.begin(), p.end()); return o; };
        if (r == Role::bass)
        {
            add ("Whole notes",       4, { { 0, 3.9, 36, 100 } });
            add ("Root 8ths",         4, { { 0, .45, 36, 105 }, { .5, .45, 36, 80 }, { 1, .45, 36, 95 }, { 1.5, .45, 36, 80 }, { 2, .45, 36, 100 }, { 2.5, .45, 36, 80 }, { 3, .45, 36, 95 }, { 3.5, .45, 36, 80 } });
            add ("Root - fifth",      4, { { 0, 1.9, 36, 105 }, { 2, 1.9, 43, 92 } });
            add ("Octave pump",       4, { { 0, .4, 36, 105 }, { .5, .4, 48, 85 }, { 1, .4, 36, 100 }, { 1.5, .4, 48, 85 }, { 2, .4, 36, 105 }, { 2.5, .4, 48, 85 }, { 3, .4, 36, 100 }, { 3.5, .4, 48, 85 } });
            add ("Pop syncopated",    4, { { 0, 1.4, 36, 108 }, { 1.5, .9, 36, 90 }, { 2.5, .45, 36, 95 }, { 3, .45, 43, 88 }, { 3.5, .45, 36, 84 } });
            add ("Walking",           4, { { 0, .9, 36, 100 }, { 1, .9, 40, 88 }, { 2, .9, 43, 92 }, { 3, .9, 45, 86 } });
        }
        else if (r == Role::piano)
        {
            add ("Sustained",         4, chord (0, 3.95, 88), true);
            add ("Halves",            4, cat ({ chord (0, 1.95, 92), chord (2, 1.95, 84) }), true);
            add ("Pop 8th stabs",     4, cat ({ chord (0, .45, 98), chord (.5, .3, 70), chord (1.5, .45, 88), chord (2.5, .45, 92), chord (3, .3, 72), chord (3.5, .45, 84) }), true);
            add ("Ballad broken",     4, { { 0, 3.9, 48, 92 }, { .5, 3.4, 55, 70 }, { 1, 3, 60, 76 }, { 1.5, 2.4, 64, 72 }, { 2, 1.9, 67, 78 }, { 2.5, 1.4, 64, 70 }, { 3, .9, 60, 72 }, { 3.5, .45, 55, 66 } });
            add ("Offbeat",           4, cat ({ chord (.5, .3, 90), chord (1.5, .3, 86), chord (2.5, .3, 90), chord (3.5, .3, 86) }), true);
            add ("Charleston",        4, cat ({ chord (0, .9, 96), chord (1.5, .9, 88) }), true);
        }
        else if (r == Role::pluck)
        {
            std::vector<Note> p16; for (int i = 0; i < 16; ++i) for (auto pitch : { 64, 67, 72 }) p16.push_back ({ i * .25, .2, pitch, (i % 4 == 0 ? 100 : 78) - (pitch == 72 ? 0 : 6) });
            add ("16th pulse",        4, p16, true);
            std::vector<Note> p332; for (double b : { 0.0, .75, 1.5, 2.0, 2.75, 3.5 }) for (auto pitch : { 64, 67, 72 }) p332.push_back ({ b, .35, pitch, b == 0 || b == 2 ? 100 : 84 });
            add ("3-3-2",             4, p332, true);
            add ("Top-line pluck",    4, { { 0, .3, 72, 100 }, { .75, .3, 67, 80 }, { 1.5, .3, 76, 90 }, { 2.25, .3, 72, 80 }, { 3, .3, 67, 86 }, { 3.5, .3, 64, 76 } });
        }
        else
        {
            auto arpStyle = [&] (std::string name, Style::Arp a, double rate, int oct)
            {
                Style st; st.name = std::move (name); st.role = r; st.lengthBeats = 4; st.arp = a; st.arpRate = rate; st.arpOctaves = oct; s.push_back (st);
            };
            arpStyle ("Up 1/16",          Style::Arp::up,     .25, 1);
            arpStyle ("Down 1/16",        Style::Arp::down,   .25, 1);
            arpStyle ("Up-down 1/8",      Style::Arp::upDown, .5,  2);
            arpStyle ("Up 2 octaves 1/16", Style::Arp::up,    .25, 2);
            arpStyle ("Random 1/16",      Style::Arp::random, .25, 2);
        }
        return s;
    }

    //==============================================================================
    // voice leading: the chord's notes (3 or 4) as the inversion nearest to the previous voicing, kept in a range
    inline std::vector<int> voiceChord (const Span& c, const std::vector<int>& previous, int low, int high, int count)
    {
        std::vector<int> pcs;
        for (auto i : ChordAI::allQualities()[(size_t) c.quality].iv) pcs.push_back ((c.root + i) % 12);
        while ((int) pcs.size() < count) pcs.push_back (pcs[0]);                   // doubling the root
        if ((int) pcs.size() > count) pcs.erase (pcs.begin() + 2);                 // 4-note chord in 3 voices: drop the fifth
        while ((int) pcs.size() > count && count > 0) pcs.pop_back();              // (a ninth chord has five notes: root, third and seventh stay)
        const int centre = previous.empty() ? (low + high) / 2 : std::accumulate (previous.begin(), previous.end(), 0) / (int) previous.size();
        std::vector<int> best; int bestCost = 1 << 30;
        // every inversion, every octave placement of the bottom note
        for (size_t inv = 0; inv < pcs.size(); ++inv)
            for (int baseOct = low / 12 - 1; baseOct <= high / 12 + 1; ++baseOct)
            {
                std::vector<int> v;
                int last = -1;
                for (size_t k = 0; k < pcs.size(); ++k)
                {
                    int pc = pcs[(inv + k) % pcs.size()];
                    int p = baseOct * 12 + pc;
                    while (p <= last) p += 12;
                    v.push_back (p); last = p;
                }
                if (v.front() < low || v.back() > high) continue;
                int cost = 0;
                if (! previous.empty() && previous.size() == v.size())
                    for (size_t k = 0; k < v.size(); ++k) cost += std::abs (v[k] - previous[k]);
                else
                    cost = std::abs ((v.front() + v.back()) / 2 - centre) * 2;
                cost += (v.back() - v.front()) / 6;                                 // prefer close voicings
                if (cost < bestCost) { bestCost = cost; best = v; }
            }
        if (best.empty()) for (auto pc : pcs) best.push_back (low + ((pc - low) % 12 + 12) % 12);
        return best;
    }

    //==============================================================================
    struct Options
    {
        int lowNote = -1, highNote = -1;   // range for voiced chords (-1 = the role's default)
        int octaveShift = 0;
        float humanise = 0.0f;              // 0..1: small timing / velocity changes
        unsigned seed = 1;
    };

    inline std::pair<int, int> defaultRange (Role r)
    {
        switch (r)
        {
            case Role::bass:  return { 28, 55 };
            case Role::piano: return { 52, 76 };
            case Role::pluck: return { 60, 84 };
            case Role::arp:   return { 57, 84 };
        }
        return { 48, 84 };
    }

    // notes for [from, to) (beats, song time) — the result is in song beats
    // bars: the bar lines from .. to, for a time signature where the pattern does not fit a whole number of times into the bar (2026-12-26, app3-10)
    inline std::vector<Note> play (const Style& st, const std::vector<Span>& chords, double from, double to, const Options& o = {}, const std::vector<double>& bars = {})
    {
        std::vector<Note> out;
        if (chords.empty() || to <= from) return out;
        std::mt19937 rng (o.seed);
        std::uniform_real_distribution<double> uni (-1.0, 1.0);
        auto range = defaultRange (st.role);
        const int low = (o.lowNote >= 0 ? o.lowNote : range.first) + o.octaveShift * 12;
        const int high = (o.highNote >= 0 ? o.highNote : range.second) + o.octaveShift * 12;
        const bool bassRole = st.role == Role::bass;

        // where chords change inside a note, the note is re-struck on the new chord (a held note never clashes)
        auto splitAtChanges = [&] (double b, double len, std::vector<std::pair<double, double>>& parts)
        {
            parts.clear();
            double s = b;
            for (auto& c : chords)
                if (c.start > s + 1.0e-6 && c.start < b + len - 0.05) { parts.push_back ({ s, c.start - s }); s = c.start; }
            parts.push_back ({ s, b + len - s });
        };

        if (st.arp != Style::Arp::none)
        {
            std::vector<int> prev;
            int step = 0; const Span* lastChord = nullptr;
            std::vector<int> seq;
            for (double b = from; b < to - 1.0e-6; b += st.arpRate, ++step)
            {
                auto* c = chordAt (chords, b);
                if (c == nullptr) continue;
                if (c != lastChord)
                {
                    auto v = voiceChord (*c, prev, low, std::min (high, low + 14), 3);
                    prev = v; lastChord = c;
                    std::vector<int> up;
                    for (int oc = 0; oc < st.arpOctaves; ++oc) for (auto p : v) up.push_back (p + 12 * oc);
                    seq = up;
                    if (st.arp == Style::Arp::down) std::reverse (seq.begin(), seq.end());
                    if (st.arp == Style::Arp::upDown) for (int k = (int) up.size() - 2; k > 0; --k) seq.push_back (up[(size_t) k]);
                    step = 0;
                }
                int p = st.arp == Style::Arp::random ? seq[(size_t) (rng() % seq.size())] : seq[(size_t) step % seq.size()];
                const bool strong = std::fmod (b - from, 1.0) < 1.0e-6;
                out.push_back ({ b, st.arpRate * 0.9, std::clamp (p, 0, 127), strong ? 100 : 80 });
            }
        }
        else
        {
            // pattern notes grouped by start time (a chord in the pattern = notes starting together)
            std::map<long, std::vector<Note>> groups;
            for (auto& n : st.pattern) groups[(long) std::llround (n.beat * 960.0)].push_back (n);
            std::vector<int> prevVoicing;
            std::vector<std::pair<double, double>> parts;
            // where the pattern is laid: end to end from the first chord, or (3/4, 5/4 ...: app3-10) anew on every bar line, cut at the next one. A two-bar
            // pattern gives its second half to every second bar; a longer bar goes on from the start of that half
            struct Pass { double at, end, skip, len; };
            std::vector<Pass> passes;
            auto fits = [] (double a, double b) { const double k = a / b; return k > 0.5 && std::abs (k - std::round (k)) < 1.0e-4; };
            bool whole = true;
            for (size_t i = 0; i + 1 < bars.size(); ++i)
            {
                const double w = bars[i + 1] - bars[i];
                if (w > 1.0e-6) whole = whole && std::abs (w - (bars[1] - bars[0])) < 1.0e-4 && (fits (st.lengthBeats, w) || fits (w, st.lengthBeats));
            }
            if (whole)
                for (double loop = from; loop < to - 1.0e-6; loop += st.lengthBeats) passes.push_back ({ loop, to, 0.0, 1.0e12 });
            else
            {
                const int parts = std::max (1, (int) std::lround (st.lengthBeats / 4.0));
                const double part = st.lengthBeats / parts;
                for (size_t i = 0; i + 1 < bars.size(); ++i)
                    for (double at = std::max (from, bars[i]); at < std::min (to, bars[i + 1]) - 1.0e-6; at += part)
                        passes.push_back ({ at, std::min (to, bars[i + 1]), (double) ((int) i % parts) * part, part });
            }
            for (auto& pass : passes)
                for (auto& [tick, notes] : groups)
                {
                    const double in = (double) tick / 960.0 - pass.skip;
                    if (in < -1.0e-6 || in >= pass.len - 1.0e-6) continue;
                    const double b = pass.at + in, to = pass.end;               // (its notes end with the bar)
                    if (b >= to - 1.0e-6) continue;
                    // a note just before the chord change (a push, up to an 8th early) plays the coming chord
                    const Span* c = chordAt (chords, b);
                    if (auto* next = chordAt (chords, b + 0.26); next != nullptr && next != c && std::fmod (b, 1.0) > 0.4) c = next;
                    if (c == nullptr) continue;
                    const bool isChord = st.voiceLead && notes.size() >= 2;
                    if (isChord)
                    {
                        // the chord voiced once per part (a held chord re-voiced where the harmony changes)
                        double len = 0; for (auto& n : notes) len = std::max (len, n.length);
                        splitAtChanges (b, std::min (len, to - b), parts);
                        for (auto& [ps, pl] : parts)
                        {
                            const Span* pc = ps > b + 1.0e-6 ? chordAt (chords, ps) : c;
                            if (pc == nullptr) continue;
                            prevVoicing = voiceChord (*pc, prevVoicing, low, high, (int) notes.size());
                            for (size_t k = 0; k < notes.size(); ++k)
                                out.push_back ({ ps, std::min (pl, notes[k].length - (ps - b)), prevVoicing[std::min (k, prevVoicing.size() - 1)], notes[k].velocity });
                        }
                        continue;
                    }
                    for (auto& n : notes)
                    {
                        splitAtChanges (b, std::min (n.length, to - b), parts);
                        for (auto& [ps, pl] : parts)
                        {
                            const Span* pc = ps > b + 1.0e-6 ? chordAt (chords, ps) : c;
                            if (pc == nullptr) continue;
                            int pitch = mapPitch (n.pitch + o.octaveShift * 12, *pc, bassRole);
                            if (bassRole) { while (pitch > high) pitch -= 12; while (pitch < low) pitch += 12; }
                            out.push_back ({ ps, pl, pitch, n.velocity });
                        }
                    }
                }
        }
        if (o.humanise > 0)
            for (auto& n : out)
            {
                if (std::fmod (n.beat, 1.0) > 1.0e-6) n.beat += uni (rng) * 0.012 * o.humanise;
                n.velocity = std::clamp (n.velocity + (int) std::lround (uni (rng) * 8 * o.humanise), 1, 127);
            }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.beat != b.beat ? a.beat < b.beat : a.pitch < b.pitch; });
        // the same pitch twice at the same moment (a doubled voice): keep one
        out.erase (std::unique (out.begin(), out.end(), [] (const Note& a, const Note& b) { return std::abs (a.beat - b.beat) < 1.0e-6 && a.pitch == b.pitch; }), out.end());
        return out;
    }

    // a user's MIDI clip (written over C) as a style
    inline Style fromPattern (Role r, std::vector<Note> notes, double lengthBeats, bool voiced)
    {
        Style s; s.name = "My pattern"; s.role = r; s.pattern = std::move (notes); s.lengthBeats = std::max (0.25, lengthBeats);
        s.voiceLead = voiced; return s;
    }
}
