// Reading a song from its stems (maxdsp/SongRead.h) on a small song made here: 100 BPM, 0.37 s before the first bar, Am F C G
#include "catch_amalgamated.hpp"
#include "maxdsp/SongRead.h"
#include <cmath>
#include <random>
using namespace maxdsp::song;

namespace
{
constexpr double pi = 3.14159265358979, sp = 0.6, off = 0.37; constexpr int FS = 44100, bars = 16;
struct Made { std::vector<Stem> st; std::vector<Note> keys, bass; };
Made make()
{
    Made m; const size_t n = (size_t) ((off + bars * 4 * sp + 0.5) * FS); std::vector<float> d (n), b (n), k (n); std::mt19937 rng (3); std::uniform_real_distribution<float> r (-1, 1);
    auto tone = [&] (std::vector<float>& x, double beat, double len, int p, double g, int harm) { const double f = 440 * std::pow (2.0, (p - 69) / 12.0); const size_t a = (size_t) ((off + beat * sp) * FS); for (size_t i = 0; i < (size_t) (len * sp * FS) && a + i < n; ++i) { const double t = (double) i / FS; double v = 0; for (int h = 1; h <= harm; ++h) v += std::sin (2 * pi * f * h * t) / (h * h); x[a + i] += (float) (g * v * std::min (1.0, t / 0.004) * std::exp (-t * 2.5) * std::min (1.0, (len * sp - t) / 0.01)); } };
    const int root[] = { 45, 41, 36, 43 }; const bool minor[] = { true, false, false, false };
    for (int q = 0; q < bars * 4; ++q)
    {
        const size_t a = (size_t) ((off + q * sp) * FS);
        for (size_t i = 0; i < 6000; ++i) { const double t = (double) i / FS; d[a + i] += (float) (0.9 * std::sin (2 * pi * (50 * t + 8 * (1 - std::exp (-t * 40)) / 2)) * std::exp (-t * 22)); }
        if (q % 2) for (size_t i = 0; i < 7000; ++i) d[a + i] += 0.5f * r (rng) * (float) std::exp (-(double) i / FS * 18);
        for (int e = 0; e < 2; ++e) for (size_t i = 0; i < 900; ++i) { static float z = 0; const float w = r (rng); d[a + (size_t) (e * sp / 2 * FS) + i] += 0.25f * (w - z) * (float) std::exp (-(double) i / FS * 180); z = w; }
    }
    for (int bar = 0; bar < bars; ++bar)
    {
        const int c = bar % 4; for (int q = 0; q < 4; ++q) { tone (b, bar * 4 + q, 0.9, root[c], 0.5, 4); m.bass.push_back ({ root[c], bar * 4.0 + q, 0.9, 100 }); }
        for (int q : { 0, 2 }) for (int v : { 0, minor[c] ? 3 : 4, 7 }) { tone (k, bar * 4 + q, 1.8, root[c] + 12 + v, 0.2, 6); m.keys.push_back ({ root[c] + 12 + v, bar * 4.0 + q, 1.8, 90 }); }
    }
    m.st = { { "Drums", Kind::drums, d }, { "Bass", Kind::bass, b }, { "Keys", Kind::harmony, k } }; return m;
}
}

