// Max Engine v0 (ours): the arithmetic of the plain mixing path, checked against values worked out by hand.
// (The check against Tracktion's renders is tests/engine/run.sh - the yardstick.)
#include <catch_amalgamated.hpp>
#include "maxengine/Json.h"
#include "maxengine/Player.h"
#include "maxengine/Render.h"
#include <cmath>
#include <cstdio>
#include <fstream>

using namespace maxengine;

namespace
{
    std::string tmp (const std::string& name) { return std::string (std::getenv ("TMPDIR") != nullptr ? std::getenv ("TMPDIR") : "/tmp") + "/" + name; }
    // a file of ones (mono) or of 1.0 left / 0.5 right (stereo), 1 s at 48 kHz
    void ones (const std::string& path, bool stereo)
    {
        Audio a; a.sampleRate = 48000; a.ch.assign (stereo ? 2 : 1, std::vector<float> (48000, 1.0f));
        if (stereo) std::fill (a.ch[1].begin(), a.ch[1].end(), 0.5f);
        writeWavFloat (path, a);
    }
    Project one (const std::string& src)
    {
        Project p; p.length = 1.0; p.sources["s"] = src;
        Track t; Clip c; c.source = "s"; c.length = 1.0; t.clips.push_back (c); p.tracks.push_back (t);
        return p;
    }
}

TEST_CASE ("engine: JSON reads objects, arrays, numbers, strings, flags")
{
    auto j = Json::parse (R"({"a": 1.5, "b": [1, 2, {"c": "x\"y"}], "d": true, "e": null, "f": -2e3})");
    CHECK (j.num ("a", 0) == 1.5);
    CHECK (j.arr ("b").size() == 3);
    CHECK (j.arr ("b")[2].str ("c") == "x\"y");
    CHECK (j.flag ("d", false));
    CHECK (j.num ("f", 0) == -2000.0);
    CHECK_THROWS (Json::parse ("{\"a\": }"));
}

TEST_CASE ("engine: WAV float round trip keeps every sample")
{
    Audio a; a.sampleRate = 48000; a.ch.assign (2, std::vector<float> (1000));
    for (size_t i = 0; i < 1000; ++i) { a.ch[0][i] = (float) std::sin (0.01 * (double) i); a.ch[1][i] = -a.ch[0][i] * 0.5f; }
    writeWavFloat (tmp ("me_rt.wav"), a);
    auto b = readWav (tmp ("me_rt.wav"));
    REQUIRE (b.channels() == 2); REQUIRE (b.frames() == 1000);
    CHECK (b.ch[0] == a.ch[0]); CHECK (b.ch[1] == a.ch[1]);
}

TEST_CASE ("engine: pan laws - the centre level and the hard sides")
{
    float l, r;
    panGains (0, 0, PanLaw::linear, l, r);       CHECK (l == 1.0f); CHECK (r == 1.0f);
    panGains (0, 1, PanLaw::linear, l, r);       CHECK (l == 0.0f); CHECK (r == 2.0f);
    panGains (0, 0, PanLaw::minus3, l, r);       CHECK (20 * std::log10 (l) == Catch::Approx (-3.01).margin (0.01));
    panGains (0, 0, PanLaw::minus6, l, r);       CHECK (20 * std::log10 (l) == Catch::Approx (-6.02).margin (0.01));
    panGains (0, 0, PanLaw::minus4point5, l, r); CHECK (20 * std::log10 (l) == Catch::Approx (-4.515).margin (0.01));
    panGains (0, 0, PanLaw::comp3, l, r);        CHECK (20 * std::log10 (l) == Catch::Approx (0.0).margin (0.01));
    panGains (0, 1, PanLaw::comp3, l, r);        CHECK (l < 1.0e-6f); CHECK (20 * std::log10 (r) == Catch::Approx (3.01).margin (0.01));
    panGains (-6, -1, PanLaw::minus3, l, r);     CHECK (20 * std::log10 (l) == Catch::Approx (-6.0).margin (0.01)); CHECK (r < 1.0e-6f);
}

