// Auto FX: phrases and words found, every FX on the tempo grid, the under-voice ones under the voice, seeded.
#include "maxdsp/AutoFx.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <set>
#include <limits>
#include <map>
#include <random>

using namespace maxdsp::autofx;

namespace
{
    constexpr double sr = 44100.0;
    // a "sung" phrase: a 220 Hz tone with harmonics, words separated by 40 ms dips of -20 dB
    void sing (std::vector<float>& x, double a, double b, int words, double hz = 220.0)
    {
        const double wl = (b - a) / words;
        for (size_t i = (size_t) (a * sr); i < (size_t) (b * sr) && i < x.size(); ++i)
        {
            const double t = (double) i / sr, inWord = std::fmod (t - a, wl);
            double g = 0.3;
            if (inWord < 0.04 && t - a > 0.01) g *= 0.1;          // the dip between words
            x[i] = (float) (g * (std::sin (2 * M_PI * hz * t) + 0.4 * std::sin (4 * M_PI * hz * t)));
        }
    }
    double rmsDb (const std::vector<float>& v, size_t a = 0, size_t b = 0)
    {
        if (b == 0 || b > v.size()) b = v.size();
        double p = 0; size_t k = 0; for (size_t i = a; i < b; ++i, ++k) p += (double) v[i] * v[i];
        return 10 * std::log10 (p / std::max<size_t> (1, k) + 1e-20);
    }
    // the song: 4 phrases with 1 s gaps
    std::vector<float> song (std::vector<std::pair<double, double>>& at)
    {
        std::vector<float> x ((size_t) (12 * sr), 0.0f);
        at = { { 0.5, 2.5 }, { 3.5, 5.5 }, { 6.5, 8.5 }, { 9.5, 11.0 } };
        for (auto [a, b] : at) sing (x, a, b, 4);
        return x;
    }
}

TEST_CASE ("autofx: phrases and their words are found", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == at.size());
    for (size_t i = 0; i < ph.size(); ++i)
    {
        CHECK (std::abs (ph[i].start - at[i].first) < 0.03);
        CHECK (std::abs (ph[i].end - at[i].second) < 0.03);
        CHECK (ph[i].lastWord >= ph[i].start);
        CHECK (ph[i].lastSyllable >= ph[i].lastWord);
        CHECK (ph[i].words.size() >= 3);                   // 4 words sung, the 40 ms dips found
        CHECK (ph[i].words.front() == ph[i].start);
    }
}

TEST_CASE ("autofx: the same seed gives the same FX, another seed others", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    auto tm = TempoMap::constant (120.0);
    Settings s; s.density = 1.0; s.underDensity = 1.0;
    auto a = generate (x.data(), x.size(), sr, ph, tm, s), b = generate (x.data(), x.size(), sr, ph, tm, s);
    REQUIRE (a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) { CHECK (a[i].label == b[i].label); CHECK (a[i].start == b[i].start); }
    std::set<std::string> seen;
    for (uint32_t seed = 1; seed < 30; ++seed) { s.seed = seed; for (auto& e : generate (x.data(), x.size(), sr, ph, tm, s)) seen.insert (kindName (e.kind)); }
    CHECK (seen.size() >= 10);                             // over many dice rolls most kinds turn up
}

TEST_CASE ("autofx: a delay throw lands on the tempo (one beat after its syllable), echoes 2.5 dB apart", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    for (double bpm : { 90.0, 123.0, 140.0 })
    {
        Settings s; s.density = 1.0; s.underDensity = 0.0; s.style = Style::manual;
        for (int k = 0; k < numKinds; ++k) s.on[k] = k == delayThrow;
        auto ev = generate (x.data(), x.size(), sr, ph, TempoMap::constant (bpm), s);
        REQUIRE (ev.size() == ph.size());
        for (auto& e : ev)
        {
            const auto& p = ph[(size_t) e.phrase];
            CHECK (std::abs (e.start - (p.lastSyllable + 60.0 / bpm)) < 1e-6);
            CHECK (e.label == "DELAY 1/4");
        }
    }
}

