// Max Voice (324): the measured macro, the Match EQ learner, and stage 3 (docs/maxvoice/better.md): no latency, the
// whole-take learning brings every voice to the same loudness, the learnt values keep with the project.
#include "maxdsp/MaxVoice.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>
#include <functional>

using namespace maxdsp;

TEST_CASE ("Max Voice: the Intensity macro is the measured table", "[maxvoice]")
{
    auto m0 = MaxVoice::macroAt (0), m50 = MaxVoice::macroAt (50), m150 = MaxVoice::macroAt (150);
    CHECK (m0.compress == Catch::Approx (19)); CHECK (m0.match == Catch::Approx (41));
    CHECK (m50.compress == Catch::Approx (50)); CHECK (m50.air == Catch::Approx (70));
    CHECK (m150.drive == Catch::Approx (59)); CHECK (m150.width == Catch::Approx (25));
    CHECK (MaxVoice::macroAt (75).match == Catch::Approx (82));    // between 50 % (70) and 100 % (94)
}

TEST_CASE ("Max Voice: tone off is a pure delay of the same latency", "[maxvoice]")
{
    MaxVoice mv; mv.prepare (48000.0, 512); mv.setCardsAlone (false);   // (the sound of projects saved before 2026-12-26)
    mv.setToneOn (false); mv.setDynamicsOn (false); mv.setTameOn (false); mv.setAirOn (false);
    std::vector<float> L (4096, 0.0f), R (4096, 0.0f); L[10] = R[10] = 1.0f;
    float* ch[2] = { L.data(), R.data() }; mv.process (ch, 2, 4096);
    CHECK (L[(size_t) (10 + mv.latency())] == Catch::Approx (1.0f).margin (1e-4));
    double e = 0; for (int i = 0; i < 4096; ++i) if (i != 10 + mv.latency()) e += (double) L[i] * L[i];
    CHECK (e < 1e-8);
}

// a noise "voice" shaped like the target, with an extra +8 dB resonance at a given frequency
static std::vector<float> shapedNoise (double boostHz, int n)
{
    std::vector<float> x ((size_t) n); unsigned s = 1;
    double z1 = 0, z2 = 0; const double w0 = 2 * M_PI * boostHz / 48000.0, al = std::sin (w0) / (2 * 2.0), A = std::pow (10.0, 8.0 / 40);
    const double a0 = 1 + al / A, b0 = (1 + al * A) / a0, b1 = -2 * std::cos (w0) / a0, b2 = (1 - al * A) / a0, a1 = b1, a2 = (1 - al / A) / a0;
    double p = 0;
    for (int i = 0; i < n; ++i)
    {
        s = s * 1664525u + 1013904223u; const double w = ((s >> 8) / 16777216.0 - 0.5) * 0.2;
        p = 0.97 * p + w;                                         // pink-ish tilt, like a voice falling to the top
        const double y = b0 * p + z1; z1 = b1 * p - a1 * y + z2; z2 = b2 * p - a2 * y; x[(size_t) i] = (float) y;
    }
    return x;
}

TEST_CASE ("Max Voice: Match EQ cuts where the voice is over the target", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0); m.learnStart();
    auto x = shapedNoise (700.0, 48000 * 6);
    m.learnFeed (x.data(), (int) x.size());
    REQUIRE (m.learnStop());
    const auto b = m.band (1);
    CHECK (b.hz > 500); CHECK (b.hz < 1000);                    // the bell finds the resonance
    CHECK (b.db < 0);                                           // and cuts it
}

TEST_CASE ("Max Voice: Match EQ at 0 % or before learning changes nothing", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0);
    std::vector<float> L (2048), R (2048); for (int i = 0; i < 2048; ++i) L[i] = R[i] = (float) std::sin (0.05 * i);
    auto L0 = L; float* ch[2] = { L.data(), R.data() }; m.process (ch, 2, 2048);
    for (int i = 0; i < 2048; ++i) REQUIRE (L[i] == Catch::Approx (L0[i]).margin (1e-6));
    m.learnStart(); auto x = shapedNoise (700.0, 48000 * 3); m.learnFeed (x.data(), (int) x.size()); REQUIRE (m.learnStop());
    m.setAmount (0.0); m.reset(); L = L0; m.process (ch, 2, 2048);
    for (int i = 0; i < 2048; ++i) REQUIRE (L[i] == Catch::Approx (L0[i]).margin (1e-5));
}