TEST_CASE ("engine: a clip plays its source at its place, with its gain; a mono source on both sides")
{
    ones (tmp ("me_ones.wav"), false);
    auto p = one (tmp ("me_ones.wav"));
    p.length = 2.0;
    p.tracks[0].clips[0].start = 0.5; p.tracks[0].clips[0].length = 1.0; p.tracks[0].clips[0].gainDb = -6.0;
    auto a = render (p);
    REQUIRE (a.frames() == 96000);
    const float g = (float) std::pow (10.0, -6.0 / 20.0);
    CHECK (a.ch[0][23999] == 0.0f); CHECK (a.ch[0][24000] == g); CHECK (a.ch[1][24000] == g);
    CHECK (a.ch[0][71999] == g);    CHECK (a.ch[0][72000] == 0.0f);
}

TEST_CASE ("engine: track volume, pan, mute, solo and the master volume")
{
    ones (tmp ("me_st.wav"), true);
    auto p = one (tmp ("me_st.wav"));
    p.panLaw = PanLaw::minus3; p.tracks[0].volumeDb = -12; p.tracks[0].pan = -1; p.masterVolumeDb = 6;
    auto a = render (p);
    CHECK (a.ch[0][100] == Catch::Approx (std::pow (10.0, -6.0 / 20.0)).margin (1e-6));      // 1.0 x -12 dB x +6 dB, hard left
    CHECK (std::abs (a.ch[1][100]) < 1.0e-6f);
    {
        // a stereo source is balanced (centre 0 dB, the far side down); a mono source takes the law (centre -3 dB)
        float l, r;
        trackGains (0, 0, PanLaw::minus3, true, l, r);     CHECK (l == 1.0f); CHECK (r == 1.0f);
        trackGains (0, 0.5, PanLaw::minus3, true, l, r);   CHECK (l == 0.5f); CHECK (r == 1.0f);
        trackGains (0, 0, PanLaw::minus3, false, l, r);    CHECK (20 * std::log10 (l) == Catch::Approx (-3.01).margin (0.01));
        trackGains (0, 1, PanLaw::linear, false, l, r);    CHECK (l == 0.0f); CHECK (r == 1.0f);       // "0 dB" law: balance for all
    }
    p.tracks.push_back (p.tracks[0]); p.tracks[1].pan = 1; p.tracks[1].solo = true;            // the second soloed: only the right plays
    a = render (p);
    CHECK (std::abs (a.ch[0][100]) < 1.0e-6f);
    CHECK (a.ch[1][100] == Catch::Approx (0.5 * std::pow (10.0, -6.0 / 20.0)).margin (1e-6));
    p.tracks[1].mute = true;
    a = render (p);
    CHECK (a.ch[1][100] == 0.0f);
}

TEST_CASE ("engine: fades - linear and the curved shapes, in and out; the block size changes nothing")
{
    ones (tmp ("me_ones.wav"), false);
    auto p = one (tmp ("me_ones.wav"));
    auto& c = p.tracks[0].clips[0];
    c.fadeIn = 0.1; c.fadeOut = 0.2; c.fadeInType = Fade::linear; c.fadeOutType = Fade::convex;
    auto a = render (p);
    CHECK (a.ch[0][0] == 0.0f);
    CHECK (a.ch[0][2400] == Catch::Approx (0.5).margin (1e-6));
    CHECK (a.ch[0][4800] == 1.0f);
    CHECK (a.ch[0][48000 - 4800] == Catch::Approx (std::sin (0.5 * 1.5707963)).margin (1e-5));      // half way out, the convex curve
    RenderOptions o; o.blockSize = 37;
    auto b = render (p, o);
    CHECK (b.ch[0] == a.ch[0]);
    CHECK (fadeGain (Fade::sCurve, 0.0f) == 0.0f); CHECK (fadeGain (Fade::sCurve, 1.0f) == Catch::Approx (1.0f));
    CHECK (fadeGain (Fade::concave, 0.5f) == Catch::Approx (1.0 - std::cos (0.5 * 1.5707963)).margin (1e-6));
}