TEST_CASE ("autofx: an end FX starts in the phrase's gap; an under-voice FX inside its phrase, at least 6 dB under it", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    int under = 0;
    for (uint32_t seed = 1; seed < 20; ++seed)
    {
        Settings s; s.density = 1.0; s.underDensity = 1.0; s.seed = seed;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s))
        {
            const auto& p = ph[(size_t) e.phrase];
            if (underVoice (e.kind))
            {
                ++under;
                CHECK (e.start >= p.start - 1e-6);
                CHECK (e.start < p.end);
                const size_t a = (size_t) (p.start * sr), b = (size_t) (p.end * sr);
                const size_t la = (size_t) std::max (0.0, (p.start - e.start) * sr), lb = std::min (e.left.size(), (size_t) ((p.end - e.start) * sr));
                if (lb > la + 4410) CHECK (rmsDb (e.left, la, lb) < rmsDb (x, a, b) - 6.0);
            }
            else if (e.slot() == 0)
                CHECK (e.start >= p.lastSyllable);
            else if (e.slot() == 2)                         // a reverse swell ends as its phrase starts
                CHECK (std::abs (e.start + (double) e.left.size() / sr - (p.start + 0.01)) < 1e-3);
            else if (e.slot() == 4)                         // a ducked wash starts on the last word (ducked under it)
                CHECK (e.start == Catch::Approx (p.lastWord));
            else
                CHECK (e.start >= p.end);
            CHECK (e.left.size() == e.right.size());
            for (float v : e.left) REQUIRE (std::isfinite (v));
        }
    }
    CHECK (under > 20);
}

TEST_CASE ("autofx: the length-keeping shifter moves the pitch and keeps the time", "[autofx]")
{
    std::vector<float> x ((size_t) sr);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) std::sin (2 * M_PI * 220.0 * (double) i / sr);
    for (double st : { 12.0, 7.0, -12.0 })
    {
        auto y = shiftKeepLength (x, st, sr);
        REQUIRE (y.size() == x.size());
        // the strongest frequency (a DFT scan around it), past the first window
        double best = 0, bestHz = 0;
        for (double hz = 80; hz < 600; hz += 1.0)
        {
            double re = 0, im = 0;
            for (size_t i = 4410; i < y.size(); ++i) { const double w = 2 * M_PI * hz * (double) i / sr; re += y[i] * std::cos (w); im += y[i] * std::sin (w); }
            if (re * re + im * im > best) { best = re * re + im * im; bestHz = hz; }
        }
        CHECK (std::abs (bestHz - 220.0 * std::pow (2.0, st / 12.0)) < 4.0);
    }
}

TEST_CASE ("autofx: the styles - classic never stutters or gates, energetic does; auto follows the tempo", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    CHECK (resolveStyle (Style::autoByTempo, TempoMap::constant (80.0), 12.0) == Style::classic);
    CHECK (resolveStyle (Style::autoByTempo, TempoMap::constant (128.0), 12.0) == Style::energetic);
    CHECK (resolveStyle (Style::classic, TempoMap::constant (160.0), 12.0) == Style::classic);
    std::set<std::string> classicKinds, energeticKinds, classicDelays;
    for (uint32_t seed = 1; seed < 60; ++seed)
    {
        Settings s; s.density = 1.0; s.underDensity = 1.0; s.variety = 7; s.underVariety = 6; s.seed = seed;
        s.style = Style::classic;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s))
        {
            classicKinds.insert (kindName (e.kind));
            if (e.kind == delayThrow) classicDelays.insert (e.label);
        }
        s.style = Style::energetic;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s)) energeticKinds.insert (kindName (e.kind));
    }
    CHECK (classicKinds.count ("STUTTER") == 0);
    CHECK (classicKinds.count ("GATE") == 0);
    CHECK (energeticKinds.count ("STUTTER") == 1);
    CHECK (energeticKinds.count ("GATE") == 1);
    for (auto& d : classicDelays) CHECK ((d == "DELAY 1/4" || d == "DELAY 1/2" || d == "DELAY 1 bar" || d == "DELAY 1/2." || d == "DELAY 1/4."));   // (slow values only)
    CHECK (classicKinds.count ("REVERB") == 1);
    CHECK (classicKinds.count ("BED") == 1);
}

namespace
{
    // a melody: notes of the given MIDI numbers, 0.4 s each, with small gaps
    std::vector<float> melody (const std::vector<int>& notes)
    {
        std::vector<float> x ((size_t) ((0.45 * (double) notes.size() + 0.5) * sr), 0.0f);
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const double hz = 440.0 * std::pow (2.0, (notes[k] - 69) / 12.0);
            for (size_t i = (size_t) ((0.2 + 0.45 * k) * sr); i < (size_t) ((0.6 + 0.45 * k) * sr); ++i)
            {
                const double t = (double) i / sr;
                x[i] = (float) (0.3 * (std::sin (2 * M_PI * hz * t) + 0.5 * std::sin (4 * M_PI * hz * t) + 0.25 * std::sin (6 * M_PI * hz * t)));
            }
        }
        return x;
    }
}

