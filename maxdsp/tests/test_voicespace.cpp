// Max Voice SPACE (ours): wet off = the input; the echo lands on the tempo (1/8 dotted at 120 BPM = 375 ms, ping-pong
// L then R); the reverb's measured RT60 (Schroeder backward integration of an impulse, slope -5..-25 dB, x3) is the Decay
// set (within 15 %) in every room; it stays finite on a long loud input; the duck lowers the wet under a loud voice.
#include <catch_amalgamated.hpp>
#include "maxdsp/VoiceSpace.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace maxdsp;

namespace
{
    double rt60 (const std::vector<float>& y, double sr)
    {
        std::vector<double> e (y.size()); double s = 0;
        for (size_t i = y.size(); i-- > 0;) { s += (double) y[i] * y[i]; e[i] = s; }
        auto db = [&] (size_t i) { return 10 * std::log10 (e[i] / e[0] + 1e-30); };
        size_t a = 0, b = 0; while (a < e.size() && db (a) > -5) ++a; b = a; while (b < e.size() && db (b) > -25) ++b;
        return (double) (b - a) / sr * 3.0;
    }
}

TEST_CASE ("VoiceSpace: wet off is the input", "[voicespace]")
{
    VoiceSpace s; s.prepare (48000); s.setEcho (VoiceSpace::Note::eighth, true, 50, -80); s.setReverb (VoiceSpace::Room::hall, 2, 20, -80);
    std::vector<float> L (9600), R (9600); std::mt19937 r (3); std::normal_distribution<float> d (0, 0.1f);
    for (auto& v : L) v = d (r); R = L; auto L0 = L;
    float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, 9600);
    double m = 0; for (size_t i = 0; i < L.size(); ++i) m = std::max (m, (double) std::abs (L[i] - L0[i]));
    CHECK (m < 1e-7);
}

TEST_CASE ("VoiceSpace: the echo on the tempo, ping-pong", "[voicespace]")
{
    VoiceSpace s; s.prepare (48000); s.setTempo (120); s.setDuck (0);
    s.setEcho (VoiceSpace::Note::eighthDotted, true, 50, 0); s.setReverb (VoiceSpace::Room::hall, 2, 20, -80);
    const int n = 48000; std::vector<float> L (n, 0.0f), R (n, 0.0f); L[100] = R[100] = 1.0f;
    float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, n);
    auto peakAt = [&] (const std::vector<float>& x, int from) { int k = from; for (int i = from; i < n; ++i) if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) k])) k = i; return k; };
    const int l1 = peakAt (L, 300), r1 = peakAt (R, 300);
    std::printf ("SPACE echo: first L at %.1f ms, first R at %.1f ms\n", (l1 - 100) / 48.0, (r1 - 100) / 48.0);
    CHECK (std::abs ((l1 - 100) / 48.0 - 375.0) < 3.0);
    CHECK (std::abs ((r1 - 100) / 48.0 - 750.0) < 3.0);
}

TEST_CASE ("VoiceSpace: RT60 is the Decay set, every room; stable", "[voicespace]")
{
    for (int room = 0; room < 4; ++room)
        for (double dec : { 1.0, 1.8, 3.0 })
        {
            VoiceSpace s; s.prepare (48000); s.setDuck (0); s.setEcho (VoiceSpace::Note::eighth, true, 0, -80);
            s.setReverb ((VoiceSpace::Room) room, dec, 0, 0);
            const int n = (int) (48000 * (dec * 1.6 + 0.5)); std::vector<float> L (n, 0.0f), R (n, 0.0f); L[10] = R[10] = 1.0f;
            float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, n);
            L[10] = 0;   // the dry impulse out
            // the mid band (octave around 1 kHz, 2nd-order band-pass twice): Decay is the mid-frequency RT60
            { const double w = 2 * M_PI * 1000 / 48000, al = std::sin (w) / (2 * 1.41), a0 = 1 + al;
              const double b0 = al / a0, b2 = -al / a0, a1 = -2 * std::cos (w) / a0, a2 = (1 - al) / a0;
              for (int pass = 0; pass < 2; ++pass) { double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
                for (auto& v : L) { const double x = v, y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; v = (float) y; } } }
            const double t = rt60 (L, 48000);
            std::printf ("SPACE %s decay %.1f s: RT60 %.2f s\n", VoiceSpace::roomName ((VoiceSpace::Room) room), dec, t);
            CHECK (std::abs (t / dec - 1.0) < 0.15);
        }
    VoiceSpace s; s.prepare (48000); s.setDuck (0); s.setEcho (VoiceSpace::Note::quarter, true, 100, 0); s.setReverb (VoiceSpace::Room::lush, 12, 50, 0);
    std::mt19937 r (5); std::normal_distribution<float> d (0, 0.5f); bool ok = true; float mx = 0;
    for (int b = 0; b < 600; ++b)
    { std::vector<float> L (480), R (480); for (auto& v : L) v = d (r); R = L; float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, 480);
      for (float v : L) { ok = ok && std::isfinite (v); mx = std::max (mx, std::abs (v)); } }
    CHECK (ok); CHECK (mx < 100.0f);
}

