// Max Engine (ours): files at another sample rate. Measured against the exact answer: a sine written at one rate must
// come out as the same sine at the other. The numbers in the INFO lines are what this run measured.
#include <catch_amalgamated.hpp>
#include "maxengine/Player.h"
#include "maxengine/Render.h"
#include "maxengine/Resample.h"
#include <cmath>

using namespace maxengine;

namespace
{
    std::string tmp (const std::string& name) { return std::string (std::getenv ("TMPDIR") != nullptr ? std::getenv ("TMPDIR") : "/tmp") + "/" + name; }
    void sineFile (const std::string& path, double rate, double hz, double seconds, float amp = 0.5f)
    {
        Audio a; a.sampleRate = rate; a.ch.assign (1, std::vector<float> ((size_t) (rate * seconds)));
        for (size_t i = 0; i < a.ch[0].size(); ++i) a.ch[0][i] = amp * (float) std::sin (6.283185307179586 * hz * (double) i / rate);
        writeWavFloat (path, a);
    }
    // the file read at `to`; returns the error against the exact sine in dB under the sine's level (the middle of the file)
    double errorDb (const std::string& path, double to, double hz, float amp = 0.5f, double* levelDb = nullptr)
    {
        auto r = resampled (openWavReader (path), to);
        const int n = (int) r->frames();
        std::vector<float> out ((size_t) n); float* d[1] = { out.data() };
        REQUIRE (r->read (0, n, d));
        double err = 0, sig = 0, got = 0; int count = 0;
        for (int i = n / 4; i < n * 3 / 4; ++i)
        {
            const double want = amp * std::sin (6.283185307179586 * hz * (double) i / to);
            err += (out[(size_t) i] - want) * (out[(size_t) i] - want); sig += want * want; got += (double) out[(size_t) i] * out[(size_t) i]; ++count;
        }
        if (levelDb != nullptr) *levelDb = 10.0 * std::log10 (got / count + 1e-30) - 10.0 * std::log10 (amp * amp / 2.0);
        return 10.0 * std::log10 (sig / (err + 1e-30));
    }
}

TEST_CASE ("resample: 44.1 kHz files in a 48 kHz project - a sine comes out as the same sine")
{
    for (double hz : { 100.0, 1000.0, 10000.0, 18000.0 })
    {
        sineFile (tmp ("me_rs.wav"), 44100, hz, 2.0);
        const double e = errorDb (tmp ("me_rs.wav"), 48000, hz);
        INFO (hz << " Hz, 44.1 -> 48 kHz: the error is " << e << " dB under the sine");
        CHECK (e > 100.0);
    }
    sineFile (tmp ("me_rs.wav"), 48000, 1000.0, 2.0);
    CHECK (errorDb (tmp ("me_rs.wav"), 44100, 1000.0) > 100.0);
    sineFile (tmp ("me_rs.wav"), 96000, 15000.0, 1.0);
    CHECK (errorDb (tmp ("me_rs.wav"), 48000, 15000.0) > 100.0);
    sineFile (tmp ("me_rs.wav"), 22050, 5000.0, 2.0);
    CHECK (errorDb (tmp ("me_rs.wav"), 48000, 5000.0) > 100.0);
}

TEST_CASE ("resample: going down, what cannot be kept is taken out (no aliasing)")
{
    // 30 kHz in a 96 kHz file cannot live at 48 kHz: it must be gone, not folded down to 18 kHz
    sineFile (tmp ("me_rs_hi.wav"), 96000, 30000.0, 1.0);
    double level = 0;
    errorDb (tmp ("me_rs_hi.wav"), 48000, 18000.0, 0.5f, &level);
    INFO ("a 30 kHz tone, 96 -> 48 kHz: what is left is " << level << " dB under the tone");
    CHECK (level < -100.0);
}

TEST_CASE ("resample: the same samples however the file is read in pieces; the Player takes files at any rate")
{
    sineFile (tmp ("me_rs_p.wav"), 44100, 440.0, 1.0);
    auto whole = resampled (openWavReader (tmp ("me_rs_p.wav")), 48000);
    auto pieces = resampled (openWavReader (tmp ("me_rs_p.wav")), 48000);
    const int n = (int) whole->frames();
    CHECK (n == 48000);
    std::vector<float> a ((size_t) n), b ((size_t) n); float* da[1] = { a.data() };
    REQUIRE (whole->read (0, n, da));
    for (int at = 0; at < n;) { const int k = std::min (n - at, 777 + at % 1000); float* db[1] = { b.data() + at }; REQUIRE (pieces->read (at, k, db)); at += k; }
    CHECK (a == b);

    Project p; p.sampleRate = 48000; p.length = 1.0; p.sources["s"] = tmp ("me_rs_p.wav");
    Track t; Clip c; c.source = "s"; c.length = 1.0; t.clips.push_back (c); p.tracks.push_back (t);
    const auto out = render (p);
    bool same = true;
    for (int i = 0; i < n; ++i) same = same && out.ch[0][(size_t) i] == a[(size_t) i];
    CHECK (same);
}