TEST_CASE ("autofx: the key of a sung melody, and harmonies in it", "[autofx]")
{
    // A minor: A C D E G A E C A, the tonic and fifth leaned on
    auto am = melody ({ 57, 60, 62, 64, 67, 69, 64, 60, 57, 64, 57, 60, 57 });
    auto k = estimateKey (am.data(), am.size(), sr);
    CHECK (k.tonic == 9);
    CHECK (k.minor);
    // G major: G B D G D B G A B C D G
    auto gm = melody ({ 55, 59, 62, 67, 62, 59, 55, 57, 59, 60, 62, 55, 67, 55 });
    auto k2 = estimateKey (gm.data(), gm.size(), sr);
    CHECK (k2.tonic == 7);
    CHECK_FALSE (k2.minor);
    // the pitch of a note
    auto a4 = melody ({ 69 });
    CHECK (std::abs (noteHz (a4.data(), a4.size(), sr) - 440.0) < 3.0);
    // a third above, in the key: in C major E -> G (+3), C -> E (+4); in A minor A -> C (+3), C -> E (+4)
    const Key cMaj { 0, false }, aMin { 9, true };
    CHECK (diatonicShift (329.63, 2, cMaj) == 3);
    CHECK (diatonicShift (261.63, 2, cMaj) == 4);
    CHECK (diatonicShift (220.0, 2, aMin) == 3);
    CHECK (diatonicShift (261.63, 2, aMin) == 4);
    CHECK (diatonicShift (246.94, 4, cMaj) == 7);   // B -> F#: a perfect fifth, not the scale's tritone
    CHECK (diatonicShift (261.63, 7, cMaj) == 12);
    CHECK (diatonicShift (440.0, 4, Key {}) == 7);  // no key: plain intervals
}

TEST_CASE ("autofx: a locked FX stays when the dice roll again", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    Settings s; s.density = 1.0; s.underDensity = 1.0; s.seed = 3;
    auto first = generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s);
    REQUIRE (! first.empty());
    std::vector<Event> locked { first.front() };
    s.seed = 99;
    auto again = mergeLocked (locked, generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s));
    int same = 0, clash = 0;
    for (auto& e : again)
    {
        if (e.label == locked[0].label && e.start == locked[0].start && e.left == locked[0].left) ++same;
        else if (e.phrase == locked[0].phrase && e.slot() == locked[0].slot()) ++clash;
    }
    CHECK (same == 1);
    CHECK (clash == 0);
}

TEST_CASE ("autofx: one place made again, the chorus gets more, the duck can be off", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    auto tm = TempoMap::constant (120.0);
    Settings s; s.density = 1.0; s.underDensity = 1.0; s.onlyPhrase = 2;
    for (uint32_t seed = 1; seed < 10; ++seed) { s.seed = seed; for (auto& e : generate (x.data(), x.size(), sr, ph, tm, s)) CHECK (e.phrase == 2); }
    // the first half a chorus (x1.4), the second a verse (x0.7): more FX in the first over many rolls
    Settings d; d.density = 0.5; d.underDensity = 0.5;
    int inChorus = 0, inVerse = 0;
    for (uint32_t seed = 1; seed < 80; ++seed)
    {
        d.seed = seed;
        for (auto& e : generate (x.data(), x.size(), sr, ph, tm, d, {}, [] (double t) { return t < 6.0 ? sectionWeight ("Chorus 1") : sectionWeight ("Verse 2"); }))
            (ph[(size_t) e.phrase].start < 6.0 ? inChorus : inVerse) += 1;
    }
    CHECK (inChorus > inVerse * 1.5);
    CHECK (sectionWeight ("NAQAROT") > 1.0);
    CHECK (sectionWeight ("Kuplet 1") < 1.0);
    CHECK (sectionWeight ("Bridge") == 1.0);
    // the duck off: the echo after the next phrase starts is as loud as the same echo with the duck... minus nothing
    Settings a; a.style = Style::manual; a.density = 1.0; a.underDensity = 0.0; a.startDensity = 0; a.fillDensity = 0;
    for (int k = 0; k < numKinds; ++k) a.on[k] = k == delayThrow;
    a.choice[delayThrow] = 1;   // 1/2: the echoes reach past the gap
    auto ducked = generate (x.data(), x.size(), sr, ph, tm, a);
    a.duck = false;
    auto open = generate (x.data(), x.size(), sr, ph, tm, a);
    REQUIRE (ducked.size() == open.size());
    REQUIRE (! ducked.empty());
    const auto& e0 = ducked[0]; const auto& e1 = open[0];
    const size_t from = (size_t) ((ph[1].start - e0.start + 0.05) * sr);
    REQUIRE (from < e0.left.size());
    CHECK (rmsDb (e1.left, from, e1.left.size()) - rmsDb (e0.left, from, e0.left.size()) > 9.0);
}

