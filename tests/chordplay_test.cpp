// Chord players: every style over a progression with slash chords, 7ths, sus and a 2-beat change.
// Checks: notes on the beat are chord tones, the bass plays the slash note, ranges hold, voice leading moves little,
// no note sounds across a chord change, a user pattern follows the chords.
//   g++ -O2 -std=c++17 -Isrc tests/chordplay_test.cpp -o chordplay_test && ./chordplay_test
#include "ChordPlay.h"
#include <cstdio>
#include <set>

using namespace ChordPlay;

static int failures = 0;
static void check (bool ok, const std::string& what) { printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str()); if (! ok) ++failures; }

int main()
{
    std::vector<Span> chords;
    double b = 0;
    auto add = [&] (const char* name, double len) { Span s; ChordAI::parseChord (name, s.root, s.quality, s.bass); s.start = b; s.length = len; chords.push_back (s); b += len; };
    for (int r = 0; r < 2; ++r) { add ("C", 4); add ("G/B", 4); add ("Am7", 4); add ("Fmaj7", 2); add ("Gsus4", 2); add ("Dm7", 4); add ("E7", 4); add ("Am", 4); add ("C/E", 4); }
    const double end = b;

    auto tonesOf = [] (const Span& c) { std::set<int> s; for (auto i : ChordAI::qualities()[(size_t) c.quality].iv) s.insert ((c.root + i) % 12); if (c.bass >= 0) s.insert (c.bass); return s; };

    for (auto role : { Role::bass, Role::piano, Role::pluck, Role::arp })
        for (auto& st : styles (role))
        {
            auto notes = play (st, chords, 0, end);
            int onBeat = 0, onBeatOk = 0, outOfRange = 0, across = 0, bassSlashOk = 0, bassSlashN = 0;
            auto range = defaultRange (role);
            for (auto& n : notes)
            {
                auto* c = chordAt (chords, n.beat + 1.0e-4);
                if (c == nullptr) continue;
                if (std::fmod (n.beat, 1.0) < 1.0e-3) { ++onBeat; if (tonesOf (*c).count (n.pitch % 12)) ++onBeatOk; }
                if (n.pitch < range.first - 12 || n.pitch > range.second + 12) ++outOfRange;
                if (n.beat + n.length > c->start + c->length + 0.02) ++across;
                if (role == Role::bass && c->bass >= 0 && std::abs (n.beat - c->start) < 1.0e-3) { ++bassSlashN; if (n.pitch % 12 == c->bass) ++bassSlashOk; }
            }
            // walking bass: the 4th beat is a passing note by design
            const double need = st.name == "Walking" ? 0.70 : 0.97;
            char buf[256];
            snprintf (buf, sizeof (buf), "%-6s %-18s notes %4zu  chord tones on the beat %d/%d  out of range %d  across changes %d%s",
                      roleName (role), st.name.c_str(), notes.size(), onBeatOk, onBeat, outOfRange, across,
                      role == Role::bass ? ("  slash bass " + std::to_string (bassSlashOk) + "/" + std::to_string (bassSlashN)).c_str() : "");
            check (! notes.empty() && onBeatOk >= need * onBeat && outOfRange == 0 && across == 0 && bassSlashOk == bassSlashN, buf);
        }

    // voice leading: the top voices of "Sustained" piano move by small steps
    {
        auto st = styles (Role::piano)[0];
        auto notes = play (st, chords, 0, end);
        std::map<double, std::vector<int>> at;
        for (auto& n : notes) at[n.beat].push_back (n.pitch);
        int moves = 0, total = 0; std::vector<int> prev;
        for (auto& [beat, v] : at) { std::sort (v.begin(), v.end()); if (prev.size() == v.size()) for (size_t k = 0; k < v.size(); ++k) { total += std::abs (v[k] - prev[k]); ++moves; } prev = v; }
        check (moves > 0 && total / (double) moves <= 2.5, "piano voice leading: average move " + std::to_string (total / (double) std::max (1, moves)) + " semitones per voice");
    }

    // a user pattern written over C: C3 E3 G3 C4 8ths -> over Am7: A C E A, over G/B: bass note stays G (not a bass role)
    {
        std::vector<Note> pat { { 0, .45, 48, 100 }, { .5, .45, 52, 90 }, { 1, .45, 55, 90 }, { 1.5, .45, 60, 90 } };
        auto st = fromPattern (Role::pluck, pat, 2, false);
        auto notes = play (st, chords, 8, 12);   // Am7
        std::string got; for (auto& n : notes) if (n.beat < 10) got += std::to_string (n.pitch) + " ";
        check (got == "45 48 52 57 ", "my pattern over Am7: " + got + "(want 45 48 52 57)");
        auto bassSt = fromPattern (Role::bass, { { 0, 1.9, 36, 100 }, { 2, 1.9, 43, 90 } }, 4, false);
        auto bn = play (bassSt, chords, 4, 8);   // G/B
        check (bn.size() == 2 && bn[0].pitch % 12 == 11 && bn[1].pitch % 12 == 2, "my bass pattern over G/B: slash note B then the fifth D");
    }
    printf ("%s\n", failures == 0 ? "ALL PASS" : "SOME FAILED");
    return failures == 0 ? 0 : 1;
}
