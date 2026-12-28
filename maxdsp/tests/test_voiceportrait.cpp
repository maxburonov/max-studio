// Max Match (376): VoicePortrait - each number is checked on a made "vocal" with a known property (a tail of a known
// decay, a repeat of a known time and level, a known squeeze of the level, quieter "s", a known side level).
// Made signals only: no real vocal and no separated stem was measured here.
#include "maxdsp/VoicePortrait.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using namespace maxdsp;

namespace
{
    const double kSr = 48000.0, kPi = 3.14159265358979323846;
    struct Rng { unsigned s; double next() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; } };

    // syllables of a harmonic tone (its pitch slides a little, as a sung note does), random level, with an "s" of noise
    // above 6 kHz before every third one, pauses of 0.35 - 0.9 s. sGain: the level of the "s". onScale: the pitches are
    // the notes of one scale, held dead straight (the hardest case for the repeat finder: a hard-tuned vocal)
    std::vector<float> voice (double seconds, double sGain = 1.0, bool onScale = false, unsigned seed = 7)
    {
        const int n = (int) (seconds * kSr); std::vector<float> x ((size_t) n, 0.0f); Rng r { seed };
        static const int scale[] = { 0, 2, 4, 5, 7, 9, 11, 12 };
        int pos = (int) (0.2 * kSr), count = 0; double hpZ = 0, hpX = 0;
        while (pos < n)
        {
            if (count % 3 == 0)
            {
                const int len = (int) (0.07 * kSr);
                for (int i = 0; i < len && pos + i < n; ++i)
                {
                    const double w = r.next() - 0.5, y = 0.6 * (hpZ + w - hpX); hpX = w; hpZ = y;      // high-passed noise
                    const double env = std::sin (kPi * i / len);
                    x[(size_t) (pos + i)] += (float) (0.5 * sGain * env * (y - 0.0));
                }
                pos += (int) (0.07 * kSr);
            }
            const double semis = onScale ? scale[(int) (r.next() * 8) % 8] : r.next() * 12.0, f0 = 150.0 * std::pow (2.0, semis / 12.0);
            const double slide = onScale ? 0.0 : (r.next() - 0.5) * 0.06, gain = 0.25 * std::pow (10.0, (r.next() * 14.0 - 7.0) / 20.0);
            const int len = (int) ((0.18 + 0.4 * r.next()) * kSr), atk = (int) (0.02 * kSr), rel = (int) (0.012 * kSr);
            double ph = r.next() * 2 * kPi;
            for (int i = 0; i < len && pos + i < n; ++i)
            {
                const double f = f0 * (1.0 + slide * i / len); ph += 2 * kPi * f / kSr;
                double v = 0; for (int h = 1; h <= 14; ++h) v += std::sin (h * ph) / std::pow ((double) h, 1.2);
                const double env = i < atk ? (double) i / atk : (i > len - rel ? (double) (len - i) / rel : 1.0);
                x[(size_t) (pos + i)] += (float) (gain * env * v);
            }
            pos += len + (int) ((0.35 + 0.55 * r.next()) * kSr); ++count;
        }
        return x;
    }

    // a tail of a known decay: 8 feedback combs whose feedback gives the asked RT60, sent at wetDb
    std::vector<float> withTail (const std::vector<float>& x, double rt60, double wetDb)
    {
        static const double ms[] = { 29.7, 33.1, 37.9, 41.3, 43.7, 47.9, 53.3, 59.1 };
        std::vector<float> y (x); const double wet = std::pow (10.0, wetDb / 20.0) / std::sqrt (8.0);
        for (double m : ms)
        {
            const int d = (int) (m * 0.001 * kSr); const double g = std::pow (10.0, -3.0 * (m * 0.001) / rt60);
            std::vector<double> line ((size_t) d, 0.0); int p = 0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double out = line[(size_t) p]; line[(size_t) p] = x[i] + g * out; p = (p + 1) % d;
                y[i] += (float) (wet * out * std::sqrt (1.0 - g * g));      // (the eight combs together at about the dry signal's power)
            }
        }
        return y;
    }

    std::vector<float> withRepeat (const std::vector<float>& x, double ms, double db, double feedback = 0.0)
    {
        const int d = (int) std::lround (ms * 0.001 * kSr); const double g = std::pow (10.0, db / 20.0);
        std::vector<double> line (x.size(), 0.0); std::vector<float> y (x);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double in = i >= (size_t) d ? line[i - (size_t) d] : 0.0;      // what went into the line d samples ago
            line[i] = x[i] + feedback * in; y[i] = (float) (x[i] + g * in);
        }
        return y;
    }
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
    std::vector<float> y (x); const int win = 2400; double acc = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        acc += (double) x[i] * x[i]; if (i >= (size_t) win) acc -= (double) x[i - (size_t) win] * x[i - (size_t) win];
        const double lev = 10 * std::log10 (std::max (acc, 0.0) / win + 1e-12), over = std::max (0.0, lev + 30.0);
        y[i] = (float) (x[i] * std::pow (10.0, -0.75 * over / 20.0));
    }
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
