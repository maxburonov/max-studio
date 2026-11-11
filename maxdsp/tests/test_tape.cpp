#include "maxdsp/Tape.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using maxdsp::Tape;
namespace
{
    constexpr double pi = 3.14159265358979323846;
    void run (Tape& t, std::vector<float>& l, std::vector<float>& r, int blk = 480)
    {
        const int n = (int) l.size();
        for (int i = 0; i < n; i += blk) { float* ch[2] = { l.data() + i, r.data() + i }; t.process (ch, 2, std::min (blk, n - i)); }
    }
    double sineGainDb (Tape::Knobs k, double hz, double ampDb, double sr = 48000.0)
    {
        Tape t; t.prepare (sr, 512); k.wow = 0; t.setKnobs (k); t.reset();
        const int n = (int) (1.0 * sr); std::vector<float> l ((size_t) n), r ((size_t) n);
        const double a = std::pow (10.0, ampDb / 20.0);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (a * std::sin (2 * pi * hz * i / sr));
        run (t, l, r);
        // the fundamental over the last 0.25 s
        double re = 0, im = 0; const int m = (int) (0.25 * sr);
        for (int i = n - m; i < n; ++i) { re += l[(size_t) i] * std::cos (2 * pi * hz * i / sr); im += l[(size_t) i] * std::sin (2 * pi * hz * i / sr); }
        return 20 * std::log10 (2 * std::hypot (re, im) / m / a);
    }
    // 32-bit float / 16-bit PCM stereo WAV (the Plugin Lab files)
    bool readWav (const std::string& path, std::vector<float>& l, std::vector<float>& r)
    {
        FILE* f = std::fopen (path.c_str(), "rb"); if (! f) return false;
        std::vector<unsigned char> d; unsigned char b[65536]; size_t got;
        while ((got = std::fread (b, 1, sizeof b, f)) > 0) d.insert (d.end(), b, b + got);
        std::fclose (f);
        size_t p = 12; int fmt = 0, chn = 0, bits = 0;
        while (p + 8 <= d.size())
        {
            const std::string id ((const char*) &d[p], 4); uint32_t sz; std::memcpy (&sz, &d[p + 4], 4);
            if (id == "fmt ") { uint16_t v; std::memcpy (&v, &d[p + 8], 2); fmt = v; std::memcpy (&v, &d[p + 10], 2); chn = v; std::memcpy (&v, &d[p + 22], 2); bits = v; }
            if (id == "data")
            {
                const size_t frames = sz / (size_t) (chn * bits / 8); l.resize (frames); r.resize (frames);
                for (size_t i = 0; i < frames; ++i)
                    for (int c = 0; c < 2; ++c)
                    {
                        const size_t o = p + 8 + (i * (size_t) chn + (size_t) std::min (c, chn - 1)) * (size_t) (bits / 8);
                        float v = 0;
                        if (fmt == 3 || bits == 32) std::memcpy (&v, &d[o], 4); else { int16_t s; std::memcpy (&s, &d[o], 2); v = s / 32768.0f; }
                        (c ? r : l)[i] = v;
                    }
                return true;
            }
            p += 8 + sz + (sz & 1);
        }
        return false;
    }
}

TEST_CASE ("Tape small-signal gain at 1 kHz matches the reference per combination (combofit: +1.42 dB FG9 30 ips A80 Normal)")
{
    Tape::Knobs k;    // Modern, 30 ips, 1/2" 2T, Normal
    CHECK (sineGainDb (k, 1000, -40) == Catch::Approx (1.42).margin (0.25));
    k.tape = Tape::vintage; k.speed = Tape::ips15;    // FG456 15 ips A80 Normal: +1.14 dB measured
    CHECK (sineGainDb (k, 1000, -40) == Catch::Approx (1.14).margin (0.25));
}

TEST_CASE ("Tape input is a plain pre-gain and output a clean post-gain at low level")
{
    Tape::Knobs k; const double g0 = sineGainDb (k, 1000, -50);
    k.inputDb = 6; CHECK (sineGainDb (k, 1000, -50) - g0 == Catch::Approx (6.0).margin (0.1));
    k.inputDb = 0; k.outputDb = -9; CHECK (sineGainDb (k, 1000, -50) - g0 == Catch::Approx (-9.0).margin (0.05));
}

TEST_CASE ("Tape compresses near 0 dBFS like the reference (default: about +0.76 dB at 0 dBFS against +1.42 small)")
{
    Tape::Knobs k;
    const double small = sineGainDb (k, 1000, -40), loud = sineGainDb (k, 1000, -3.0);
    CHECK (loud < small);
}