TEST_CASE ("engine: the null test measures a known difference")
{
    Audio a; a.sampleRate = 48000; a.ch.assign (1, std::vector<float> (48000, 0.5f));
    auto b = a; for (auto& v : b.ch[0]) v += 0.0005f;       // 60 dB under
    auto r = nullTest (a, b);
    CHECK (r.underReferenceDb == Catch::Approx (60.0).margin (0.01));
    CHECK (nullTest (a, a).residualRmsDb == -400.0);
}

TEST_CASE ("engine: several threads give the same samples to the last bit, at any block size")
{
    // 24 tracks of a noisy source at different places, gains, pans and fades
    {
        Audio a; a.sampleRate = 48000; a.ch.assign (2, std::vector<float> (48000));
        unsigned x = 12345;
        for (size_t i = 0; i < 48000; ++i) for (int c = 0; c < 2; ++c) { x = x * 1664525u + 1013904223u; a.ch[(size_t) c][i] = (float) ((int) (x >> 8) % 20001 - 10000) / 20000.0f; }
        writeWavFloat (tmp ("me_noise.wav"), a);
    }
    Project p; p.length = 2.0; p.panLaw = PanLaw::minus3; p.masterVolumeDb = -3; p.sources["s"] = tmp ("me_noise.wav");
    // (a folder with 8 of them, 8 sending to a bus track that sends on to a second: several steps in the graph)
    { Track f; f.folder = true; f.volumeDb = -2; f.pan = 0.2; f.sends.push_back ({ 1, -9.0, false, false }); p.tracks.push_back (f); }
    for (int i = 0; i < 24; ++i)
    {
        Track t; t.volumeDb = -6.0 - i * 0.5; t.pan = -1.0 + i / 11.5;
        if (i < 8) t.parent = 0;
        else if (i < 16) t.sends.push_back ({ 0, -3.0 - i, i % 2 == 0, false });
        Clip c; c.source = "s"; c.start = 0.013 * i; c.length = 0.9; c.offset = 0.002 * i; c.gainDb = i % 3 - 1.0; c.fadeIn = 0.05; c.fadeOut = 0.1; c.fadeOutType = Fade::sCurve;
        t.clips.push_back (c); c.start += 1.0; t.clips.push_back (c);
        p.tracks.push_back (t);
    }
    { Track b; b.returnBus = 0; b.volumeDb = -4; b.sends.push_back ({ 1, -6.0, true, false }); p.tracks.push_back (b); }
    { Track b; b.returnBus = 1; b.pan = -0.5; p.tracks.push_back (b); }
    const auto one = render (p);
    for (int threads : { 1, 3, 7 })
        for (int block : { 512, 64, 333 })
        {
            RenderOptions o; o.threads = threads; o.blockSize = block;
            const auto many = render (p, o);
            INFO ("threads " << threads << " block " << block);
            CHECK (many.ch[0] == one.ch[0]);
            CHECK (many.ch[1] == one.ch[1]);
        }
}

TEST_CASE ("engine: a folder bus - its children play through its fader; mute and solo follow the folders")
{
    ones (tmp ("me_st.wav"), true);            // 1.0 left, 0.5 right
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_st.wav");
    Track f; f.folder = true; f.volumeDb = -6; p.tracks.push_back (f);
    Track a; Clip c; c.source = "s"; c.length = 1.0; a.clips.push_back (c); a.parent = 0; a.volumeDb = -6; p.tracks.push_back (a);
    Track b = a; b.parent = -1; b.volumeDb = -20; p.tracks.push_back (b);
    const double g6 = std::pow (10.0, -6.0 / 20.0), g20 = std::pow (10.0, -20.0 / 20.0);
    auto out = render (p);
    CHECK (out.ch[0][10] == Catch::Approx (g6 * g6 + g20).margin (1e-6));
    CHECK (out.ch[1][10] == Catch::Approx (0.5 * (g6 * g6 + g20)).margin (1e-6));
    p.tracks[1].solo = true;                   // the child soloed: its folder stays open, the track outside goes
    out = render (p);
    CHECK (out.ch[0][10] == Catch::Approx (g6 * g6).margin (1e-6));
    p.tracks[1].solo = false; p.tracks[0].mute = true;      // the folder muted: its children with it
    out = render (p);
    CHECK (out.ch[0][10] == Catch::Approx (g20).margin (1e-6));
}