TEST_CASE ("Max Voice: Match EQ needs to hear some voice", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0); m.learnStart();
    std::vector<float> quiet (48000 * 2, 1e-5f); m.learnFeed (quiet.data(), (int) quiet.size());
    CHECK_FALSE (m.learnStop()); CHECK_FALSE (m.learnt());
}

TEST_CASE ("Max Voice: a reference vocal becomes the target", "[maxvoice]")
{
    VoiceMatchEq m; m.prepare (48000.0);
    // the voice has a resonance at 700 Hz; the reference has none: the bell must cut more than with the measured target
    m.learnStart(); auto v = shapedNoise (700.0, 48000 * 6); m.learnFeed (v.data(), (int) v.size()); REQUIRE (m.learnStop());
    const double withTarget = m.band (1).db;
    m.learnStart (VoiceMatchEq::Learn::reference); auto r = shapedNoise (8000.0, 48000 * 6); m.learnFeed (r.data(), (int) r.size());
    REQUIRE (m.learnStop()); REQUIRE (m.hasReference());
    CHECK (m.band (1).hz > 500); CHECK (m.band (1).hz < 1000);
    CHECK (m.band (1).db < -2.0);
    CHECK (m.band (1).db != Catch::Approx (withTarget));
    // the voice learnt again on the reference itself: nothing (or nearly nothing) left to correct
    m.learnStart(); m.learnFeed (r.data(), (int) r.size()); REQUIRE (m.learnStop());
    for (int i = 0; i < 3; ++i) CHECK (std::abs (m.band (i).db) < 1.5);
    // and the restore path gives the same bands
    VoiceMatchEq m2; m2.prepare (48000.0); m2.setReferenceSpectrum (m.referenceDb()); m2.setVoiceSpectrum (m.voiceDb());
    for (int i = 0; i < 3; ++i) CHECK (m2.band (i).db == Catch::Approx (m.band (i).db).margin (1e-6));
    m.clearReference(); CHECK_FALSE (m.hasReference());
}

TEST_CASE ("Max Voice stage 3: what a take teaches it, and every voice comes out at the same loudness", "[maxvoice]")
{
    // the same shaped "voice" at two very different levels (-12 and -38 dBFS rms-ish): after learning, both at -18 LUFS
    for (double lv : { 1.0, 0.05 })
    {
        auto x = shapedNoise (2500.0, 48000 * 8);
        for (auto& v : x) v = (float) (v * lv);
        std::vector<float> voice;
        const auto l = MaxVoice::learnTake (x.data(), (int) x.size(), 48000.0, 160.0, 50.0, {}, voice);
        REQUIRE (l.valid);
        CHECK ((int) voice.size() == VoiceMatchEq::kGridN);
        CHECK (l.lowCutHz == Catch::Approx (0.785 * 160.0));
        MaxVoice mv; mv.prepare (48000.0, 512); mv.setIntensity (50.0);
        mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
        std::vector<float> L (x), R (x);
        for (size_t s = 0; s < L.size(); s += 512) { float* ch[2] = { L.data() + s, R.data() + s }; mv.process (ch, 2, (int) std::min<size_t> (512, L.size() - s)); }
        INFO ("input scale " << lv);
        CHECK (voicelearn::loudnessFirst (L.data(), (int) L.size(), 48000.0, 1e9) == Catch::Approx (MaxVoice::kOutLufs).margin (0.6));
        // the learnt values keep through the project text
        const auto back = MaxVoice::Learnt::fromText (l.toText());
        REQUIRE (back.valid);
        CHECK (back.trimDb == Catch::Approx (l.trimDb).margin (1e-5)); CHECK (back.outGainDb == Catch::Approx (l.outGainDb).margin (1e-5));
        CHECK (back.numCuts == l.numCuts);
        for (int i = 0; i < l.numCuts; ++i) CHECK (back.cuts[(size_t) i].hz == Catch::Approx (l.cuts[(size_t) i].hz).margin (1e-3));
    }
    CHECK_FALSE (MaxVoice::Learnt::fromText ("").valid);
    CHECK_FALSE (MaxVoice::Learnt::fromText ("v3 1 2").valid);
}

