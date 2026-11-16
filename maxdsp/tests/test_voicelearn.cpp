#include "catch_amalgamated.hpp"
#include "maxdsp/VoiceLearn.h"
#include <cmath>
#include <vector>

using namespace maxdsp;

namespace
{
    double gainAt (VoiceEq& e, double hz, double sr = 48000.0)
    {
        e.reset();
        const int n = (int) sr;
        std::vector<float> x ((size_t) n);
        for (int i = 0; i < n; ++i) x[(size_t) i] = (float) std::sin (2.0 * 3.14159265358979 * hz * i / sr);
        float* ch[1] = { x.data() };
        e.process (ch, 1, n);
        double a = 0, b = 0;
        for (int i = n / 2; i < n; ++i) { const double s = std::sin (2.0 * 3.14159265358979 * hz * i / sr); a += x[(size_t) i] * (double) x[(size_t) i]; b += s * s; }
        return 10.0 * std::log10 (a / b);
    }
}

TEST_CASE ("VoiceEq: 8th-order low cut at 0.95 x the value, the bell at its frequency", "[voicelearn]")
{
    VoiceEq e; e.prepare (48000.0); e.set (136.0, 6842.0);
    CHECK (gainAt (e, 0.9515 * 136.0) == Catch::Approx (-6.02).margin (0.1));    // two Butterworths: -6 dB at the corner
    CHECK (gainAt (e, 60.0) < -50.0);
    CHECK (std::abs (gainAt (e, 1000.0)) < 0.05);
    CHECK (gainAt (e, 6842.0) == Catch::Approx (-2.8).margin (0.05));
    CHECK (std::abs (gainAt (e, 15000.0)) < 0.2);
}

TEST_CASE ("voicelearn: loudness and the learnt values", "[voicelearn]")
{
    const double sr = 48000.0;
    std::vector<float> x ((size_t) (10 * sr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (0.1 * std::sin (2.0 * 3.14159265358979 * 1000.0 * (double) i / sr));
    // BS.1770: a 1 kHz sine at -20 dBFS peak reads -23.0 LUFS (mono)
    CHECK (voicelearn::loudnessFirst (x.data(), (int) x.size(), sr) == Catch::Approx (-23.0).margin (0.1));
    std::vector<float> quiet (x.size(), 0.0f);
    CHECK (voicelearn::loudnessFirst (quiet.data(), (int) quiet.size(), sr) == -100.0);
    CHECK (voicelearn::inputGainDb (-18.1) == Catch::Approx (-3.1));
    CHECK (voicelearn::inputGainDb (-100.0) == 0.0);
    CHECK (voicelearn::lowCutHz (174.0) == Catch::Approx (136.6).margin (0.1));
    CHECK (voicelearn::lowCutHz (300.0) == 140.0);
}
