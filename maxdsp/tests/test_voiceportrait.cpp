// Max Match (376): VoicePortrait - each number is checked on a made "vocal" with a known property (a tail of a known
// decay, a repeat of a known time and level, a known squeeze of the level, quieter "s", a known side level).
// Made signals only: no real vocal and no separated stem was measured here.
#include "maxdsp/VoicePortrait.h"
#include "made_voice.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

using namespace madevoice;
namespace
{
    VoicePortrait mono (const std::vector<float>& x) { return VoicePortrait::measure (x.data(), nullptr, (int) x.size(), kSr); }
}

TEST_CASE ("Voice portrait: a dry voice - no tail, no repeat, mono; silence and a second of sound are not a portrait", "[voiceportrait]")
{
    const auto p = mono (voice (40.0));
    REQUIRE (p.valid); CHECK ((int) p.toneDb.size() == VoicePortrait::kToneN);
    CHECK (p.ends >= 10); CHECK (p.tailDb < -40.0); CHECK (p.decaySec == 0.0);
    CHECK (p.echoMs == 0.0); CHECK (p.widthDb == -100.0);
    CHECK (p.loudnessLufs > -40.0); CHECK (p.loudnessLufs < -5.0);
    std::vector<float> quiet (48000 * 5, 0.0f);
    CHECK_FALSE (mono (quiet).valid);
    const auto shortOne = voice (0.9);
    CHECK_FALSE (mono (shortOne).valid);
}

TEST_CASE ("Voice portrait: the level of the whole file does not change the portrait's shape numbers", "[voiceportrait]")
{
    auto x = voice (30.0); const auto a = mono (x);
    for (auto& v : x) v *= 0.25f;
    const auto b = mono (x);
    CHECK (b.levelDb == Catch::Approx (a.levelDb - 12.04).margin (0.05));
    CHECK (b.loudnessLufs == Catch::Approx (a.loudnessLufs - 12.04).margin (0.1));
    CHECK (b.spreadDb == Catch::Approx (a.spreadDb).margin (0.05));
    CHECK (b.peakDb == Catch::Approx (a.peakDb).margin (0.15));
    CHECK (b.sibilanceDb == Catch::Approx (a.sibilanceDb).margin (0.05));
}

TEST_CASE ("Voice portrait: the tail's decay and level follow the reverb", "[voiceportrait]")
{
    const auto dry = voice (60.0);
    for (double rt : { 0.8, 1.5, 2.5 })
    {
        const auto p = mono (withTail (dry, rt, -12.0));
        INFO ("RT60 " << rt << " measured " << p.decaySec << " tail " << p.tailDb << " ends " << p.ends);
        REQUIRE (p.ends >= 3);
        CHECK (p.decaySec == Catch::Approx (rt).epsilon (0.25));
    }
    const auto quiet = mono (withTail (dry, 1.5, -20.0)), mid = mono (withTail (dry, 1.5, -12.0)), loud = mono (withTail (dry, 1.5, -6.0));
    INFO ("tails " << quiet.tailDb << " " << mid.tailDb << " " << loud.tailDb);
    CHECK (mid.tailDb - quiet.tailDb == Catch::Approx (8.0).margin (2.0));
    CHECK (loud.tailDb - mid.tailDb == Catch::Approx (6.0).margin (2.0));
}

TEST_CASE ("Voice portrait: a repeat's time and level are found; none where there is none", "[voiceportrait]")
{
    const auto dry = voice (60.0);
    for (double ms : { 125.0, 375.0, 500.0 })
        for (double db : { -8.0, -16.0 })
        {
            const auto p = mono (withRepeat (dry, ms, db));
            INFO ("repeat " << ms << " ms " << db << " dB: found " << p.echoMs << " ms " << p.echoDb << " dB");
            CHECK (p.echoMs == Catch::Approx (ms).margin (1.0));
            CHECK (p.echoDb == Catch::Approx (db).margin (1.5));
        }
    // with feedback: the second repeat is seen
    const auto fb = mono (withRepeat (dry, 300.0, -10.0, 0.5));
    INFO ("feedback " << fb.echoFeedbackDb);
    CHECK (fb.echoMs == Catch::Approx (300.0).margin (1.0));
    CHECK (fb.echoFeedbackDb == Catch::Approx (-6.0).margin (2.5));
    // a repeat under a reverb is still found
    const auto both = mono (withTail (withRepeat (dry, 375.0, -10.0), 1.5, -14.0));
    CHECK (both.echoMs == Catch::Approx (375.0).margin (1.0));
    // nothing found: a dry voice, a reverb alone, a voice held dead straight on the notes of a scale (several seeds)
    CHECK (mono (withTail (dry, 1.5, -10.0)).echoMs == 0.0);
    for (unsigned seed : { 1u, 2u, 3u, 4u, 5u })
    {
        INFO ("seed " << seed);
        CHECK (mono (voice (60.0, 1.0, false, seed)).echoMs == 0.0);
        CHECK (mono (voice (60.0, 1.0, true, seed)).echoMs == 0.0);
    }
}

TEST_CASE ("Voice portrait: squeezing the level makes the spread smaller; quieter s makes the sibilance smaller", "[voiceportrait]")
{
    const auto x = voice (40.0); const auto a = mono (x);
    // a plain 4:1 squeeze of everything over -30 dBFS on a 50 ms level
    const auto y = squeezed (x, -30.0);
    const auto b = mono (y);
    INFO ("spread " << a.spreadDb << " -> " << b.spreadDb);
    CHECK (a.spreadDb > 3.0);
    CHECK (b.spreadDb < 0.5 * a.spreadDb);

    const auto c = mono (voice (40.0, 0.5));     // the same take, its "s" 6 dB lower
    INFO ("sibilance " << a.sibilanceDb << " -> " << c.sibilanceDb);
    CHECK (a.sibilanceDb - c.sibilanceDb == Catch::Approx (6.0).margin (1.0));
}

TEST_CASE ("Voice portrait: the side level is the width", "[voiceportrait]")
{
    const auto m = voice (30.0), other = voice (30.0, 1.0, false, 99);
    std::vector<float> L (m.size()), R (m.size());
    const double g = std::pow (10.0, -10.0 / 20.0);
    for (size_t i = 0; i < m.size(); ++i) { L[i] = (float) (m[i] + g * other[i]); R[i] = (float) (m[i] - g * other[i]); }
    const auto p = VoicePortrait::measure (L.data(), R.data(), (int) m.size(), kSr);
    REQUIRE (p.valid);
    // the two takes are as loud as each other over their whole length, but only where the first one sings is counted
    INFO ("width " << p.widthDb);
    CHECK (p.widthDb < -6.0); CHECK (p.widthDb > -16.0);
    // the same signal on both sides is mono
    CHECK (VoicePortrait::measure (m.data(), m.data(), (int) m.size(), kSr).widthDb == -100.0);
    std::vector<float> copy (m);
    CHECK (VoicePortrait::measure (m.data(), copy.data(), (int) m.size(), kSr).widthDb == -100.0);
}