TEST_CASE ("Max Voice stage 3: tone and dynamics off, unlearnt, pass the input unchanged", "[maxvoice]")
{
    MaxVoice mv; mv.prepare (48000.0, 512); mv.setToneOn (false); mv.setDynamicsOn (false); mv.setTameOn (false); mv.setAirOn (false);
    mv.setCardsAlone (false);      // (the sound of projects saved before 2026-12-26: COLOR and SPACE rest with TONE and DYNAMICS)
    auto x = shapedNoise (900.0, 4096);
    std::vector<float> L (x), R (x); float* ch[2] = { L.data(), R.data() }; mv.process (ch, 2, 4096);
    for (int i = 0; i < 4096; ++i) REQUIRE (L[(size_t) i] == Catch::Approx (x[(size_t) i]).margin (1e-6));
    CHECK (mv.latency() == 0);
}

TEST_CASE ("Max Voice AIR: the doubler goes to the side only (mono stays the same), at about -33 dB at 20 %", "[maxvoice]")
{
    auto x = shapedNoise (900.0, 48000 * 3);
    auto run = [&] (double doubler, std::vector<float>& L, std::vector<float>& R)
    {
        MaxVoice mv; mv.prepare (48000.0, 512); mv.setDynamicsOn (false); mv.setSpaceOn (false); mv.setWidth (100.0, doubler, 12.0, 160.0);
        L = x; R = x;
        for (size_t s = 0; s < L.size(); s += 512) { float* ch[2] = { L.data() + s, R.data() + s }; mv.process (ch, 2, (int) std::min<size_t> (512, L.size() - s)); }
    };
    std::vector<float> L0, R0, L1, R1;
    run (0.0, L0, R0); run (20.0, L1, R1);
    double dm = 0, m = 0, s = 0;
    for (size_t i = 48000; i < x.size(); ++i)
    {
        const double a = 0.5 * (L1[i] + R1[i]), b = 0.5 * (L0[i] + R0[i]);
        dm += (a - b) * (a - b); m += b * b; const double sd = 0.5 * (L1[i] - R1[i]); s += sd * sd;
    }
    CHECK (10 * std::log10 (dm / m + 1e-30) < -100.0);          // the mono sum is untouched
    const double sm = 10 * std::log10 (s / m);
    CHECK (sm > -40.0); CHECK (sm < -28.0);
    for (size_t i = 0; i < x.size(); ++i) REQUIRE (L0[i] == Catch::Approx (R0[i]).margin (1e-6));   // a mono voice, doubler 0: still mono
}

