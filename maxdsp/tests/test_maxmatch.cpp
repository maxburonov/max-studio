// Max Match (376): the fit. A "reference" is made from one made vocal with a known mix (shelves, a squeeze, a delay, a
// reverb); ANOTHER made vocal (other notes, other lengths) is fitted to its portrait, and the result's portrait must
// come close to the reference's, part by part. Made signals only - no real vocal, no separated stem.
#include "maxdsp/MaxMatch.h"
#include "made_voice.h"
#include <catch_amalgamated.hpp>
#include <cstdio>

using namespace maxdsp;
using namespace madevoice;

namespace
{
    VoicePortrait portrait (const std::vector<float>& x) { return VoicePortrait::measure (x.data(), nullptr, (int) x.size(), kSr); }
    void print (const char* name, const MaxMatch::Fit& f)
    {
        const auto &t = f.target, &b = f.before, &a = f.after;
        std::printf ("%s (%d runs)\n  part        reference   before    after\n", name, f.runs);
        std::printf ("  tone rms    %9s %8.2f %8.2f dB\n", "0", f.toneBeforeDb, f.toneAfterDb);
        std::printf ("  spread      %9.2f %8.2f %8.2f dB\n", t.spreadDb, b.spreadDb, a.spreadDb);
        std::printf ("  peaks       %9.2f %8.2f %8.2f dB\n", t.peakDb, b.peakDb, a.peakDb);
        std::printf ("  s           %9.2f %8.2f %8.2f dB\n", t.sibilanceDb, b.sibilanceDb, a.sibilanceDb);
        std::printf ("  tail        %9.2f %8.2f %8.2f dB\n", t.tailDb, b.tailDb, a.tailDb);
        std::printf ("  decay       %9.2f %8.2f %8.2f s\n", t.decaySec, b.decaySec, a.decaySec);
        std::printf ("  repeat      %9.1f %8.1f %8.1f ms\n", t.echoMs, b.echoMs, a.echoMs);
        std::printf ("  repeat lvl  %9.2f %8.2f %8.2f dB\n", t.echoDb, b.echoDb, a.echoDb);
        std::printf ("  loudness    %9.2f %8.2f %8.2f LUFS\n", t.loudnessLufs, b.loudnessLufs, a.loudnessLufs);
        for (auto& n : f.notes) std::printf ("  note: %s\n", n.c_str());
        std::printf ("  %s\n", f.settings.toText().c_str());
    }
}

TEST_CASE ("Max Match: the bells together hit the wanted curve at their centres", "[maxmatch]")
{
    std::array<double, MaxMatch::kEq> want {};
    for (int i = 0; i < MaxMatch::kEq; ++i) want[(size_t) i] = 6.0 * std::sin (i * 0.9) - 2.0;
    MaxMatch::Settings s; s.valid = true; s.eqDb = MaxMatch::solveEq (want, 48000.0);
    MaxMatch m; m.prepare (48000.0); m.set (s);
    for (int i = 0; i < MaxMatch::kEq; ++i) { INFO ("band " << i); CHECK (m.eqCurveDb (MaxMatch::eqHz (i)) == Catch::Approx (want[(size_t) i]).margin (0.15)); }
}