TEST_CASE ("engine: sends - after the fader and before it, into a bus track; a muted track sends nothing; a loop is refused")
{
    ones (tmp ("me_st.wav"), true);
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_st.wav");
    Track a; Clip c; c.source = "s"; c.length = 1.0; a.clips.push_back (c); a.volumeDb = -6;
    a.sends.push_back ({ 0, -6.0, false, false }); a.sends.push_back ({ 1, 0.0, true, false });
    p.tracks.push_back (a);
    Track post; post.returnBus = 0; post.pan = -1; p.tracks.push_back (post);      // (the 0 dB law: balance - hard left keeps the left only)
    Track pre; pre.returnBus = 1; pre.pan = 1; pre.volumeDb = -20; p.tracks.push_back (pre);
    const double g6 = std::pow (10.0, -6.0 / 20.0), g20 = 0.1;
    auto out = render (p);
    CHECK (out.ch[0][10] == Catch::Approx (g6 + g6 * g6).margin (1e-6));            // the track + its post send (left of the bus)
    CHECK (out.ch[1][10] == Catch::Approx (0.5 * g6 + 0.5 * g20).margin (1e-6));    // the track + its pre send (not through its fader)
    p.tracks[0].mute = true;
    out = render (p);
    CHECK (out.ch[0][10] == 0.0f); CHECK (out.ch[1][10] == 0.0f);
    p.tracks[0].mute = false;
    p.tracks[1].sends.push_back ({ 1, 0.0, false, false }); p.tracks[2].sends.push_back ({ 0, 0.0, false, false });
    CHECK_THROWS (render (p));
}

TEST_CASE ("engine: volume and pan automation - straight in the fader's scale, the same at any block size")
{
    ones (tmp ("me_ones.wav"), false);
    auto p = one (tmp ("me_ones.wav"));
    p.panLaw = PanLaw::minus3;
    p.tracks[0].volumeAutomation = { { 0.25, 0.0 }, { 0.75, -24.0 } };
    auto a = render (p);
    const double centre = std::sin (0.7853981633974483);                 // the -3 dB law's centre (a mono source)
    CHECK (a.ch[0][100] == Catch::Approx (centre).margin (1e-6));         // before the first point: its value
    CHECK (a.ch[0][47000] == Catch::Approx (centre * std::pow (10.0, -24.0 / 20.0)).margin (1e-6));
    // half way: the middle of the two fader positions (not -12 dB)
    const double mid = faderDb (0.5 * (faderPosition (0.0) + faderPosition (-24.0)));
    CHECK (mid > -12.0);
    CHECK (a.ch[0][24000] == Catch::Approx (centre * std::pow (10.0, mid / 20.0)).margin (1e-5));
    // every frame within 0.01 dB of the curve itself (the gains run in straight pieces of 32 frames)
    double worst = 0;
    for (int i = 12000; i < 36000; i += 7)
    {
        const double want = centre * std::pow (10.0, automationValue (p.tracks[0].volumeAutomation, i / 48000.0, true) / 20.0);
        worst = std::max (worst, std::abs (20.0 * std::log10 (a.ch[0][(size_t) i] / want)));
    }
    CHECK (worst < 0.01);
    RenderOptions o; o.blockSize = 100; o.threads = 2;
    CHECK (render (p, o).ch[0] == a.ch[0]);

    p.tracks[0].volumeAutomation.clear();
    p.tracks[0].panAutomation = { { 0.0, -1.0 }, { 1.0, 1.0 } };
    a = render (p);
    CHECK (a.ch[0][0] == Catch::Approx (1.0).margin (1e-6)); CHECK (std::abs (a.ch[1][0]) < 1e-6);
    CHECK (a.ch[0][24000] == Catch::Approx (centre).margin (1e-5)); CHECK (a.ch[1][24000] == Catch::Approx (centre).margin (1e-5));
}

