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

TEST_CASE ("Max Glow: quiet detail comes up, loud parts stay", "[enhancer]")
{
    Enhancer::Settings st; st.autoGain = false; st.liftDb = 10.0; st.depthDb = -40.0;
    const double quiet1k = changeDb (1000, -60, st), loud1k = changeDb (1000, -6, st);
    const double quiet200 = changeDb (200, -60, st), quiet12k = changeDb (12000, -60, st), loud12k = changeDb (12000, -10, st);
    INFO ("1 kHz -60: " << quiet1k << "  -6: " << loud1k << "  200 Hz -60: " << quiet200 << "  12 kHz -60: " << quiet12k << "  -10: " << loud12k);
    CHECK (quiet1k > 6.0);  CHECK (quiet1k < 11.0);
    CHECK (quiet200 > 6.0); CHECK (quiet200 < 11.0);
    CHECK (quiet12k > quiet1k); CHECK (quiet12k < 16.5);          // the Air band lifts more
    CHECK (std::abs (loud1k) < 0.8);
    CHECK (std::abs (loud12k) < 1.2);
    // a band turned off gives nothing there
    st.band = { 1.0, 0.0, 1.0, 1.0 };
    CHECK (std::abs (changeDb (1000, -60, st)) < 1.0);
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