TEST_CASE ("Max Match: nothing set = the sound untouched; the settings keep as text", "[maxmatch]")
{
    auto x = voice (3.0); auto L = x, R = x; float* ch[2] = { L.data(), R.data() };
    MaxMatch m; m.prepare (48000.0); m.process (ch, 2, (int) x.size());
    double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (L[i] - x[i]));
    CHECK (d == 0.0);
    MaxMatch::Settings s; s.valid = true; s.eqDb[3] = -3.25; s.compOn = true; s.compThrDb = -27.5; s.peakOn = true; s.peakDb = -6.5; s.deessPct = 88; s.deessNormalDb = -14.5;
    s.echoMs = 375; s.echoDb = -14; s.echoFbPct = 25; s.room = 2; s.revDecay = 2.1; s.revPreMs = 30; s.revDb = -17; s.sideDb = 2; s.outDb = -1.5;
    const auto r = MaxMatch::Settings::fromText (s.toText());
    CHECK (r.valid); CHECK (r.eqDb[3] == Catch::Approx (-3.25)); CHECK (r.compOn); CHECK (r.compThrDb == Catch::Approx (-27.5)); CHECK (r.peakOn);
    CHECK (r.peakDb == Catch::Approx (-6.5)); CHECK (r.deessPct == Catch::Approx (88)); CHECK (r.deessNormalDb == Catch::Approx (-14.5));
    CHECK (r.echoMs == Catch::Approx (375)); CHECK (r.echoDb == Catch::Approx (-14)); CHECK (r.echoFbPct == Catch::Approx (25)); CHECK (r.room == 2);
    CHECK (r.revDecay == Catch::Approx (2.1)); CHECK (r.revPreMs == Catch::Approx (30)); CHECK (r.revDb == Catch::Approx (-17)); CHECK (r.sideDb == Catch::Approx (2)); CHECK (r.outDb == Catch::Approx (-1.5));
    CHECK_FALSE (MaxMatch::Settings::fromText ("rubbish").valid);
}

TEST_CASE ("Max Match: another vocal is brought to a reference's portrait", "[maxmatch]")
{
    // the reference: brighter, less low-mid, squeezed, "s" tamed, a 375 ms delay and a 1.6 s reverb
    auto ref = voice (40.0, 0.6, false, 7);
    ref = shelved (shelved (ref, 6000.0, 6.0, true), 250.0, -4.0, false);
    ref = squeezed (ref, -34.0);
    ref = withTail (withRepeat (ref, 375.0, -12.0), 1.6, -14.0);
    const auto target = portrait (ref);
    REQUIRE (target.valid);
    const auto own = voice (30.0, 1.0, false, 21);
    const auto f = MaxMatch::fit (own.data(), nullptr, (int) own.size(), kSr, target);
    print ("fit to a made reference", f);
    REQUIRE (f.settings.valid);
    CHECK (f.toneAfterDb < 0.5 * f.toneBeforeDb);
    CHECK (f.after.spreadDb == Catch::Approx (target.spreadDb).margin (1.0));
    CHECK (f.after.sibilanceDb == Catch::Approx (target.sibilanceDb).margin (1.5));
    CHECK (f.after.tailDb == Catch::Approx (target.tailDb).margin (2.0));
    CHECK (f.after.decaySec == Catch::Approx (target.decaySec).epsilon (0.25));
    CHECK (f.after.echoMs == Catch::Approx (375.0).margin (1.0));
    CHECK (f.after.echoDb == Catch::Approx (target.echoDb).margin (2.0));
    CHECK (f.after.loudnessLufs == Catch::Approx (f.before.loudnessLufs).margin (0.5));
}

TEST_CASE ("Max Match: a dry, plain reference adds no delay and no reverb", "[maxmatch]")
{
    const auto target = portrait (voice (30.0, 1.0, false, 7));
    const auto own = voice (30.0, 1.0, false, 21);
    const auto f = MaxMatch::fit (own.data(), nullptr, (int) own.size(), kSr, target);
    print ("fit to a dry reference", f);
    REQUIRE (f.settings.valid);
    CHECK (f.settings.echoMs == 0.0); CHECK (f.settings.revDb <= -80.0);
}

TEST_CASE ("Max Match: no fit without a reference or without singing; a stop leaves nothing", "[maxmatch]")
{
    const auto own = voice (20.0); const auto target = portrait (voice (20.0, 1.0, false, 3));
    CHECK_FALSE (MaxMatch::fit (own.data(), nullptr, (int) own.size(), kSr, VoicePortrait()).settings.valid);
    std::vector<float> quiet (48000 * 10, 0.0f);
    CHECK_FALSE (MaxMatch::fit (quiet.data(), nullptr, (int) quiet.size(), kSr, target).settings.valid);
    int calls = 0;
    CHECK_FALSE (MaxMatch::fit (own.data(), nullptr, (int) own.size(), kSr, target, [&] (double) { return ++calls < 3; }).settings.valid);
}