TEST_CASE ("engine: inserts - gain, polarity, a delay; an unknown type is refused")
{
    ones (tmp ("me_st.wav"), true);
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_st.wav");
    Track a; Clip c; c.source = "s"; c.start = 0.25; c.length = 0.5; a.clips.push_back (c);
    a.inserts.push_back ({ "gain", { { "db", -6.0 } } }); a.inserts.push_back ({ "polarity", {} }); a.inserts.push_back ({ "delay", { { "frames", 480.0 } } });
    p.tracks.push_back (a);
    auto out = render (p);
    const float g = -(float) std::pow (10.0, -6.0 / 20.0);
    CHECK (out.ch[0][12000 + 479] == 0.0f);                       // the clip starts at 12000, heard 480 frames later
    CHECK (out.ch[0][12000 + 480] == Catch::Approx (g).margin (1e-6));
    CHECK (out.ch[1][36000 + 479] == Catch::Approx (0.5 * g).margin (1e-6));
    CHECK (out.ch[0][36000 + 480] == 0.0f);
    p.tracks[0].inserts.push_back ({ "no such thing", {} });
    CHECK_THROWS (render (p));
}

TEST_CASE ("engine: delay compensation - processors that report their latency change nothing but the engine's own latency")
{
    // the many-track project (a folder, sends before and after the fader, two chained bus tracks, automation):
    // rendered plain, then with latency-reporting delays on tracks, the folder and a bus - the same samples
    {
        Audio a; a.sampleRate = 48000; a.ch.assign (2, std::vector<float> (48000));
        unsigned x = 777;
        for (size_t i = 0; i < 48000; ++i) for (int c = 0; c < 2; ++c) { x = x * 1664525u + 1013904223u; a.ch[(size_t) c][i] = (float) ((int) (x >> 8) % 20001 - 10000) / 20000.0f; }
        writeWavFloat (tmp ("me_noise2.wav"), a);
    }
    Project p; p.length = 2.0; p.panLaw = PanLaw::minus3; p.masterVolumeDb = -3; p.sources["s"] = tmp ("me_noise2.wav");
    { Track f; f.folder = true; f.volumeDb = -2; f.pan = 0.2; f.sends.push_back ({ 1, -9.0, false, false }); f.volumeAutomation = { { 0.2, -6.0 }, { 1.5, 0.0 } }; p.tracks.push_back (f); }
    for (int i = 0; i < 12; ++i)
    {
        Track t; t.volumeDb = -6.0 - i * 0.5; t.pan = -1.0 + i / 5.5;
        if (i < 4) t.parent = 0; else if (i < 8) t.sends.push_back ({ 0, -3.0 - i, i % 2 == 0, false });
        if (i == 9) t.panAutomation = { { 0.0, -1.0 }, { 2.0, 1.0 } };
        Clip c; c.source = "s"; c.start = 0.013 * i; c.length = 0.9; c.offset = 0.002 * i; c.fadeIn = 0.05; c.fadeOut = 0.1;
        t.clips.push_back (c); c.start += 1.0; t.clips.push_back (c);
        p.tracks.push_back (t);
    }
    { Track b; b.returnBus = 0; b.volumeDb = -4; b.sends.push_back ({ 1, -6.0, true, false }); p.tracks.push_back (b); }
    { Track b; b.returnBus = 1; b.pan = -0.5; p.tracks.push_back (b); }
    const auto plain = render (p);

    auto late = [] (double frames) { return Insert { "latency", { { "frames", frames } } }; };
    p.tracks[0].inserts.push_back (late (300));        // the folder
    p.tracks[1].inserts.push_back (late (1000));       // a child of it
    p.tracks[3].inserts.push_back (late (64)); p.tracks[3].inserts.push_back (late (17));
    p.tracks[5].inserts.push_back (late (2048));       // a track with a pre-fader send
    p.tracks[6].inserts.push_back (late (5));          // a track with a post-fader send
    p.tracks[10].inserts.push_back (late (777));       // the pan-automated track
    p.tracks[11].inserts.push_back (late (1));         // (index 10 is the pan-automated track: i == 9, after the folder)
    p.tracks[13].inserts.push_back (late (480));       // the first bus track
    {
        Player pl (p, 512);
        CHECK (pl.latency() > 2048);
    }
    for (int threads : { 0, 3 })
        for (int block : { 512, 100 })
        {
            RenderOptions o; o.threads = threads; o.blockSize = block;
            const auto comp = render (p, o);
            INFO ("threads " << threads << " block " << block);
            CHECK (comp.ch[0] == plain.ch[0]);
            CHECK (comp.ch[1] == plain.ch[1]);
        }
}

