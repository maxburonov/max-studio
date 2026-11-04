// Chord recognition accuracy test: synthetic songs (piano comping, bass, drums, a sung-like melody, detuning)
// with known chords, beat by beat.   g++ -O2 -std=c++17 -I../src chord_eval.cpp -o chord_eval && ./chord_eval
#include "ChordAI.h"
#include <cstdio>
#include <random>
#include <map>

struct Ch { int root, q, bass; int beats; };
struct Song { const char* name; double bpm; double cents; bool drums, melody; std::vector<Ch> prog; int repeats; double gain = 1, noise = 0; };

static const double SR = 44100.0;

static void addTone (std::vector<float>& y, double t0, double dur, double midi, double amp, int harmonics, double decay, double cents)
{
    auto f = 440.0 * std::pow (2.0, (midi - 69 + cents / 100.0) / 12.0);
    auto s0 = (size_t) (t0 * SR), n = (size_t) (dur * SR);
    for (size_t i = 0; i < n && s0 + i < y.size(); ++i)
    {
        double t = i / SR, env = std::exp (-t / decay) * std::min (1.0, t * 200.0) * std::min (1.0, (dur - t) * 50.0);
        double v = 0;
        for (int h = 1; h <= harmonics; ++h) v += std::sin (2 * M_PI * f * h * t) / std::pow (h, 1.3);
        y[s0 + i] += (float) (amp * env * v);
    }
}