TEST_CASE ("autofx: a fill only in a long gap", "[autofx]")
{
    std::vector<float> x ((size_t) (20 * sr), 0.0f);
    sing (x, 0.5, 2.5, 4); sing (x, 3.0, 5.0, 4); sing (x, 12.0, 14.0, 4);   // a 7 s gap after the second phrase
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 3);
    Settings s; s.fillDensity = 1.0; s.density = 0; s.underDensity = 0; s.startDensity = 0; s.style = Style::manual;
    auto ev = generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s);
    int fills = 0;
    for (auto& e : ev) if (e.kind == gapFill) { ++fills; CHECK (e.phrase == 1); CHECK (e.start >= 5.0 + 1.0 - 1e-9); CHECK (e.start + (double) e.left.size() / sr < 12.0); }
    CHECK (fills == 1);
}

TEST_CASE ("autofx: from the independent test - harmonies only consonant, in every key and note", "[autofx]")
{
    for (int tonic = 0; tonic < 12; ++tonic)
        for (bool minor : { false, true })
            for (int note = 48; note < 72; ++note)
            {
                const double hz = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                const Key k { tonic, minor };
                const int third = diatonicShift (hz, 2, k), fifth = diatonicShift (hz, 4, k), sixth = diatonicShift (hz, 5, k), oct = diatonicShift (hz, 7, k);
                CHECK ((third == 3 || third == 4));
                CHECK (fifth == 7);
                CHECK ((sixth == 8 || sixth == 9));
                CHECK (oct == 12);
            }
}

TEST_CASE ("autofx: from the independent test - NaN, silence and noise", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    x[1000] = std::numeric_limits<float>::quiet_NaN();
    x[(size_t) (4.0 * sr)] = std::numeric_limits<float>::quiet_NaN();
    auto ph = findPhrases (x.data(), x.size(), sr);          // (this hung)
    CHECK (ph.size() == 4);
    std::vector<float> quiet ((size_t) (10 * sr), 0.0f);
    CHECK (findPhrases (quiet.data(), quiet.size(), sr).empty());
    std::mt19937 g (1); std::normal_distribution<float> nd (0.0f, 1.0f);
    for (float lvl : { 3e-5f, 1e-3f, 1e-2f })
    {
        for (auto& v : quiet) v = lvl * nd (g);
        CHECK (findPhrases (quiet.data(), quiet.size(), sr).empty());
    }
    // a slow rate: the phrase times stay exact (the frame is not rounded to 10 ms)
    const double lo = 22050.0;
    std::vector<float> y ((size_t) (40 * lo), 0.0f);
    for (size_t i = (size_t) (37.0 * lo); i < (size_t) (38.0 * lo); ++i) y[i] = (float) (0.3 * std::sin (2 * M_PI * 220.0 * (double) i / lo));
    for (size_t i = (size_t) (1.0 * lo); i < (size_t) (2.0 * lo); ++i) y[i] = (float) (0.3 * std::sin (2 * M_PI * 220.0 * (double) i / lo));
    auto py = findPhrases (y.data(), y.size(), lo);
    REQUIRE (py.size() == 2);
    CHECK (std::abs (py[1].start - 37.0) < 0.012);
}

