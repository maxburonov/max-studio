#include <catch_amalgamated.hpp>
#include "maxdsp/Synth.h"
#include <cmath>
using namespace maxdsp::synth;

static std::vector<float> render (Engine& e, int n, std::vector<float>* R = nullptr)
{
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; i += 256) e.process (l.data() + i, r.data() + i, std::min (256, n - i));
    if (R) *R = r; return l;
}
static double rms (const std::vector<float>& v, int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) v[(size_t) i] * v[(size_t) i]; return std::sqrt (s / std::max (1, b - a)); }
static bool finite (const std::vector<float>& v) { for (float x : v) if (!std::isfinite (x) || std::fabs (x) > 4.0f) return false; return true; }

TEST_CASE ("Synth: a note sounds, is finite, and dies after release")
{
    Engine e; e.prepare (44100, 256); Patch p; p.amp.r = 0.1f; e.setPatch (p);
    e.noteOn (60, 0.8f);
    auto a = render (e, 22050); REQUIRE (finite (a)); REQUIRE (rms (a, 4000, 20000) > 0.02);
    e.noteOff (60);
    auto b = render (e, 44100); REQUIRE (rms (b, 30000, 44000) < 1e-4); REQUIRE (e.activeVoices() == 0);
}

TEST_CASE ("Synth: every table and unison setting stays finite at the extremes")
{
    Engine e; e.prepare (48000, 256);
    for (int t = 0; t < tableCount(); ++t)
        for (int note : { 24, 60, 108, 127 })
        {
            Patch p; p.a.table = t; p.a.pos = 0.7f; p.a.unison = 8; p.a.detune = 40; p.b.table = (t + 3) % tableCount(); p.filter.reso = 0.95f; p.filter.cutoff = 200; p.filter.drive = 1; e.setPatch (p);
            e.reset(); e.noteOn (note, 1.0f);
            REQUIRE (finite (render (e, 9600)));
        }
}

TEST_CASE ("Synth: high notes do not alias (energy far above the note stays low)")
{
    // a saw at note 100 (~2.6 kHz): without bandlimiting the folded partials land between the harmonics
    Engine e; e.prepare (44100, 256); Patch p; p.a.table = 2; p.a.pos = 1.0f; p.filter.on = false; p.fx.tilt = 0; p.analog = 0; e.setPatch (p);
    e.noteOn (100, 1.0f); auto s = render (e, 44100); const int n = 32768; std::vector<float> x (s.begin() + 4000, s.begin() + 4000 + n);
    // direct DFT at frequencies between harmonics (f0*(k+0.5)) vs at harmonics
    const double f0 = 440.0 * std::pow (2.0, (100 - 69) / 12.0); double hs = 0, bs = 0; int hc = 0, bc = 0;
    for (int k = 1; f0 * (k + 0.5) < 21000; ++k)
        for (double fr : { f0 * k, f0 * (k + 0.5) })
        {
            double re = 0, im = 0; for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * 3.14159265 * i / n); re += x[(size_t) i] * w * std::cos (2 * 3.14159265 * fr * i / 44100); im += x[(size_t) i] * w * std::sin (2 * 3.14159265 * fr * i / 44100); }
            const double m = std::sqrt (re * re + im * im); if (fr == f0 * k) { hs += m * m; ++hc; } else { bs += m * m; ++bc; }
        }
    REQUIRE (10.0 * std::log10 ((bs / bc) / (hs / hc)) < -45.0);
}

TEST_CASE ("Synth: the filter darkens the sound")
{
    Engine e; e.prepare (44100, 256); Patch p; p.a.table = 0; p.a.pos = 1; p.filter.cutoff = 20000; e.setPatch (p);
    e.noteOn (48, 1.0f); auto bright = render (e, 20000);
    p.filter.cutoff = 400; e.setPatch (p); e.reset(); e.noteOn (48, 1.0f); auto dark = render (e, 20000);
    auto zc = [] (const std::vector<float>& v) { int z = 0; for (size_t i = 5000; i + 1 < v.size(); ++i) z += (v[i] < 0) != (v[i + 1] < 0); return z; };
    REQUIRE (zc (dark) < zc (bright)); REQUIRE (rms (dark, 5000, 20000) > 0.005);
}