TEST_CASE ("Tape reports its latency and the impulse peak sits there (48 and 44.1 kHz)")
{
    for (double sr : { 48000.0, 44100.0 })
    {
        Tape t; t.prepare (sr, 512); Tape::Knobs k; k.wow = 0; t.setKnobs (k); t.reset();
        std::vector<float> l (8192, 0.0f), r (8192, 0.0f); l[100] = r[100] = 0.1f;
        run (t, l, r, 256);
        int pk = 0; for (int i = 0; i < 8192; ++i) if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) pk])) pk = i;
        CHECK (pk - 100 == Catch::Approx (t.latencySamples()).margin (2));
    }
}

TEST_CASE ("Tape mix 0 is the dry signal delayed by the latency, exactly")
{
    Tape t; t.prepare (48000, 512); Tape::Knobs k; k.mix = 0; t.setKnobs (k); t.reset();
    std::vector<float> l (20000), r (20000), x (20000);
    for (int i = 0; i < 20000; ++i) x[(size_t) i] = l[(size_t) i] = r[(size_t) i] = (float) (0.3 * std::sin (i * 0.01) + 0.1 * std::sin (i * 0.37));
    run (t, l, r);
    const int L = t.latencySamples(); double e = 0;
    for (int i = 4000; i < 20000; ++i) e = std::max (e, (double) std::abs (l[(size_t) i] - x[(size_t) (i - L)]));
    CHECK (e < 1e-6);
}

TEST_CASE ("Tape switching a combination while playing makes no click")
{
    Tape t; t.prepare (48000, 512); Tape::Knobs k; k.wow = 0; t.setKnobs (k); t.reset();
    const int n = 48000; std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.3 * std::sin (2 * pi * 220 * i / 48000.0));
    double worst = 0, prev = 0;
    for (int i = 0; i < n; i += 480)
    {
        if (i == 24000) { k.bias = Tape::high; k.machine = Tape::twoInch16T; t.setKnobs (k); }
        float* ch[2] = { l.data() + i, r.data() + i }; t.process (ch, 2, 480);
        for (int j = i; j < i + 480; ++j) { if (j > 4000) worst = std::max (worst, std::abs (l[(size_t) j] - prev)); prev = l[(size_t) j]; }
    }
    // a 220 Hz sine at 0.3 changes by at most 2 * pi * 220 / 48000 * 0.3 * gain per sample (~0.01); a click would be far more
    CHECK (worst < 0.02);
}

TEST_CASE ("Tape null test on the voice against the reference render (needs MAXDSP_LAB = the Plugin Lab folder)")
{
    const char* lab = std::getenv ("MAXDSP_LAB");
    if (! lab) { WARN ("MAXDSP_LAB not set - null test skipped"); return; }
    const std::string base = std::string (lab) + "/Virtual_Tape_Machines 2/Virtual_Tape_Machines/combinations/";
    struct C { const char* dir; Tape::Knobs k; int refLatency; };
    std::vector<C> cs;
    { Tape::Knobs k; cs.push_back ({ "FG9_30ips_A80_Normal", k, 1882 }); }
    { Tape::Knobs k; k.tape = Tape::vintage; k.speed = Tape::ips15; k.machine = Tape::twoInch16T; k.bias = Tape::high; cs.push_back ({ "FG456_15ips_A827_High", k, 1881 }); }
    std::vector<float> xl, xr; REQUIRE (readWav (std::string (lab) + "/_signals/voice.wav", xl, xr));
    for (auto& c : cs)
    {
        std::vector<float> yl, yr; REQUIRE (readWav (base + c.dir + "/voice.wav", yl, yr));
        for (double wow : { 0.0, 1.0 })
        {
            Tape t; t.prepare (48000, 512); c.k.wow = wow; t.setKnobs (c.k); t.reset();
            std::vector<float> l = xl, r = xr; l.resize (yl.size(), 0.0f); r.resize (yl.size(), 0.0f);
            run (t, l, r);
            // the reference's latency is 1881 or 1882 samples (per combination, tape_fit.json ref_latency); ours is shorter
            const int shift = c.refLatency - t.latencySamples();
            double e = 0, s = 0;
            for (size_t i = 0; i + (size_t) std::max (0, shift) < yl.size() && i < l.size(); ++i)
            {
                const size_t j = i + (size_t) shift; if (j >= yl.size()) break;
                const double dl = l[i] - yl[j], dr = r[i] - yr[j]; e += dl * dl + dr * dr; s += (double) yl[j] * yl[j] + (double) yr[j] * yr[j];
            }
            const double nullDb = 10 * std::log10 (e / s);
            UNSCOPED_INFO (c.dir << " wow " << wow << ": voice null " << nullDb << " dB under the reference");
            CHECK (nullDb < -15.0);
        }
    }
}