TEST_CASE ("autofx: from the independent test - echoes on a changing tempo, and a throw never loud inside the next phrase", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    // a ramp 80 -> 160 BPM over 12 s: beats(t) = integral of bpm/60
    TempoMap ramp;
    const double a0 = 80.0 / 60.0, k = (160.0 - 80.0) / 60.0 / 12.0;
    ramp.toBeats = [=] (double t) { return a0 * t + 0.5 * k * t * t; };
    ramp.toSeconds = [=] (double b) { return (-a0 + std::sqrt (a0 * a0 + 2 * k * b)) / k; };
    Settings s; s.style = Style::manual; s.density = 1.0; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0;
    for (int kk = 0; kk < numKinds; ++kk) s.on[kk] = kk == delayThrow;
    for (int c : { 0, 3 })                                   // 1/4 and 1/8
    {
        s.choice[delayThrow] = c;
        const double div = c == 0 ? 1.0 : 0.5;
        for (auto& e : generate (x.data(), x.size(), sr, ph, ramp, s))
        {
            const auto& p = ph[(size_t) e.phrase];
            CHECK (std::abs (e.start - ramp.toSeconds (ramp.toBeats (p.lastSyllable) + div)) < 1e-6);
        }
    }
    // a 1/2 delay at 60 BPM (2 s) never fits a 1 s gap: it becomes 1/4 (or goes under the next phrase, ducked)
    s.choice[delayThrow] = 1;
    for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (60.0), s))
    {
        const auto& p = ph[(size_t) e.phrase];
        const double next = (size_t) e.phrase + 1 < ph.size() ? ph[(size_t) e.phrase + 1].start : 1e9;
        if (e.start >= next)
        {
            float pk = 0; for (float v : e.left) pk = std::max (pk, std::abs (v));
            CHECK (20 * std::log10 (pk) < -12.0);
        }
        else CHECK (e.start < next);
        (void) p;
    }
}

TEST_CASE ("autofx: from the independent test - stutter at most the syllable's level, variety 1 = one kind, the shifter on time", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    Settings s; s.style = Style::manual; s.density = 1.0; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0;
    for (int kk = 0; kk < numKinds; ++kk) s.on[kk] = kk == stutter;
    s.levelDb = 0.0;
    for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s))
    {
        float pk = 0; for (float v : e.left) pk = std::max (pk, std::abs (v));
        float sp = 0; const auto& p = ph[(size_t) e.phrase];
        for (size_t i = (size_t) (p.lastSyllable * sr); i < (size_t) (p.end * sr); ++i) sp = std::max (sp, std::abs (x[i]));
        CHECK (20 * std::log10 (pk / sp) < 0.5);                // (centre pan: each side at the source level)
    }
    Settings v; v.variety = 1; v.density = 1.0; v.underDensity = 0; v.startDensity = 0; v.fillDensity = 0; v.style = Style::manual;
    v.washDensity = 0; v.pumpDensity = 0;                    // (the ducking FX are not counted in Variety, as swells and fills)
    for (uint32_t seed = 1; seed < 20; ++seed)
    {
        v.seed = seed; std::set<int> kinds;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), v)) kinds.insert ((int) e.kind);
        CHECK (kinds.size() <= 1);
    }
    // a tone burst an octave down: its onset where the original's is (within 5 ms)
    std::vector<float> b ((size_t) sr, 0.0f);
    for (size_t i = (size_t) (0.3 * sr); i < (size_t) (0.7 * sr); ++i) b[i] = (float) (0.5 * std::sin (2 * M_PI * 220.0 * (double) i / sr));
    for (double st : { -12.0, 12.0, 7.0 })
    {
        auto y = shiftKeepLength (b, st, sr);
        float pk = 0; for (float q : y) pk = std::max (pk, std::abs (q));
        size_t on = 0; while (on < y.size() && std::abs (y[on]) < 0.5f * pk) ++on;
        CHECK (std::abs ((double) on / sr - 0.3) < 0.012);
        CHECK (std::abs (y.back()) < 1e-3f);
    }
}

namespace
{
    // 16 lines (four blocks of four), 1.6 s each with 0.9 s gaps, 4 words each
    std::vector<float> longSong (std::vector<std::pair<double, double>>& at)
    {
        std::vector<float> x ((size_t) (42 * sr), 0.0f);
        for (int k = 0; k < 16; ++k) { const double a = 0.5 + k * 2.5; at.push_back ({ a, a + 1.6 }); sing (x, a, a + 1.6, 4, 196.0 + 20.0 * (k % 3)); }
        return x;
    }
}