TEST_CASE ("Synth: unison widens, mono stays one voice, the breath generator makes air")
{
    Engine e; e.prepare (44100, 256); Patch p; p.a.unison = 7; p.a.detune = 25; p.a.spread = 1; e.setPatch (p);
    e.noteOn (55, 0.9f); std::vector<float> R; auto L = render (e, 20000, &R);
    double d = 0, s = 0; for (int i = 5000; i < 20000; ++i) { d += (L[(size_t) i] - R[(size_t) i]) * (L[(size_t) i] - R[(size_t) i]); s += (L[(size_t) i] + R[(size_t) i]) * (L[(size_t) i] + R[(size_t) i]); }
    REQUIRE (d > 0.01 * s);
    Patch m; m.mode = 2; e.setPatch (m); e.reset(); e.noteOn (60, 1); e.noteOn (64, 1); e.noteOn (67, 1); render (e, 4096); REQUIRE (e.activeVoices() == 1);
    Patch f; f.a.on = false; f.breath.on = true; f.breath.level = 1; f.breath.air = 0.8f; f.filter.on = false; e.setPatch (f); e.reset(); e.noteOn (69, 1);
    auto b = render (e, 20000); REQUIRE (finite (b)); REQUIRE (rms (b, 4000, 20000) > 0.02);
}

TEST_CASE ("Synth: the arpeggiator plays a step pattern in time")
{
    Engine e; e.prepare (44100, 256); e.setTempo (120); Patch p; p.arp.on = true; p.arp.mode = 0; p.arp.rate = 1; p.arp.gate = 0.5f; p.amp.a = 0.001f; p.amp.r = 0.01f; e.setPatch (p);
    e.noteOn (60, 1); e.noteOn (64, 1);
    auto a = render (e, 44100); // 1 s = 2 beats = 4 eighths
    int onsets = 0; double prev = 0; for (int i = 0; i + 441 < (int) a.size(); i += 441) { const double r = rms (a, i, i + 441); if (r > 0.01 && prev < 0.003) ++onsets; prev = r; }
    REQUIRE (onsets >= 3); REQUIRE (onsets <= 5);
    // the sequencer rests on a zero velocity
    p.arp.mode = 5; p.arp.rate = 3; p.arp.seqLen = 4; p.arp.seqVel = { 1, 0, 1, 0 }; p.arp.seqNote = { 0, 0, 7, 0 }; e.setPatch (p); e.reset(); e.noteOn (48, 1);
    auto s = render (e, 44100); REQUIRE (finite (s)); REQUIRE (rms (s, 0, 44100) > 0.005);
}

TEST_CASE ("Synth: the Fall source drops the pitch after the key is released")
{
    Engine e; e.prepare (44100, 256); Patch p; p.a.table = 2; p.a.pos = 0; p.filter.on = false; p.amp = { 0.005f, 0.1f, 1.0f, 0.5f }; p.analog = 0; p.fx.reverb = 0; p.fx.tilt = 0;
    p.matrix[0] = { Src::Fall, Dst::PitchA, -0.15f }; e.setPatch (p); e.noteOn (69, 1.0f);
    auto a = render (e, 22050); e.noteOff (69); auto b = render (e, 11025);
    auto zc = [] (const std::vector<float>& v, int s, int n) { int z = 0; for (int i = s; i + 1 < s + n; ++i) z += v[(size_t) i] < 0 && v[(size_t) i + 1] >= 0; return z; };
    const int held = zc (a, 15000, 4410), early = zc (b, 0, 1470), late = zc (b, 4000, 1470);
    REQUIRE (held >= 43 * 1); REQUIRE (late < early);
}

static double band (const std::vector<float>& v, int a, int n, double f, double sr) { double re = 0, im = 0; for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * i / n), ph = 2 * M_PI * f * i / sr; re += v[(size_t) (a + i)] * w * std::cos (ph); im += v[(size_t) (a + i)] * w * std::sin (ph); } return std::sqrt (re * re + im * im) / n; }