TEST_CASE ("SongRead: grid, chords, bass and parts of a made song", "[songread]")
{
    const auto m = make();
    // the note net's part, played by the truth plus wrong notes an octave up (an overtone read as a note, weakly)
    auto net = [&] (const std::vector<float>& x, Posteriors& P)
    {
        const size_t T = x.size() / 256; P.t.resize (T); P.frames.assign (T * 88, 0); P.onsets.assign (T * 88, 0); for (size_t i = 0; i < T; ++i) P.t[i] = (double) i * 256 / 22050;
        auto put = [&] (const Note& k, int p, float g) { const size_t a = (size_t) ((off + k.beat * sp) * 22050 / 256 + 0.5), z = (size_t) ((off + (k.beat + k.len) * sp) * 22050 / 256); if (a < T) P.onsets[a * 88 + (size_t) (p - 21)] = g; for (size_t i = a; i < std::min (T, z); ++i) P.frames[i * 88 + (size_t) (p - 21)] = g; };
        for (auto& k : m.keys) { put (k, k.pitch, 0.8f); if (((int) k.beat / 2) % 5 == 0) put (k, k.pitch + 12, 0.3f); } return true;
    };
    for (double hint : { 100.0, 0.0, 128.0 })          // the right tempo, none, a wrong one
    {
        const auto s = read (m.st, hint, net); INFO (hint << " " << s.error); REQUIRE (s.ok);
        CHECK (s.bpm == Catch::Approx (100).margin (0.02)); CHECK (s.off == Catch::Approx (off).margin (0.012)); CHECK (s.bars == bars);
        const int root[] = { 9, 5, 0, 7 }; int right = 0; for (size_t i = 0; i < s.chords.size(); ++i) right += s.chords[i].root == root[(i / 2) % 4] && s.chords[i].minor == ((i / 2) % 4 == 0); CHECK (right >= 30); CHECK (s.loop == 4);
        const Part *bass = nullptr, *keys = nullptr; for (auto& p : s.parts) { if (p.name == "Bass") bass = &p; if (p.name == "Keys") keys = &p; } REQUIRE (bass); REQUIRE (keys);
        auto hit = [] (const std::vector<Note>& a, const std::vector<Note>& b) { int c = 0; for (auto& x : a) for (auto& y : b) if (x.pitch == y.pitch && std::abs (x.beat - y.beat) < 0.13) { ++c; break; } return a.empty() ? 0.0 : c / (double) a.size(); };
        CHECK (hit (m.bass, bass->notes) > 0.95); CHECK (hit (bass->notes, m.bass) > 0.95); CHECK (hit (m.keys, keys->notes) > 0.95); CHECK (hit (keys->notes, m.keys) > 0.95);
        const auto good = check (m.st, { "Keys" }, s, m.keys); auto wrong = m.keys; for (auto& k : wrong) k.pitch += 1; CHECK (good.match > 0.8); CHECK (check (m.st, { "Keys" }, s, wrong).match < good.match - 0.3);
    }
}

TEST_CASE ("SongRead: the drums in two stems read like the drums in one", "[songread]")
{
    const auto one = make(); auto two = one; two.st.push_back ({ "Snare", Kind::drums, two.st[0].x }); two.st[0].name = "Kick";
    const size_t half = two.st[0].x.size() / 2; std::fill (two.st[0].x.begin() + (long) half, two.st[0].x.end(), 0.0f); std::fill (two.st.back().x.begin(), two.st.back().x.begin() + (long) half, 0.0f);
    auto net = [] (const std::vector<float>& x, Posteriors& P) { const size_t T = x.size() / 256; P.t.resize (T); P.frames.assign (T * 88, 0); P.onsets.assign (T * 88, 0); for (size_t i = 0; i < T; ++i) P.t[i] = (double) i * 256 / 22050; return true; };
    const auto a = read (one.st, 100, net), b = read (two.st, 100, net); REQUIRE (a.ok); REQUIRE (b.ok); CHECK (b.bpm == Catch::Approx (a.bpm).margin (0.01));
    auto drums = [] (const Song& s) -> const Part& { for (auto& p : s.parts) if (p.kind == Kind::drums) return p; return s.parts.front(); };
    CHECK (drums (a).notes.size() > 60); CHECK (drums (b).notes.size() == drums (a).notes.size()); CHECK (drums (b).stems.size() == 2);
    // (dsp-34) and when both stems have one name: neither one's silence counts for the other
    two.st.back().name = two.st[0].name = "Drums"; const auto c = read (two.st, 100, net); REQUIRE (c.ok); CHECK (drums (c).notes.size() == drums (b).notes.size()); CHECK (c.on.at ("Drums") == a.on.at (one.st[0].name));
}

TEST_CASE ("SongRead: an 808 and a bass read as one bass line (c8-4)", "[songread][code10]")
{
    const auto m = make(); auto two = m.st; two[1].name = "808"; two.push_back ({ "Bass", Kind::bass, two[1].x });
    const size_t half = two[1].x.size() / 2; std::fill (two[1].x.begin() + (long) half, two[1].x.end(), 0.0f); std::fill (two.back().x.begin(), two.back().x.begin() + (long) half, 0.0f);
    auto net = [] (const std::vector<float>& x, Posteriors& P) { const size_t T = x.size() / 256; P.t.resize (T); P.frames.assign (T * 88, 0); P.onsets.assign (T * 88, 0); for (size_t i = 0; i < T; ++i) P.t[i] = (double) i * 256 / 22050; return true; };
    const auto a = read (m.st, 100, net), b = read (two, 100, net); REQUIRE (a.ok); REQUIRE (b.ok);
    auto bass = [] (const Song& s) -> const Part& { for (auto& p : s.parts) if (p.kind == Kind::bass) return p; return s.parts.front(); };
    REQUIRE (bass (a).kind == Kind::bass); REQUIRE (bass (b).kind == Kind::bass); CHECK (bass (b).stems.size() == 2); CHECK (bass (a).stems.size() == 1);
    CHECK (bass (a).notes.size() > 55); CHECK (std::abs ((int) bass (b).notes.size() - (int) bass (a).notes.size()) <= 1);
    int same = 0; for (auto& x : bass (b).notes) for (auto& y : bass (a).notes) if (x.pitch == y.pitch && std::abs (x.beat - y.beat) < 0.13) { ++same; break; } CHECK (same >= (int) bass (b).notes.size() - 1);
}