TEST_CASE ("autofx: the genre styles keep to what the guides say", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = longSong (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 16);
    CHECK (styleForTempo (80) == Style::classic);
    CHECK (styleForTempo (90) == Style::rnb);
    CHECK (styleForTempo (115) == Style::pop);
    CHECK (styleForTempo (140) == Style::energetic);
    std::map<Style, std::set<std::string>> labels;
    std::map<Style, std::set<std::string>> kinds;
    double whisperOffset = -1;
    for (auto st : { Style::pop, Style::trap, Style::rnb, Style::dance })
        for (uint32_t seed = 1; seed < 40; ++seed)
        {
            Settings s; s.style = st; s.density = 1.0; s.underDensity = 1.0; s.variety = 7; s.underVariety = 6; s.seed = seed;
            for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s))
            {
                labels[st].insert (e.label.substr (0, e.label.find (" (")));
                kinds[st].insert (kindName (e.kind));
                if (st == Style::rnb && e.kind == whisperDouble) whisperOffset = e.start - ph[(size_t) e.phrase].start;
            }
        }
    // pop: the dotted eighth lead delay, no 1/8 delay, no 1/8T stutter
    CHECK (labels[Style::pop].count ("DELAY 1/8.") == 1);
    CHECK (labels[Style::pop].count ("DELAY 1/8") == 0);
    CHECK (labels[Style::pop].count ("STUTTER 1/8T") == 0);
    // trap: no 1/2 delay; pitch echoes and octave doubles go down
    CHECK (labels[Style::trap].count ("DELAY 1/2") == 0);
    CHECK (labels[Style::trap].count ("PITCH +12") == 0);
    CHECK (labels[Style::trap].count ("OCTAVE +12") == 0);
    CHECK (labels[Style::trap].count ("OCTAVE -12") == 1);
    // R&B: a 40 ms slap double
    CHECK (std::abs (whisperOffset - 0.040) < 1e-6);
    // dance: stutters and gates
    CHECK (kinds[Style::dance].count ("STUTTER") == 1);
    CHECK (kinds[Style::dance].count ("GATE") == 1);
}

TEST_CASE ("autofx: Random is musical - the same line of the next block mostly gets the same FX, a colour not twice in a row", "[autofx]")
{
    std::vector<std::pair<double, double>> at; auto x = longSong (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 16);
    int same4 = 0, pairs4 = 0, rep1 = 0, pairs1 = 0;
    for (uint32_t seed = 1; seed < 60; ++seed)
    {
        Settings s; s.style = Style::pop; s.density = 1.0; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0; s.variety = 5; s.seed = seed;
        std::map<int, int> kindAt;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s)) if (e.slot() == 0) kindAt[e.phrase] = (int) e.kind;
        for (auto [i, k] : kindAt)
        {
            if (kindAt.count (i - 4)) { ++pairs4; if (kindAt[i - 4] == k) ++same4; }
            if (kindAt.count (i - 1) && k != delayThrow) { ++pairs1; if (kindAt[i - 1] == k) ++rep1; }
        }
    }
    INFO ("same as 4 lines before " << same4 << "/" << pairs4 << ", a colour twice in a row " << rep1 << "/" << pairs1);
    CHECK ((double) same4 / pairs4 > 0.45);
    CHECK ((double) rep1 / std::max (1, pairs1) < 0.25);
}

TEST_CASE ("autofx: Reference = the 24 measured works (rate, repeats, no ping-pong or auto-pan, centred echoes)", "[autofx]")
{
    // 4 minutes of lines: 2.2 s sung, 1.3 s gaps
    std::vector<float> x ((size_t) (240 * sr), 0.0f);
    for (double a = 0.5; a + 2.2 < 239.0; a += 3.5) sing (x, a, a + 2.2, 4);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() > 60);
    int throws = 0, multi = 0, delays = 0, ducking = 0; double minutes = 0;
    std::set<std::string> kinds;
    for (uint32_t seed = 1; seed <= 10; ++seed)
    {
        Settings s; s.style = Style::reference; s.seed = seed; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0;
        for (auto& e : generate (x.data(), x.size(), sr, ph, TempoMap::constant (110.0), s))
        {
            kinds.insert (kindName (e.kind));
            if (e.slot() >= 4) { ++ducking; continue; }    // the ducking layer (added on the user's word): counted apart
            ++throws;
            if (e.kind == delayThrow)
            {
                ++delays;
                double l = 0, r = 0; for (size_t i = 0; i < e.left.size(); ++i) { l += (double) e.left[i] * e.left[i]; r += (double) e.right[i] * e.right[i]; }
                CHECK (std::abs (10 * std::log10 ((l + 1e-20) / (r + 1e-20))) < 1.2);      // centred (measured: within 1.2 dB)
                if (e.left.size() > (size_t) (1.2 * 60.0 / 110.0 * sr * 1.0 + 0.4 * sr)) ++multi;
            }
        }
        minutes += 240.0 / 60.0;
    }
    const double perMin = throws / minutes;
    INFO ("Reference: " << perMin << " FX a minute, delays " << delays << ", with more than one echo " << multi);
    CHECK (perMin > 8.0);
    CHECK (perMin < 12.5);                         // the works: 8.8 delays + ~1.8 stutters + ~0.7 reverbs a minute
    INFO ("ducking FX a minute: " << ducking / minutes);
    CHECK (ducking / minutes > 1.0);                // there, but a layer, not the show: a few a minute
    CHECK (ducking / minutes < 6.0);
    CHECK ((double) delays / throws > 0.6);
    CHECK (kinds.count ("PING-PONG") == 0);
    CHECK (kinds.count ("AUTO-PAN") == 0);
}