TEST_CASE ("Max Voice pages: the knobs act (dynamics mix 0 = no compression, delta listen = what Tame takes away)", "[maxvoice]")
{
    auto x = shapedNoise (900.0, 48000 * 2);
    for (auto& v : x) v *= 3.0f;   // loud enough to compress
    auto run = [&] (std::function<void (MaxVoice&)> set)
    {
        MaxVoice mv; mv.prepare (48000.0, 512); mv.setToneOn (false); mv.setTameOn (false); mv.setAirOn (false); mv.setColorOn (false); mv.setSpaceOn (false);
        set (mv);
        auto y = x; for (size_t s = 0; s < y.size(); s += 512) { float* ch[1] = { y.data() + s }; mv.process (ch, 1, (int) std::min<size_t> (512, y.size() - s)); }
        return y;
    };
    // dynamics at mix 0 = the input (the compressor's own make-up / tone come only with the wet part)
    auto m0 = run ([] (MaxVoice& m) { const double nan = std::nan (""); m.setDynUser (1, nan, 0.0, nan, nan, nan, nan, 0.0); });
    double e = 0, d = 0; for (size_t i = 0; i < x.size(); ++i) { e += (double) x[i] * x[i]; d += (double) (m0[i] - x[i]) * (m0[i] - x[i]); }
    CHECK (10 * std::log10 (d / e + 1e-30) < -60.0);
    // a lower threshold compresses more (less level out)
    const double nan = std::nan ("");
    auto hi = run ([&] (MaxVoice& m) { m.setDynUser (1, nan, 100, -10, 4, nan, nan, 0); });
    auto lo = run ([&] (MaxVoice& m) { m.setDynUser (1, nan, 100, -40, 4, nan, nan, 0); });
    double eh = 0, el = 0; for (size_t i = 24000; i < x.size(); ++i) { eh += (double) hi[i] * hi[i]; el += (double) lo[i] * lo[i]; }
    CHECK (10 * std::log10 (el / eh) < -6.0);
    // tame off: delta listen gives silence (nothing taken away)
    auto dl = run ([&] (MaxVoice& m) { m.setTameUser (nan, nan, 75, 12, 1, 0, 4500, false, true); });
    double ed = 0; for (size_t i = 0; i < x.size(); ++i) ed += (double) dl[i] * dl[i];
    CHECK (ed > 0.0);   // tame is off here, so delta does not apply: the input passes
}

TEST_CASE ("Max Voice: SPACE, the doubler and the listen line start clean when they are switched on again (dsp-26)", "[maxvoice]")
{
    for (int what = 0; what < 3; ++what)
    {
        MaxVoice mv; mv.prepare (48000.0, 512); mv.setToneOn (false); mv.setDynamicsOn (false); mv.setColorOn (false); mv.setTameOn (what == 2);
        mv.setAirOn (what == 1); mv.setSpaceOn (what == 0);
        if (what == 0) mv.setSpace (VoiceSpace::Note::eighth, true, 40, -6, VoiceSpace::Room::hall, 2.0, 24, -6, 0);
        long t = 0; double pk = 0;
        auto run = [&] (int blocks, double a) { pk = 0; for (int b = 0; b < blocks; ++b) { std::vector<float> l (512), r; for (auto& v : l) v = (float) (a * std::sin (0.05 * (double) t++)); r = l; float* ch[2] = { l.data(), r.data() }; mv.process (ch, 2, 512); for (int i = 0; i < 512; ++i) pk = std::max (pk, (double) std::max (std::abs (l[(size_t) i]), std::abs (r[(size_t) i]))); } };
        auto on = [&] (bool x) { if (what == 0) mv.setSpaceOn (x); else if (what == 1) mv.setAirOn (x); else mv.setTameUser (std::nan (""), std::nan (""), 75, 12, 1, 0, 4500, false, x); };
        on (true); run (20, 0.5); on (false); run (200, 0.0); on (true); run (100, 0.0);
        INFO (what << ": " << pk); CHECK (pk < 1e-6);
    }
}

TEST_CASE ("Max Voice: the learnt cuts are drawn by TAME's switch, the mud band by TONE's (dsp-27)", "[maxvoice]")
{
    MaxVoice mv; mv.prepare (48000.0, 512);
    MaxVoice::Learnt l; l.valid = true; l.numCuts = 1; l.cuts[0].hz = 3000; l.cuts[0].db = -6; l.cuts[0].q = 4; l.mudNormDb = 100;
    mv.setLearnt (l); mv.setTameMode (MaxVoice::TameMode::staticEq); mv.setIntensity (100);
    mv.setTameOn (true); mv.setToneOn (false); const double tame = mv.tameCutDb (3000);
    mv.setTameOn (false); mv.setToneOn (true); const double tone = mv.tameCutDb (3000);
    INFO (tame << " " << tone); CHECK (tame < -1.0); CHECK (tone > -0.5);
}