TEST_CASE ("engine: a track's chain in its own order - an insert after the fader, a send between two inserts; master inserts")
{
    ones (tmp ("me_st.wav"), true);                       // 1.0 left, 0.5 right
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_st.wav");
    Track a; Clip c; c.source = "s"; c.length = 1.0; a.clips.push_back (c); a.volumeDb = -6;
    a.inserts.push_back ({ "gain", { { "db", -6.0 } } });       // 0
    a.inserts.push_back ({ "polarity", {} });                    // 1: after the send
    a.inserts.push_back ({ "gain", { { "db", -20.0 } } });      // 2: after the fader
    a.sends.push_back ({ 0, 0.0, false, false });
    using S = Track::Step;
    a.chain = { { S::insert, 0 }, { S::send, 0 }, { S::insert, 1 }, { S::fader, 0 }, { S::insert, 2 } };
    p.tracks.push_back (a);
    Track bus; bus.returnBus = 0; bus.pan = 1; p.tracks.push_back (bus);       // (0 dB law: hard right keeps the right side only)
    const double g6 = std::pow (10.0, -6.0 / 20.0);
    auto out = render (p);
    CHECK (out.ch[0][10] == Catch::Approx (-g6 * g6 * 0.1).margin (1e-6));                 // gain, flipped, fader, -20 dB
    CHECK (out.ch[1][10] == Catch::Approx (-0.5 * g6 * g6 * 0.1 + 0.5 * g6).margin (1e-6)); // + the send: after the first gain only, not flipped
    p.tracks[0].chain.pop_back();                          // an insert left out of the chain: refused
    CHECK_THROWS (render (p));
    p.tracks[0].chain.clear();
    p.masterInserts.push_back ({ "polarity", {} }); p.masterInserts.push_back ({ "latency", { { "frames", 100.0 } } });
    p.masterVolumeDb = -6;
    out = render (p);                                      // default chain: all three inserts before the fader, the send after it
    const double track = -g6 * 0.1 * g6;
    CHECK (out.ch[0][10] == Catch::Approx (-track * g6).margin (1e-6));                    // the master flips it back, -6 dB; the latency is taken off
    CHECK (out.ch[1][10] == Catch::Approx (-(0.5 * track + 0.5 * track) * g6).margin (1e-6));
}

TEST_CASE ("engine: a render's pre-roll changes nothing in a project without processors of their own mind")
{
    ones (tmp ("me_st.wav"), true);
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_st.wav");
    Track a; Clip c; c.source = "s"; c.start = 0.0; c.length = 0.7; c.fadeIn = 0.1; a.clips.push_back (c);
    a.inserts.push_back ({ "latency", { { "frames", 300.0 } } }); a.volumeAutomation = { { 0.0, -12.0 }, { 0.5, 0.0 } };
    p.tracks.push_back (a);
    const auto plain = render (p);
    RenderOptions o; o.preRollFrames = 22528;
    const auto rolled = render (p, o);
    CHECK (rolled.ch[0] == plain.ch[0]); CHECK (rolled.ch[1] == plain.ch[1]);
    o.preRollFrames = 1000; o.blockSize = 300;         // (a pre-roll that is not whole blocks)
    CHECK (render (p, o).ch[0] == plain.ch[0]);
}