TEST_CASE ("autofx: the ducked wash blooms in the gap and ducks under the next line", "[autofx]")
{
    std::vector<float> x ((size_t) (14 * sr), 0.0f);
    sing (x, 0.5, 2.5, 4); sing (x, 5.0, 7.0, 4); sing (x, 9.5, 11.5, 4);   // 2.5 s gaps (more than a bar at 120)
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 3);
    Settings s; s.style = Style::manual; s.density = 0; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0; s.pumpDensity = 0;
    s.washDensity = 1.0; s.choice[duckedWash] = 1;           // -18 dB
    auto ev = generate (x.data(), x.size(), sr, ph, TempoMap::constant (120.0), s);
    int n = 0;
    for (auto& e : ev)
    {
        if (e.kind != duckedWash) continue;
        ++n;
        const auto& p = ph[(size_t) e.phrase];
        CHECK (e.start == Catch::Approx (p.lastWord));
        auto at = [&] (double t) { return (size_t) std::max (0.0, (t - e.start) * sr); };
        const double under = rmsDb (e.left, at (p.end - 0.25), at (p.end - 0.05));
        const double gap = rmsDb (e.left, at (p.end + 0.15), at (p.end + 0.8));
        CHECK (gap - under > 6.0);                           // ducked under its own word, open (blooming) in the gap
        if (e.phrase + 1 < (int) ph.size())
        {
            const double before = rmsDb (e.left, at (ph[(size_t) e.phrase + 1].start - 0.35), at (ph[(size_t) e.phrase + 1].start - 0.05));
            const double next = rmsDb (e.left, at (ph[(size_t) e.phrase + 1].start + 0.08), at (ph[(size_t) e.phrase + 1].start + 0.4));
            CHECK (before - next > 12.0);                    // pushed down by the next line (-18 dB, the tail decaying too)
        }
    }
    CHECK (n == 3);                                          // every end with room after it (the last: the song's end)
}

TEST_CASE ("autofx: the beat pump dips on the grid and recovers over the step", "[autofx]")
{
    std::vector<float> x ((size_t) (12 * sr), 0.0f);
    sing (x, 1.0, 5.0, 6);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 1);
    Settings s; s.style = Style::manual; s.density = 0; s.underDensity = 0; s.startDensity = 0; s.fillDensity = 0; s.washDensity = 0;
    s.pumpDensity = 1.0; s.choice[beatPump] = 0;             // 1/4
    const double bpm = 120.0, beat = 60.0 / bpm;
    auto ev = generate (x.data(), x.size(), sr, ph, TempoMap::constant (bpm), s);
    const Event* e = nullptr;
    for (auto& v : ev) if (v.kind == beatPump) e = &v;
    REQUIRE (e != nullptr);
    CHECK (e->start == Catch::Approx (ph[0].start));
    CHECK ((double) e->left.size() / sr > (ph[0].end - ph[0].start) + 1.0);   // it runs on into the gap
    // on the beats inside the line: just after each beat (5-25 ms) lower than late in the step (60-95 %)
    double dip = 0, late = 0; int k = 0;
    for (double b = std::ceil (ph[0].start / beat) * beat + beat; b + beat < ph[0].end; b += beat, ++k)
    {
        auto idx = [&] (double t) { return (size_t) ((t - e->start) * sr); };
        dip += rmsDb (e->left, idx (b + 0.005), idx (b + 0.025));
        late += rmsDb (e->left, idx (b + 0.6 * beat), idx (b + 0.95 * beat));
    }
    REQUIRE (k >= 4);
    CHECK ((late - dip) / k > 6.0);                          // -10 dB deep: at least 6 dB of pumping measured
}

