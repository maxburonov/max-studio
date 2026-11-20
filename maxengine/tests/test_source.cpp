// Max Engine part 3 (ours): files read in pieces. A source must give the file's own samples wherever it is read,
// keep only the pieces near its cursors, and in real time never wait for the disk.
#include <catch_amalgamated.hpp>
#include "maxengine/Player.h"
#include "maxengine/Render.h"
#include <chrono>
#include <cmath>
#include <thread>

using namespace maxengine;

namespace
{
    std::string tmp (const std::string& name) { return std::string (std::getenv ("TMPDIR") != nullptr ? std::getenv ("TMPDIR") : "/tmp") + "/" + name; }
    Audio ramp (int channels, size_t frames)
    {
        Audio a; a.sampleRate = 48000; a.ch.assign ((size_t) channels, std::vector<float> (frames));
        for (size_t i = 0; i < frames; ++i) for (int c = 0; c < channels; ++c) a.ch[(size_t) c][i] = (float) ((i * 7 + (size_t) c * 13) % 20011) / 20011.0f - 0.5f;
        return a;
    }
    // a reader that counts what it is asked for (and can be slow)
    struct Counting : FileReader
    {
        std::unique_ptr<FileReader> in; std::atomic<long long>* framesRead; int sleepMs = 0;
        double sampleRate() const override { return in->sampleRate(); }
        int channels() const override { return in->channels(); }
        long long frames() const override { return in->frames(); }
        bool read (long long s, int n, float* const* d) override
        {
            if (sleepMs > 0) std::this_thread::sleep_for (std::chrono::milliseconds (sleepMs));
            framesRead->fetch_add (n); return in->read (s, n, d);
        }
    };
}

TEST_CASE ("source: a WAV read in pieces gives the file's samples - 16, 24 bit and float, mono on both sides, silence outside")
{
    const auto a = ramp (2, 100000);
    writeWavFloat (tmp ("me_src.wav"), a);
    StreamSource s (openWavReader (tmp ("me_src.wav")), 4096);
    REQUIRE (s.frames() == 100000); REQUIRE (s.channels() == 2);
    auto* cur = s.addCursor();
    std::vector<float> l (9000), r (9000);
    for (long long start : { 0LL, 4095LL, 50000LL, 99000LL, -300LL, 95000LL })
    {
        s.read (*cur, start, 9000, l.data(), r.data(), true);
        bool same = true;
        for (int i = 0; i < 9000; ++i)
        {
            const long long f = start + i;
            const float wl = f >= 0 && f < 100000 ? a.ch[0][(size_t) f] : 0.0f, wr = f >= 0 && f < 100000 ? a.ch[1][(size_t) f] : 0.0f;
            same = same && l[(size_t) i] == wl && r[(size_t) i] == wr;
        }
        INFO ("from " << start);
        CHECK (same);
    }
    const auto m = ramp (1, 5000);
    writeWavFloat (tmp ("me_src_mono.wav"), m);
    StreamSource mono (openWavReader (tmp ("me_src_mono.wav")), 1024);
    auto* mc = mono.addCursor();
    mono.read (*mc, 1000, 3000, l.data(), r.data(), true);
    CHECK (l[5] == m.ch[0][1005]); CHECK (r[5] == m.ch[0][1005]);
}

TEST_CASE ("source: only the pieces near the cursors are kept; without waiting a missing piece is silence and is counted")
{
    writeWavFloat (tmp ("me_src_long.wav"), ramp (1, 400000));
    std::atomic<long long> readFrames { 0 };
    auto counting = std::make_unique<Counting>(); counting->in = openWavReader (tmp ("me_src_long.wav")); counting->framesRead = &readFrames;
    StreamSource s (std::move (counting), 4096);
    auto* cur = s.addCursor();
    std::vector<float> l (512), r (512);
    s.read (*cur, 0, 512, l.data(), r.data(), false);          // nothing loaded yet: silence, counted
    CHECK (s.misses() == 512); CHECK (l[100] == 0.0f);
    s.preload (2, 0);
    CHECK (readFrames.load() == 3 * 4096);                      // the chunk it is in and two ahead
    s.read (*cur, 0, 512, l.data(), r.data(), false);
    CHECK (s.misses() == 512); CHECK (l[100] != 0.0f);
    // played to the end in blocks, the loader served after each: never more than a few chunks read ahead, none missed
    long long epoch = 0;
    for (long long f = 512; f + 512 <= 400000; f += 512)
    {
        s.read (*cur, f, 512, l.data(), r.data(), false);
        ++epoch; s.preload (2, epoch);
    }
    CHECK (s.misses() == 512);
    CHECK (readFrames.load() <= 400000 + 4096);                 // each chunk read once (the last one is short)
}

TEST_CASE ("engine: real time - the same samples as the render, no underruns when the disk keeps up; a slow disk gives silence, not a wait")
{
    writeWavFloat (tmp ("me_rt_src.wav"), ramp (2, 96000));
    Project p; p.length = 2.0; p.sources["s"] = tmp ("me_rt_src.wav");
    for (int i = 0; i < 6; ++i)
    {
        Track t; t.volumeDb = -6.0 - i; t.pan = -0.5 + 0.2 * i;
        Clip c; c.source = "s"; c.start = 0.1 * i; c.length = 1.2; c.offset = 0.05 * i; c.fadeIn = 0.01; c.fadeOut = 0.02;
        t.clips.push_back (c);
        Clip late = c; late.start = 1.5; late.length = 0.4; late.offset = 1.0; t.clips.push_back (late);      // one that starts later (its piece must be there in time)
        p.tracks.push_back (t);
    }
    const auto want = render (p);

    Player::Options o; o.maxBlockSize = 256; o.threads = 2; o.realTime = true; o.chunkFrames = 4096; o.aheadChunks = 8;
    Player pl (p, o);
    Audio got; got.sampleRate = 48000; got.ch.assign (2, std::vector<float> (96000));
    // (paced: a real audio device asks for 256 frames every 5.3 ms; here every 0.5 ms - ten times faster than real)
    for (long long f = 0; f < 96000; f += 256)
    {
        const int n = (int) std::min<long long> (256, 96000 - f);
        pl.process (got.ch[0].data() + f, got.ch[1].data() + f, n);
        std::this_thread::sleep_for (std::chrono::microseconds (500));
    }
    CHECK (pl.underruns() == 0);
    if (pl.underruns() == 0) { CHECK (got.ch[0] == want.ch[0]); CHECK (got.ch[1] == want.ch[1]); }

    // a disk that takes 30 ms per piece, the audio not paced at all: process() must come back at once every time
    Player::Options slow = o;
    slow.readers = [] (const std::string& path) { auto c = std::make_unique<Counting>(); static std::atomic<long long> sink { 0 }; c->in = openWavReader (path); c->framesRead = &sink; c->sleepMs = 30; return c; };
    slow.aheadChunks = 1;
    Player sp (p, slow);
    std::vector<float> l (256), r (256);
    double worstMs = 0;
    for (long long f = 0; f < 96000; f += 256)
    {
        const auto t0 = std::chrono::steady_clock::now();
        sp.process (l.data(), r.data(), 256);
        worstMs = std::max (worstMs, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
    }
    CHECK (sp.underruns() > 0);              // the disk could not keep up: silence, counted
    CHECK (worstMs < 25.0);                  // and no block waited for a 30 ms read
}
