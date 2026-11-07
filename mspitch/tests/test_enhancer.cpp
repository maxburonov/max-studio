// Max Glow (enhancer): steady tones through the core in 512-sample blocks; the level change measured after it settles.
#include <catch_amalgamated.hpp>
#include "mspitch/dsp/Enhancer.h"
#include <cmath>
#include <vector>

using mspitch::Enhancer;

namespace
{
    constexpr double sr = 48000.0, pi = 3.14159265358979323846;

    // the change (dB) a tone gets: rms out / rms in over the last second of 3 s
    double changeDb (double hz, double levelDb, Enhancer::Settings st, std::vector<float>* outL = nullptr)
    {
        Enhancer e; e.prepare (sr); e.set (st);
        const size_t n = (size_t) (3 * sr);
        const double a = std::pow (10.0, levelDb / 20.0) * std::sqrt (2.0);
        std::vector<float> l (n), r (n), in (n);
        for (size_t i = 0; i < n; ++i) in[i] = l[i] = r[i] = (float) (a * std::sin (2 * pi * hz * (double) i / sr));
        for (size_t i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; e.process (ch, 2, (int) std::min<size_t> (512, n - i)); }
        double pi_ = 0, po = 0;
        for (size_t i = n - (size_t) sr; i < n; ++i) { pi_ += (double) in[i] * in[i]; po += (double) l[i] * l[i]; }
        if (outL != nullptr) *outL = l;
        for (size_t i = 0; i < n; ++i) if (l[i] != r[i]) return 999.0;     // both channels the same
        return 10.0 * std::log10 (po / pi_);
    }
}

TEST_CASE ("Max Glow: the default follows the reference's measured level curve", "[enhancer]")
{
    // Gem Dopamine, Plugin Lab 2026-11-05 (default model, fully wet): 1 kHz, 0.4 s steps of 3 dB, peak -48 .. 0 dBFS,
    // the change in the middle half of each step
    const double ref[] = { 7.8, 7.75, 7.68, 7.56, 7.38, 7.13, 6.73, 6.17, 5.51, 4.68, 3.72, 2.71, 1.75, 0.93, 0.24, -0.34, -0.78 };
    const size_t seg = (size_t) (0.4 * sr), n = seg * 17;
    std::vector<float> l (n), r (n), in (n);
    for (size_t i = 0; i < n; ++i)
        in[i] = l[i] = r[i] = (float) (std::pow (10.0, (-48.0 + 3.0 * (double) (i / seg)) / 20.0) * std::sin (2 * pi * 1000.0 * (double) i / sr));
    Enhancer e; e.prepare (sr); e.set (Enhancer::referenceDefault());
    for (size_t i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; e.process (ch, 2, (int) std::min<size_t> (512, n - i)); }
    double sq = 0;
    for (size_t k = 0; k < 17; ++k)
    {
        double a = 0, b = 0;
        for (size_t i = k * seg + seg / 4; i < (k + 1) * seg - seg / 4; ++i) { a += (double) l[i] * l[i]; b += (double) in[i] * in[i]; }
        const double d = 10.0 * std::log10 (a / b);
        INFO ("step " << k << ": " << d << " dB (reference " << ref[k] << ")");
        CHECK (std::abs (d - ref[k]) < 1.0);
        sq += (d - ref[k]) * (d - ref[k]);
    }
    CHECK (std::sqrt (sq / 17) < 0.6);
    // a band turned off gives nothing there
    auto st = Enhancer::referenceDefault(); st.band = { 0.0, 0.0, 0.0, 0.0 }; st.outputDb = 0.0; st.softLiftDb = 0.0;
    CHECK (std::abs (changeDb (1000, -60, st)) < 0.05);
}

TEST_CASE ("Max Glow: no lift = the input; sliding; auto gain", "[enhancer]")
{
    Enhancer::Settings st; st.autoGain = false; st.liftDb = 0.0;
    CHECK (std::abs (changeDb (1000, -30, st)) < 1e-6);
    st.liftDb = 10.0; st.character = Enhancer::Character::sliding;
    const double q = changeDb (8000, -60, st), l = changeDb (8000, -6, st), mid = changeDb (700, -60, st);
    INFO ("sliding 8 kHz -60: " << q << "  -6: " << l << "  700 Hz -60: " << mid);
    CHECK (q > 5.0); CHECK (std::abs (l) < 1.0); CHECK (mid < q);
    st.character = Enhancer::Character::bands; st.autoGain = true;
    const double ag = changeDb (1000, -60, st);
    INFO ("auto gain: " << ag);
    CHECK (std::abs (ag) < 0.5);
}