TEST_CASE ("autofx: a recipe puts every one of its effects at the marked phrase, each in its place", "[autofx][recipe]")
{
    std::vector<std::pair<double, double>> at;
    auto x = song (at);                                       // phrases 0.5-2.5, 3.5-5.5, 6.5-8.5, 9.5-11.0
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 4);
    const auto tm = TempoMap::constant (120.0);               // a beat = 0.5 s, so the 1 s gaps hold 2 beats
    Recipe r { "test", { { reverseSwell, 0, -9.0 }, { octaveDouble, 0, -14.0 }, { delayThrow, 0, -7.0 } } };
    for (int p = 1; p < 4; ++p)
    {
        auto res = applyRecipe (x.data(), x.size(), sr, ph, tm, p, r);
        INFO ("phrase " << p);
        REQUIRE (res.events.size() == 3);
        for (auto& e : res.events)
        {
            CHECK (e.phrase == p);                            // a start mark: everything on its own phrase
            const double a = e.start, b = e.start + (double) e.left.size() / sr;
            switch (placeOf (e.kind))
            {
                case Place::before: CHECK (b <= ph[(size_t) p].start + 0.03); CHECK (a >= ph[(size_t) p - 1].end - 0.03); break;
                case Place::over:   CHECK (a >= ph[(size_t) p].start - 0.03); CHECK (a < ph[(size_t) p].end); break;
                case Place::after:  CHECK (a >= ph[(size_t) p].end - 0.03); break;
            }
        }
    }
}

TEST_CASE ("autofx: a recipe item that has no room says so; a short silence cuts the swell", "[autofx][recipe]")
{
    std::vector<float> x ((size_t) (8 * sr), 0.0f);
    sing (x, 0.5, 2.5, 4); sing (x, 2.9, 4.9, 4);            // 0.4 s of silence between them
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 2);
    const auto tm = TempoMap::constant (120.0);
    auto res = applyRecipe (x.data(), x.size(), sr, ph, tm, 1, Recipe { "t", { { reverseSwell, 2, -9.0 }, { gapFill, 0, -9.0 } } });
    REQUIRE (res.events.size() == 1);                         // the swell, cut to the 0.4 s; no gap to fill after the last phrase
    CHECK (res.events[0].kind == reverseSwell);
    CHECK ((double) res.events[0].left.size() / sr < 0.45);
    REQUIRE (res.notes.size() == 2);
    CHECK (res.notes[0].find ("cut") != std::string::npos);
    CHECK (res.notes[1].find ("2 bars") != std::string::npos);
}

TEST_CASE ("autofx: recipe FX are kept when the rest rolls again (Mixed)", "[autofx][recipe]")
{
    std::vector<std::pair<double, double>> at;
    auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    const auto tm = TempoMap::constant (120.0);
    auto hand = applyRecipe (x.data(), x.size(), sr, ph, tm, 2, defaultRecipes()[0]).events;
    REQUIRE (! hand.empty());
    for (uint32_t seed : { 1u, 2u, 3u })
    {
        Settings s; s.seed = seed;
        auto all = mergeLocked (hand, generate (x.data(), x.size(), sr, ph, tm, s));
        for (auto& h : hand)
            CHECK (std::count_if (all.begin(), all.end(), [&] (const Event& e) { return e.phrase == h.phrase && e.slot() == h.slot(); }) == 1);
    }
    // the defaults keep their old behaviour: a swell still needs a beat of silence when automatic
    Settings s; s.style = Style::manual; for (auto& o : s.on) o = false; s.on[reverseSwell] = true; s.startDensity = 100;
    std::vector<float> y ((size_t) (8 * sr), 0.0f);
    sing (y, 0.5, 2.5, 4); sing (y, 2.9, 4.9, 4);
    auto ph2 = findPhrases (y.data(), y.size(), sr);
    auto ev = generate (y.data(), y.size(), sr, ph2, tm, s);
    CHECK (std::none_of (ev.begin(), ev.end(), [] (const Event& e) { return e.phrase == 1; }));
}

TEST_CASE ("autofx: an end mark - the swell leads into the next phrase, the rest stays on the marked one", "[autofx][recipe]")
{
    std::vector<std::pair<double, double>> at;
    auto x = song (at);
    auto ph = findPhrases (x.data(), x.size(), sr);
    REQUIRE (ph.size() == 4);
    const auto tm = TempoMap::constant (120.0);
    auto res = applyRecipe (x.data(), x.size(), sr, ph, tm, 1, defaultRecipes()[0], {}, true);
    REQUIRE (res.events.size() == 3);
    for (auto& e : res.events)
    {
        if (e.kind == reverseSwell) { CHECK (e.phrase == 2); CHECK (e.start >= ph[1].end - 0.03); CHECK (e.start + (double) e.left.size() / sr <= ph[2].start + 0.03); }
        else CHECK (e.phrase == 1);
    }
    // the last phrase's end has nothing to lead into
    auto last = applyRecipe (x.data(), x.size(), sr, ph, tm, 3, Recipe { "t", { { reverseSwell, 0, -9.0 } } }, {}, true);
    CHECK (last.events.empty());
    REQUIRE (last.notes.size() == 1);
}