TEST_CASE ("Synth: filter 2 routings, saturation curves, punch and boost do what they say")
{
    const double sr = 44100; Patch base; base.a.table = 2; base.a.pos = 1.0f; base.b.on = false; base.analog = 0; base.filter.cutoff = 3000; base.filter.env = 0; base.filter.key = 0; base.fx.tilt = 0; base.amp = { 0.001f, 0.2f, 1.0f, 0.1f };
    auto run = [&] (const Patch& p, int note = 48) { Engine e; e.prepare (sr, 256); e.setPatch (p); e.noteOn (note, 0.8f); return render (e, 44100); };
    const double f0 = 440.0 * std::pow (2.0, (48 - 69) / 12.0);
    auto ref = run (base);
    SECTION ("serial low-pass 2 below filter 1 takes highs away; balance -1 gives filter 1 back")
    {
        Patch p = base; p.filter2.on = true; p.filter2.type = 0; p.filter2.offset = -2.0f; auto a = run (p); REQUIRE (finite (a));
        REQUIRE (band (a, 8000, 16384, f0 * 12, sr) < 0.5 * band (ref, 8000, 16384, f0 * 12, sr));
        p.filter2.balance = -1.0f; auto b = run (p); REQUIRE (band (b, 8000, 16384, f0 * 12, sr) == Catch::Approx (band (ref, 8000, 16384, f0 * 12, sr)).epsilon (0.02));
    }
    SECTION ("parallel high-pass adds what filter 1 removed")
    {
        Patch p = base; p.filter.cutoff = 400; auto dark = run (p); p.filter2.on = true; p.filter2.routing = 1; p.filter2.type = 1; p.filter2.offset = 3.0f; auto a = run (p); REQUIRE (finite (a));
        REQUIRE (band (a, 8000, 16384, f0 * 40, sr) > 4.0 * band (dark, 8000, 16384, f0 * 40, sr));
    }
    SECTION ("split: osc B goes round filter 1")
    {
        Patch p = base; p.b.on = true; p.b.table = 2; p.b.pos = 1.0f; p.b.oct = 2; p.a.on = false; p.filter.cutoff = 150; auto shut = run (p);
        p.filter2.on = true; p.filter2.routing = 2; p.filter2.type = 0; p.filter2.offset = 5.0f; auto a = run (p); REQUIRE (finite (a)); REQUIRE (rms (a, 8000, 30000) > 3.0 * rms (shut, 8000, 30000));
    }
    SECTION ("every curve is finite and adds harmonics to a sine; off leaves it alone")
    {
        Patch p = base; p.a.table = 0; p.a.pos = 0.0f; p.filter.on = false; auto clean = run (p, 57);
        for (int c = 1; c <= 4; ++c) { p.filter.satCurve = c; p.filter.satAmt = 0.8f; auto a = run (p, 57); REQUIRE (finite (a)); REQUIRE (band (a, 8000, 16384, 660, sr) > 1.5 * band (clean, 8000, 16384, 660, sr) + 1e-5); REQUIRE (std::fabs (rms (a, 8000, 30000)) < 3.0 * rms (clean, 8000, 30000)); }
    }
    SECTION ("punch lifts the first milliseconds only")
    {
        Patch p = base; p.punch = 1.0f; auto a = run (p); REQUIRE (rms (a, 0, 300) > 1.5 * rms (ref, 0, 300)); REQUIRE (rms (a, 20000, 30000) == Catch::Approx (rms (ref, 20000, 30000)).epsilon (0.02));
    }
    SECTION ("low cut takes the bottom away and leaves the rest")
    {
        Patch p = base; p.fx.lowCut = 300.0f; auto a = run (p, 33); auto r2 = run (base, 33); const double f = 440.0 * std::pow (2.0, (33 - 69) / 12.0);
        REQUIRE (finite (a)); REQUIRE (band (a, 8000, 16384, f, sr) < 0.1 * band (r2, 8000, 16384, f, sr)); REQUIRE (band (a, 8000, 16384, f * 20, sr) == Catch::Approx (band (r2, 8000, 16384, f * 20, sr)).epsilon (0.05));
    }
    SECTION ("boost lifts the lows, not the highs")
    {
        Patch p = base; p.fx.boost = 1.0f; auto a = run (p, 33); auto r2 = run (base, 33); const double f = 440.0 * std::pow (2.0, (33 - 69) / 12.0);
        REQUIRE (finite (a)); REQUIRE (band (a, 8000, 16384, f, sr) > 1.5 * band (r2, 8000, 16384, f, sr)); REQUIRE (band (a, 8000, 16384, f * 40, sr) < 1.2 * band (r2, 8000, 16384, f * 40, sr));
    }
}