TEST_CASE ("SongRead: a shot's pitch, the nearest sound, the layered kick", "[songread]")
{
    auto tone = [] (double f, double dec, int harm, double sec) { std::vector<float> x ((size_t) (sec * 48000)); for (size_t i = 0; i < x.size(); ++i) { const double t = (double) i / 48000; for (int h = 1; h <= harm; ++h) x[i] += (float) (0.4 * std::sin (2 * pi * f * h * t) / h * std::exp (-t * dec)); } return x; };
    const auto a = shot (tone (130.81, 3, 2, 1.5)), b = shot (tone (261.63, 3, 14, 1.5)); REQUIRE (a.ok); REQUIRE (b.ok); CHECK (a.midi == Catch::Approx (48).margin (0.05)); CHECK (b.midi == Catch::Approx (60).margin (0.05));
    std::vector<Note> p { { 55, 0, 0.9, 100 }, { 58, 1, 0.9, 100 }, { 62, 2, 0.9, 100 }, { 60, 3, 0.9, 100 } }; const auto stem = look (playPart (b, p, 0.5, 2)); CHECK (lookDistance (look (playPart (b, p, 0.5, 2)), stem) < 0.1f); CHECK (lookDistance (look (playPart (a, p, 0.5, 2)), stem) > 3);
    auto kick = [] (double f, double dec, double click) { std::vector<float> x (40000); std::mt19937 rng (1); std::uniform_real_distribution<float> r (-1, 1); for (size_t i = 0; i < x.size(); ++i) { const double t = (double) i / 48000; x[i] = (float) (std::sin (2 * pi * (f * t + 3 * (1 - std::exp (-t * 60)))) * std::exp (-t * dec) + click * r (rng) * std::exp (-t * 400)); } return x; };
    std::vector<std::vector<float>> x { kick (52, 7, 0.02), kick (110, 25, 0.05), kick (70, 40, 0.9) }; std::vector<KickInfo> k; for (auto& v : x) k.push_back (kickInfo (v)); const auto q = pickKick (k, 9, 120); REQUIRE (q.sub == 0); CHECK (k[0].f0 == Catch::Approx (52).margin (1.5));
    const auto y = layerKick (x[0], x[1], x[2], k[0].f0, q.target, 120); float pk = 0; for (auto v : y) { REQUIRE (std::isfinite (v)); pk = std::max (pk, std::abs (v)); } CHECK (pk == Catch::Approx (1).margin (0.01)); CHECK (kickInfo (y).f0 == Catch::Approx (q.target).margin (2));
}

TEST_CASE ("SongRead: a layered kick whose sub slides still lands on its note (ideas-B 5)", "[songread]")
{
    // the sub starts 14 Hz above and slides down for a long time: its loudest partial is not where it ends
    auto kick = [] (double f, double slide, double fall, double dec, double click) { std::vector<float> x (40000); std::mt19937 rng (1); std::uniform_real_distribution<float> r (-1, 1); double ph = 0; for (size_t i = 0; i < x.size(); ++i) { const double t = (double) i / 48000; ph += 2 * pi * (f + slide * std::exp (-t * fall)) / 48000; x[i] = (float) (std::sin (ph) * std::exp (-t * dec) + click * r (rng) * std::exp (-t * 400)); } return x; };
    const auto s = kick (48, 14, 9, 6, 0), p = kick (120, 200, 60, 25, 0.05), c = kick (70, 0, 1, 60, 0.9);
    for (double target : { 41.2, 49.0, 58.27 })
    {
        const auto k = kickInfo (s); double cents = 99; const auto y = tunedKick (s, p, c, k.f0, target, 124, &cents);
        CHECK (std::abs (cents) <= 5); CHECK (std::abs (kickCents (y, target) - cents) < 0.5); CHECK (kickCents (y, target * std::pow (2.0, 40.0 / 1200)) == Catch::Approx (cents - 40).margin (3));
        const auto o = kickInfo (y); CHECK (o.ok); CHECK (o.sub > 0.45);          // (not thin)
    }
}
