// Max Engine v0 (ours): the arithmetic of the plain mixing path, checked against values worked out by hand.
// (The check against Tracktion's renders is tests/engine/run.sh - the yardstick.)
#include <catch_amalgamated.hpp>
#include "maxengine/Json.h"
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
    for (int i = 0; i < 24; ++i)
    {
        Track t; t.volumeDb = -6.0 - i * 0.5; t.pan = -1.0 + i / 11.5;
        Clip c; c.source = "s"; c.start = 0.013 * i; c.length = 0.9; c.offset = 0.002 * i; c.gainDb = i % 3 - 1.0; c.fadeIn = 0.05; c.fadeOut = 0.1; c.fadeOutType = Fade::sCurve;
        t.clips.push_back (c); c.start += 1.0; t.clips.push_back (c);
        p.tracks.push_back (t);
    }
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