TEST_CASE ("engine: side-chains - an insert hears another track's output, in time with its own input")
{
    ones (tmp ("me_ones_m.wav"), false);
    // A at -6.02 dB (0.5), B with "key" (adds the key): the master is A + (B + A) = 0.5 + 1.5
    Project p; p.length = 1.0; p.sources["s"] = tmp ("me_ones_m.wav");
    { Track a; a.name = "A"; a.volumeDb = 20.0 * std::log10 (0.5); Clip c; c.source = "s"; c.length = 1.0; a.clips.push_back (c); p.tracks.push_back (a); }
    { Track b; b.name = "B"; Clip c; c.source = "s"; c.length = 1.0; b.clips.push_back (c); Insert k; k.type = "key"; k.sidechain = 0; b.inserts.push_back (k); p.tracks.push_back (b); }
    auto out = render (p);
    CHECK (out.ch[0][24000] == Catch::Approx (2.0f).margin (1e-6));
    // the keyed track listed first: the same
    std::swap (p.tracks[0], p.tracks[1]); p.tracks[0].inserts[0].sidechain = 1;
    CHECK (render (p).ch[0][24000] == Catch::Approx (2.0f).margin (1e-6));
    // a muted key source is not heard itself but still keys (as today's engine: the key is taken before the mute)
    p.tracks[1].mute = true;
    CHECK (render (p).ch[0][24000] == Catch::Approx (1.5f).margin (1e-6));
    p.tracks[1].mute = false;
    // "duck": B turned down by the key's level (0.5 x amount 1)
    p.tracks[0].inserts[0].type = "duck";
    CHECK (render (p).ch[0][24000] == Catch::Approx (0.5f + 0.5f).margin (1e-6));
    // a track keyed by itself, two tracks keyed by each other, a keyed master insert: refused
    { Project q = p; q.tracks[0].inserts[0].sidechain = 0; CHECK_THROWS (render (q)); }
    { Project q = p; Insert k; k.type = "key"; k.sidechain = 0; q.tracks[1].inserts.push_back (k); CHECK_THROWS (render (q)); }
    { Project q = p; Insert k; k.type = "key"; k.sidechain = 0; q.masterInserts.push_back (k); CHECK_THROWS (render (q)); }
    // from a project file
    {
        std::ofstream f (tmp ("me_sc.json"));
        f << R"({"sampleRate": 48000, "length": 1.0, "sources": {"s": ")" << tmp ("me_ones_m.wav") << R"("}, "tracks": [
              {"name": "A", "volumeDb": -6.0206, "clips": [{"source": "s", "start": 0, "length": 1}]},
              {"name": "B", "clips": [{"source": "s", "start": 0, "length": 1}], "inserts": [{"type": "key", "db": 0, "sidechain": 0}]}]})";
    }
    const auto q = Project::load (tmp ("me_sc.json"));
    REQUIRE (q.tracks[1].inserts.size() == 1);
    CHECK (q.tracks[1].inserts[0].sidechain == 0);
    CHECK (q.tracks[1].inserts[0].params.count ("sidechain") == 0);
    CHECK (render (q).ch[0][24000] == Catch::Approx (2.0f).margin (1e-5));
}

