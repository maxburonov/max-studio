#pragma once
// Reading a song from its stems (user 2026-12-25 04:18, Max AI's way of working): the grid, the key, the chords, the
// form, the bass line, the drum part and the notes of every other part. Our own method (tools/rebuild, 2026-12-25):
// a note counts when two readers hear it - the note net's posteriors (given in by the app) and our own salience
// (CQT frame = sum of overtone combs, non-negative least squares) - and the song's own repeats decide the doubtful
// ones. Standard C++20; pocketfft (BSD-3) inside.
#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace maxdsp::song
{
enum class Kind { drums, percussion, bass, vocal, harmony };

struct Stem { std::string name; Kind kind = Kind::harmony; std::vector<float> x; };          // mono, 44100 Hz, all starting at the same moment
struct Note { int pitch = 60; double beat = 0, len = 0.25; int vel = 90; double sure = 1; };        // beat: from the song's first bar line
struct Chord { int root = 0; bool minor = false; };
struct Posteriors { std::vector<double> t; std::vector<float> frames, onsets; };                    // [time][88]
using NoteNet = std::function<bool (const std::vector<float>& mono22050, Posteriors&)>;

struct Part
{
    std::string name; std::vector<std::string> stems; Kind kind = Kind::harmony;
    std::vector<Note> notes; double match = 0; std::vector<int> weakBars;                           // match: chroma likeness of the notes to the stem, 0..1
    int readRaw = 0;
};
struct Song
{
    bool ok = false; std::string error;
    double bpm = 0, off = 0; std::vector<std::pair<double, double>> tempos;                         // other tempos that fit, with how well (0..1)
    std::vector<double> driftMs; double gridFit = 0; int bars = 0, loop = 8; std::map<int, double> loopLikeness;
    int tonic = 0; bool minor = false; std::vector<int> scale; std::vector<Chord> chords;          // two chords a bar
    std::vector<std::pair<int, int>> sections;                                                      // [first bar, one past the last) from 0
    std::map<std::string, std::vector<float>> level; std::map<std::string, std::vector<char>> on;   // per bar
    std::vector<Part> parts; double swing = 0;
    double sec (double beat) const { return off + beat * 60.0 / bpm; }
};

// bpmHint 0: none. progress: 0..1, false stops.
Song read (const std::vector<Stem>&, double bpmHint, const NoteNet&, const std::function<bool (float, const char*)>& progress = {});

// how well a part (beats from the song's first bar line) agrees with stems: chroma likeness, share of the sounding time that is played, per bar (-1: nothing to compare)
struct Check { double match = 0, covered = 0; std::vector<double> bar; };
Check check (const std::vector<Stem>&, const std::vector<std::string>& names, const Song&, const std::vector<Note>&);

const char* noteName (int pitchClass);

//==============================================================================
// choosing a sound by playing the part with it, and the three-sample kick (48000 Hz mono)
struct Look { std::array<float, 40> mel {}; std::vector<float> env; };
Look look (const std::vector<float>& mono48);
float lookDistance (const Look& a, const Look& ref);
struct Shot { bool ok = false; double midi = 0, clear = 0, attack = 0, length = 0; std::vector<float> x; };         // x: from its attack, peak 1
Shot shot (const std::vector<float>& mono48);
std::vector<float> retune (const std::vector<float>& x, double semitones);
std::vector<float> playPart (const Shot&, const std::vector<Note>& notesFromZero, double secPerBeat, double seconds);

struct KickInfo { bool ok = false; double sub = 0, f0 = 0, len = 0, punch = 0, crest = 0, mid = 0, click = 0, clickLen = 0; };
KickInfo kickInfo (const std::vector<float>& mono48);
struct KickPick { int sub = -1, punch = -1, click = -1; double target = 0; };
KickPick pickKick (const std::vector<KickInfo>&, int root, double bpm);
std::vector<float> layerKick (const std::vector<float>& sub, const std::vector<float>& punch, const std::vector<float>& click, double subF0, double targetHz, double bpm);
double kickCents (const std::vector<float>& mono48, double hz);          // how far a kick's body (50 - 280 ms) is from hz; -200 .. 200
std::vector<float> tunedKick (const std::vector<float>& sub, const std::vector<float>& punch, const std::vector<float>& click, double subF0, double targetHz, double bpm, double* cents = nullptr);     // layerKick, tuned by what comes out
}