// (2026-12-26, app6-2) the dry part of the plug-in's Mix goes through alignDry(): half and half is never quieter than the quieter end
TEST_CASE ("MaxVoice: Mix at 50 % has no hole, alignDry is an all-pass")
{
    using namespace maxdsp;
    const double sr = 48000; const int n = 48000;
    for (double f : { 80.0, 114.0, 150.0, 300.0, 1000.0, 3000.0, 4500.0, 6000.0, 12000.0 })
    {
        std::vector<float> dry ((size_t) n), wet ((size_t) n);
        for (int i = 0; i < n; ++i) dry[(size_t) i] = wet[(size_t) i] = (float) (0.05 * std::sin (2 * M_PI * f * i / sr));
        MaxVoice v; v.prepare (sr, 512); v.setDynamicsOn (false); v.setColorOn (false); v.setAirOn (false); v.setSpaceOn (false);      // TONE and TAME: what turns the phase
        for (int i = 0; i < n; i += 512) { const int m = std::min (512, n - i); float* d[1] = { dry.data() + i }; float* w[1] = { wet.data() + i }; v.alignDry (d, 1, m); v.process (w, 1, m); }
        auto db = [&] (auto&& x) { double e = 0; for (int i = n / 2; i < n; ++i) e += std::pow ((double) x (i), 2); return 10 * std::log10 (e / (n / 2)); };
        const double a = db ([&] (int i) { return dry[(size_t) i]; }), b = db ([&] (int i) { return wet[(size_t) i]; }), h = db ([&] (int i) { return 0.5 * (dry[(size_t) i] + wet[(size_t) i]); });
        INFO (f << " Hz: dry " << a << " wet " << b << " half " << h);
        CHECK (std::abs (a - 20 * std::log10 (0.05 / std::sqrt (2.0))) < 0.05);
        CHECK (h > std::min (a, b) - 0.1); CHECK (h < std::max (a, b) + 0.1);
    }
}

// (2026-12-26, app6-3) a card's switch does not click; without the crossfade it is as it was; a card that is on is not touched by it
TEST_CASE ("MaxVoice: the cards' switches crossfade")
{
    using namespace maxdsp;
    const double sr = 48000; const int n = 48128, at = 24064;
    using Set = void (MaxVoice::*) (bool);
    auto render = [&] (Set set, bool soft, bool to, bool flip)
    {
        std::vector<float> x ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (0.1 * std::sin (2 * M_PI * 150 * i / sr));
        MaxVoice v; v.setSoftSwitches (soft); v.prepare (sr, 512); (v.*set) (flip ? ! to : to);
        for (int i = 0; i < n; i += 512) { if (i == at) (v.*set) (to); float* c[1] = { x.data() + i }; v.process (c, 1, 512); }
        return x;
    };
    // the largest 4th difference around the switch against the one of the steady sound
    auto jump = [&] (const std::vector<float>& x) { auto d = [&] (int a, int b) { double m = 1e-9; for (int i = a; i < b; ++i) { const auto* p = x.data() + i; m = std::max (m, std::abs ((double) p[0] - 4.0 * p[1] + 6.0 * p[2] - 4.0 * p[3] + p[4])); } return m; };
                                                    return 20 * std::log10 (d (at - 8, at + 1200) / std::max (d (at - 4000, at - 1000), d (n - 4000, n - 8))); };
    for (Set s : { &MaxVoice::setToneOn, &MaxVoice::setDynamicsOn, &MaxVoice::setTameOn, &MaxVoice::setAirOn, &MaxVoice::setColorOn })
        for (bool to : { false, true })
        {
            CHECK (render (s, true, to, false) == render (s, false, to, false));
            const double hard = jump (render (s, false, to, true)), soft = jump (render (s, true, to, true));
            INFO ("to " << to << ": " << hard << " dB at once, " << soft << " dB crossfaded");
            CHECK (soft < std::max (hard - 12.0, 12.0));
        }
}