TEST_CASE ("engine: side-chains under delay compensation - latency on either side changes no sample")
{
    {
        Audio a; a.sampleRate = 48000; a.ch.assign (2, std::vector<float> (48000));
        unsigned x = 4242;
        for (size_t i = 0; i < 48000; ++i) for (int c = 0; c < 2; ++c) { x = x * 1664525u + 1013904223u; a.ch[(size_t) c][i] = (float) ((int) (x >> 8) % 20001 - 10000) / 20000.0f; }
        writeWavFloat (tmp ("me_noise3.wav"), a);
    }
    // a kick-like key (track 0), a pad ducked by it (track 1), a third track ducked by the pad's output (a chain of
    // keys), a bus fed by the pad and keyed by track 0 too
    Project p; p.length = 1.5; p.panLaw = PanLaw::minus3; p.sources["s"] = tmp ("me_noise3.wav");
    auto clip = [] (double start, double offset) { Clip c; c.source = "s"; c.start = start; c.length = 0.8; c.offset = offset; c.fadeIn = 0.01; c.fadeOut = 0.05; return c; };
    auto duck = [] (int from) { Insert k; k.type = "duck"; k.params["amount"] = 0.9; k.sidechain = from; return k; };
    { Track t; t.name = "key"; t.volumeDb = -3; t.clips.push_back (clip (0.1, 0.0)); p.tracks.push_back (t); }
    { Track t; t.name = "pad"; t.pan = -0.3; t.clips.push_back (clip (0.05, 0.11)); t.inserts.push_back (duck (0)); t.sends.push_back ({ 0, -6.0, false, false }); p.tracks.push_back (t); }
    { Track t; t.name = "third"; t.pan = 0.4; t.clips.push_back (clip (0.2, 0.07)); t.inserts.push_back (duck (1)); p.tracks.push_back (t); }
    { Track t; t.name = "bus"; t.returnBus = 0; t.inserts.push_back (duck (0)); p.tracks.push_back (t); }
    const auto plain = render (p);
    double e = 0; for (float v : plain.ch[0]) e += (double) v * v;
    REQUIRE (e > 1.0);

    auto late = [] (double frames) { return Insert { "latency", { { "frames", frames } } }; };
    struct Case { int track; int frames; bool before; };       // a latency insert before or after the track's own inserts
    const std::vector<std::vector<Case>> cases = {
        { { 0, 300, false } },                                 // the key is late: the keyed tracks wait for it
        { { 1, 200, true } },                                  // the keyed track's own input is late: the key waits
        { { 1, 200, false } },                                 // late after the keyed insert: its output, and the third's key
        { { 0, 37, false }, { 1, 512, true }, { 2, 5, true }, { 3, 1000, true } },
        { { 0, 1024, false }, { 1, 100, true }, { 1, 60, false }, { 2, 700, false }, { 3, 3, false } },
    };
    for (size_t ci = 0; ci < cases.size(); ++ci)
    {
        Project q = p;
        for (auto& c : cases[ci])
        {
            auto& ins = q.tracks[(size_t) c.track].inserts;
            if (c.before) ins.insert (ins.begin(), late (c.frames)); else ins.push_back (late (c.frames));
        }
        for (int threads : { 0, 3 })
            for (int block : { 512, 100 })
            {
                RenderOptions o; o.threads = threads; o.blockSize = block;
                const auto comp = render (q, o);
                INFO ("case " << ci << " threads " << threads << " block " << block);
                CHECK (comp.ch[0] == plain.ch[0]);
                CHECK (comp.ch[1] == plain.ch[1]);
            }
    }
}

TEST_CASE ("engine: lowPassed keeps the band below the cutoff and removes the top")
{
    Audio a; a.sampleRate = 44100; a.ch.assign (2, std::vector<float> (44100));
    auto tone = [] (double hz, size_t i) { return (float) (0.5 * std::sin (2.0 * 3.141592653589793 * hz * (double) i / 44100.0)); };
    for (size_t i = 0; i < 44100; ++i) { a.ch[0][i] = tone (5000.0, i); a.ch[1][i] = tone (20000.0, i); }
    const auto b = lowPassed (a, 16000.0);
    auto rms = [] (const std::vector<float>& v) { double e = 0; for (size_t i = 1000; i + 1000 < v.size(); ++i) e += (double) v[i] * v[i]; return std::sqrt (e / (double) (v.size() - 2000)); };
    CHECK (20.0 * std::log10 (rms (b.ch[0]) / rms (a.ch[0])) == Catch::Approx (0.0).margin (0.01));     // 5 kHz: as it was
    CHECK (20.0 * std::log10 (rms (b.ch[1]) / rms (a.ch[1])) < -70.0);                                   // 20 kHz: gone
    double worst = 0; for (size_t i = 1000; i < 43000; ++i) worst = std::max (worst, (double) std::abs (b.ch[0][i] - a.ch[0][i]));
    CHECK (worst < 1e-4);                                                                               // and not moved in time
}