int main (int argc, char** argv)
{
    const std::string only = argc > 1 ? argv[1] : "";
    // chord names: every recognised name reads back to the same chord
    for (int r = 0; r < 12; ++r) for (int q = 0; q < (int) ChordAI::qualities().size(); ++q) for (int b = -1; b < 12; b += 5)
    {
        auto n = ChordAI::chordName (r, q, b); int r2, q2, b2;
        if (! ChordAI::parseChord (n, r2, q2, b2) || r2 != r || q2 != q || b2 != (b == r ? -1 : b)) { printf ("FAIL parse %s\n", n.c_str()); return 1; }
    }
    using Q = int; // 0 maj 1 m 2 7 3 maj7 4 m7 5 dim 6 sus4 7 sus2
    std::vector<Song> songs {
        { "pop C G Am F",        120, 0,   true,  true,  { {0,0,-1,4},{7,0,-1,4},{9,1,-1,4},{5,0,-1,4} }, 4 },
        { "jazz Dm7 G7 Cmaj7 Am7",100, 0,  true,  false, { {2,4,-1,4},{7,2,-1,4},{0,3,-1,4},{9,4,-1,4} }, 4 },
        { "changes on beat 3",   110, 0,   true,  true,  { {0,0,-1,2},{5,0,-1,2},{7,0,-1,2},{9,1,-1,2} }, 6 },
        { "slash + sus",          96, 0,   true,  true,  { {0,0,-1,4},{0,0,4,4},{5,0,-1,4},{7,6,-1,2},{7,0,-1,2},{9,1,7,4} }, 3 },
        { "minor + dim, +30 ct",  90, 30,  true,  true,  { {9,1,-1,4},{11,5,-1,4},{4,2,-1,4},{9,1,-1,4} }, 4 },
        { "Em C G D fast",       140, -20, true,  true,  { {4,1,-1,4},{0,0,-1,4},{7,0,-1,4},{2,0,-1,4} }, 5 },
        { "sparse piano + bass",   120, 0,  false, false, { {0,0,-1,4},{7,0,-1,4},{9,1,-1,4},{5,0,-1,4},{2,4,-1,4},{7,2,-1,4},{0,0,4,4},{5,0,-1,4} }, 2 },
        { "quiet, noise, a gap",   105, 0,  true,  true,  { {2,1,-1,4},{10,0,-1,4},{-1,0,-1,4},{5,0,-1,4},{0,0,-1,4} }, 3, 0.03, 0.0005 } };

    double allBeats = 0, allOk = 0, allFam = 0;
    std::mt19937 rng (7);
    for (auto song : songs)
    {
        if (! only.empty() && std::string (song.name).find (only) == std::string::npos) continue;
        if (std::getenv ("NODRUMS")) song.drums = false;
        if (std::getenv ("NOMELODY")) song.melody = false;
        const double beatSec = 60.0 / song.bpm;
        std::vector<Ch> seq;
        for (int r = 0; r < song.repeats; ++r) for (auto& c : song.prog) seq.push_back (c);
        int totalBeats = 0; for (auto& c : seq) totalBeats += c.beats;
        std::vector<float> y ((size_t) ((totalBeats + 1) * beatSec * SR), 0.0f);
        std::vector<std::string> truth;
        int beat = 0;
        std::uniform_real_distribution<double> uni (0, 1);
        for (auto& c : seq)
        {
            auto& iv = ChordAI::qualities()[(size_t) c.q].iv;
            for (int b = 0; b < c.beats; ++b, ++beat)
            {
                truth.push_back (ChordAI::chordName (c.root, c.q, c.bass));
                if (c.root < 0) continue;   // silence
                double t = beat * beatSec;
                // piano: re-struck every 2 beats (on beat 1 of the chord too), voiced around middle C
                if (b == 0 || b % 2 == 0)
                    for (auto i : iv)
                    {
                        int pc = (c.root + i) % 12, m = 60 + pc; if (m > 67) m -= 12;
                        addTone (y, t, beatSec * std::min (2, c.beats - b) , m, 0.10, 6, 0.9, song.cents);
                    }
                // bass: 8ths on the bass note (root or slash), octave 2
                int bpc = c.bass >= 0 ? c.bass : c.root;
                for (int e = 0; e < 2; ++e) addTone (y, t + e * beatSec / 2, beatSec / 2 * 0.9, 36 + bpc, 0.16, 4, 0.4, song.cents);
                // melody: chord tones and passing notes, octave 5
                if (song.melody)
                    for (int e = 0; e < 2; ++e)
                    {
                        int pc = uni (rng) < 0.7 ? (c.root + iv[(size_t) (rng() % iv.size())]) % 12 : (int) (rng() % 12);
                        addTone (y, t + e * beatSec / 2, beatSec / 2, 72 + pc, 0.07, 3, 0.5, song.cents);
                    }
                // drums: kick 1 & 3, snare 2 & 4, hats in 8ths
                if (song.drums)
                {
                    size_t s0 = (size_t) (t * SR);
                    if (beat % 2 == 0)
                        for (size_t i = 0; i < (size_t) (0.18 * SR) && s0 + i < y.size(); ++i)
                        { double tt = i / SR; y[s0 + i] += (float) (0.5 * std::exp (-tt / 0.06) * std::sin (2 * M_PI * (50 + 80 * std::exp (-tt / 0.02)) * tt)); }
                    else
                        for (size_t i = 0; i < (size_t) (0.15 * SR) && s0 + i < y.size(); ++i)
                        { double tt = i / SR; y[s0 + i] += (float) (0.30 * std::exp (-tt / 0.05) * (uni (rng) * 2 - 1) + 0.15 * std::exp (-tt / 0.04) * std::sin (2 * M_PI * 190 * tt)); }
                    for (int e = 0; e < 2; ++e)
                    {
                        size_t h0 = (size_t) ((t + e * beatSec / 2) * SR);
                        for (size_t i = 0; i < (size_t) (0.04 * SR) && h0 + i < y.size(); ++i)
                            y[h0 + i] += (float) (0.10 * std::exp (-(i / SR) / 0.012) * (uni (rng) * 2 - 1));
                    }
                }
            }
        }
        for (auto& v : y) v = (float) (v * song.gain + song.noise * (uni (rng) * 2 - 1));
        std::vector<double> beats;
        for (int b = 0; b <= totalBeats; ++b) beats.push_back (b * beatSec);
        ChordAI::Analyser an (beats, 4);
        an.add (y.data(), y.size(), SR, 0.0);
        auto res = an.finish();

        int ok = 0, fam = 0;
        std::vector<std::string> got ((size_t) totalBeats, "N");
        for (auto& c : res.chords)
            for (int b = (int) std::ceil (c.startBeat); b < (int) std::ceil (c.startBeat + c.lengthBeats) && b < totalBeats; ++b) got[(size_t) b] = c.name;
        auto family = [] (const std::string& n) { auto s = n.substr (0, n.find ('/')); bool minor = s.size() > 1 && s.find ('m') != std::string::npos && s.find ("maj") == std::string::npos;
                                                  auto root = s.substr (0, (s.size() > 1 && (s[1] == '#' || s[1] == 'b')) ? 2 : 1); return root + (minor ? "m" : (s.find ("dim") != std::string::npos ? "dim" : "")); };
        std::string firstErrs;
        for (int b = 0; b < totalBeats; ++b)
        {
            if (got[(size_t) b] == truth[(size_t) b]) ++ok;
            else if (firstErrs.size() < 160) firstErrs += " b" + std::to_string (b) + ":" + truth[(size_t) b] + "->" + got[(size_t) b];
            if (family (got[(size_t) b]) == family (truth[(size_t) b])) ++fam;
        }
        printf ("%-24s exact %5.1f%%  root+maj/min %5.1f%%  key %s%s  tune %+.0f ct  chords %zu |%s\n", song.name, 100.0 * ok / totalBeats, 100.0 * fam / totalBeats,
                ChordAI::pcNames[std::max (0, res.keyRoot)], res.keyMinor ? "m" : "", res.tuningCents, res.chords.size(), firstErrs.c_str());
        allBeats += totalBeats; allOk += ok; allFam += fam;
    }
    printf ("ALL exact %.1f%%  root+maj/min %.1f%%\n", 100.0 * allOk / allBeats, 100.0 * allFam / allBeats);
}
