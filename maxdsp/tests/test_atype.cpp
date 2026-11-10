// Max A-Type (maxdsp/AType.h): what the measurements of the reference fixed (tools/atypefit, docs/atype.md)
#include <catch_amalgamated.hpp>
#include "maxdsp/AType.h"
#include <cmath>
#include <vector>

using maxdsp::AType;

namespace
{
    // a sine through the plug-in: the gain of its last 0.25 s, dB
    double toneGainDb (AType::Knobs k, double hz, double peakDb, double seconds = 1.0)
    {
        AType a; a.prepare (48000.0); a.setKnobs (k); a.reset();
        const int n = (int) (seconds * 48000.0);
        std::vector<float> L ((size_t) n), R ((size_t) n);
        const double amp = std::pow (10.0, peakDb / 20.0);
        for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = (float) (amp * std::sin (2 * 3.141592653589793 * hz * i / 48000.0));
        std::vector<float> inL = L;
        float* ch[2] = { L.data(), R.data() };
        for (int s = 0; s < n; s += 512) { float* c2[2] = { ch[0] + s, ch[1] + s }; a.process (c2, 2, std::min (512, n - s)); }
        double e0 = 0, e1 = 0;
        for (int i = n - 12000; i < n; ++i) { e0 += (double) inL[(size_t) i] * inL[(size_t) i]; e1 += (double) L[(size_t) i] * L[(size_t) i]; }
        return 10.0 * std::log10 (e1 / e0);
    }
}

TEST_CASE ("A-Type: Mix 0 is the input bit for bit (late by the look-ahead, which it reports)")
{
    AType a; a.prepare (48000.0);
    AType::Knobs k; k.mix = 0.0; k.amount = 1.0; a.setKnobs (k);
    const int la = a.latencySamples();
    CHECK (la == (int) std::lround (AType::fitted().lookaheadMs * 48.0));
    std::vector<float> L (4800), R (4800);
    for (size_t i = 0; i < L.size(); ++i) { L[i] = (float) std::sin (0.05 * (double) i) * 0.3f; R[i] = L[i] * 0.5f; }
    const auto L0 = L, R0 = R;
    float* ch[2] = { L.data(), R.data() };
    a.process (ch, 2, (int) L.size());
    bool same = true;
    for (size_t i = 0; i + (size_t) la < L.size(); ++i) same = same && L[i + (size_t) la] == L0[i] && R[i + (size_t) la] == R0[i];
    for (int i = 0; i < la; ++i) same = same && L[(size_t) i] == 0.0f;
    CHECK (same);
}

TEST_CASE ("A-Type: every band at -Inf is silence; the output is only the bands")
{
    AType::Knobs k; k.bandGainDb = { -1000, -1000, -1000, -1000 };
    CHECK (toneGainDb (k, 1000.0, -30.0) < -200.0);
}

TEST_CASE ("A-Type: the measured static gains at 1 kHz (default: Excite, Amount 29 %)")
{
    // the reference, 1 kHz, steady (Plugin Lab levels.wav): +4.96 dB at -48 .. -27 dBFS, +2.09 at -18, -3.26 at -12,
    // -20.02 at 0 dBFS; Amount 0: -0.15 dB up to -12 dBFS
    AType::Knobs k;
    CHECK (toneGainDb (k, 1000.0, -40.0) == Catch::Approx (4.96).margin (1.0));
    CHECK (toneGainDb (k, 1000.0, -18.0) == Catch::Approx (2.09).margin (1.5));
    CHECK (toneGainDb (k, 1000.0, -12.0) == Catch::Approx (-3.26).margin (1.5));
    k.amount = 0.0;
    CHECK (toneGainDb (k, 1000.0, -30.0) == Catch::Approx (-0.15).margin (0.7));
}

TEST_CASE ("A-Type: Headroom moves the detector only (12 dBu = 12 dB)")
{
    AType::Knobs a, b; b.headroomDbu = 28.0;
    CHECK (toneGainDb (b, 1000.0, -24.0) == Catch::Approx (toneGainDb (a, 1000.0, -12.0)).margin (0.3));
    CHECK (toneGainDb (b, 1000.0, -60.0) == Catch::Approx (toneGainDb (a, 1000.0, -60.0)).margin (0.3));
}

TEST_CASE ("A-Type: a band's Gain scales its part after the dynamics")
{
    // at 1 kHz the Lo-Mid band carries the tone: -Inf takes most of it away (the reference: -13 dB at -48 dBFS)
    AType::Knobs k;
    const double g0 = toneGainDb (k, 1000.0, -48.0);
    k.bandGainDb[1] = -1000;
    const double g1 = toneGainDb (k, 1000.0, -48.0);
    CHECK (g0 - g1 > 10.0);
}