TEST_CASE ("VoiceSpace: the duck lowers the wet under a loud voice", "[voicespace]")
{
    auto wet = [] (double duck)
    {
        VoiceSpace s; s.prepare (48000); s.setDuck (duck); s.setEcho (VoiceSpace::Note::eighth, true, 30, -80); s.setReverb (VoiceSpace::Room::hall, 2, 0, -10);
        const int n = 96000; std::vector<float> L (n), R; for (int i = 0; i < n; ++i) L[(size_t) i] = 0.3f * (float) std::sin (2 * M_PI * 440 * i / 48000.0);
        R = L; auto x = L; float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, n);
        double e = 0; for (int i = n / 2; i < n; ++i) e += (L[(size_t) i] - x[(size_t) i]) * (double) (L[(size_t) i] - x[(size_t) i]);
        return 10 * std::log10 (e);
    };
    const double off = wet (0), full = wet (100);
    std::printf ("SPACE duck 100 under a -10 dBFS tone: wet %.1f dB\n", full - off);
    CHECK (full - off < -10.0);
}

TEST_CASE ("VoiceSpace: the echo filter band-passes the echo", "[voicespace]")
{
    auto echoLevel = [] (double hz, double lo, double hiF)
    {
        VoiceSpace s; s.prepare (48000); s.setDuck (0); s.setTempo (120); s.setEchoFilter (lo, hiF);
        s.setEcho (VoiceSpace::Note::eighth, true, 0, 0); s.setReverb (VoiceSpace::Room::hall, 1, 0, -80);
        const int n = 48000; std::vector<float> L (n), R; for (int i = 0; i < 6000; ++i) L[(size_t) i] = (float) std::sin (2 * M_PI * hz * i / 48000.0);
        R = L; auto x = L; float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, n);
        double e = 0; for (int i = 12000 + 600; i < 12000 + 5400; ++i) e += (double) (L[(size_t) i] - x[(size_t) i]) * (L[(size_t) i] - x[(size_t) i]);
        return 10 * std::log10 (e / 4800 / 0.5);
    };
    const double mid = echoLevel (1000, 250, 6000), low = echoLevel (80, 250, 6000), high = echoLevel (15000, 250, 6000);
    const double low2 = echoLevel (80, 40, 6000);
    std::printf ("SPACE echo filter 250 Hz - 6 kHz: 1 kHz %.1f, 80 Hz %.1f, 15 kHz %.1f dB; low cut 40 Hz: 80 Hz %.1f dB\n", mid, low, high, low2);
    CHECK (std::abs (mid) < 1.0);
    CHECK (low < mid - 15.0); CHECK (high < mid - 12.0); CHECK (low2 > low + 12.0);
}

TEST_CASE ("VoiceSpace: the reverb EQ takes the lows out of the reverb", "[voicespace]")
{
    auto revLevel = [] (double hz, double lo)
    {
        VoiceSpace s; s.prepare (48000); s.setDuck (0); s.setReverbFilter (lo, 9000);
        s.setEcho (VoiceSpace::Note::eighth, true, 0, -80); s.setReverb (VoiceSpace::Room::hall, 1.5, 0, 0);
        const int n = 48000 * 2; std::vector<float> L (n), R; for (int i = 0; i < n; ++i) L[(size_t) i] = (float) (0.3 * std::sin (2 * M_PI * hz * i / 48000.0));
        R = L; auto x = L; float* ch[2] = { L.data(), R.data() }; s.process (ch, 2, n);
        double e = 0; for (int i = n / 2; i < n; ++i) e += (double) (L[(size_t) i] - x[(size_t) i]) * (L[(size_t) i] - x[(size_t) i]);
        return 10 * std::log10 (e + 1e-30);
    };
    const double a = revLevel (150, 100), b = revLevel (150, 1000);
    std::printf ("SPACE reverb EQ: 150 Hz in the reverb, low cut 100 Hz -> 1 kHz: %.1f dB\n", b - a);
    CHECK (b - a < -20.0);
}
