// Max Comp's measured characters: each one's static curve against its reference's Plugin Lab level steps
// (1 kHz, 0.4 s steps of 3 dB, peak -48 .. 0 dBFS, the change in the middle half of each step).
#include "maxdsp/Enhancer.h"
#include <limits>
#include <catch_amalgamated.hpp>
#include "maxdsp/CompModel.h"
#include <cmath>
#include <string>
#include <vector>

using maxdsp::CompModel;

namespace
{
    std::vector<double> steps (CompModel::Params p)
    {
        const double sr = 48000.0, pi = 3.14159265358979323846;
        const size_t seg = (size_t) (0.4 * sr), n = seg * 17;
        std::vector<float> l (n), r (n), in (n);
        for (size_t i = 0; i < n; ++i)
        {
            const double a = std::pow (10.0, (-48.0 + 3.0 * (double) (i / seg)) / 20.0);
            in[i] = l[i] = r[i] = (float) (a * std::sin (2 * pi * 1000.0 * (double) i / sr));
        }
        CompModel m; m.prepare (sr); m.set (p);
        for (size_t i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; m.process (ch, 2, (int) std::min<size_t> (512, n - i)); }
        std::vector<double> out;
        for (size_t k = 0; k < 17; ++k)
        {
            double a = 0, b = 0;
            for (size_t i = k * seg + seg / 4; i < (k + 1) * seg - seg / 4; ++i) { a += (double) l[i] * l[i]; b += (double) in[i] * in[i]; }
            out.push_back (10.0 * std::log10 (a / b));
        }
        return out;
    }
    void check (CompModel::Reference r, std::vector<double> ref, double tol)
    {
        auto got = steps (CompModel::reference (r));
        for (size_t k = 0; k < 17; ++k) { INFO ("step " << k << ": " << got[k] << " (reference " << ref[k] << ")"); CHECK (std::abs (got[k] - ref[k]) < tol); }
    }
}

TEST_CASE ("Max Comp characters follow their references' level curves", "[compmodel]")
{
    check (CompModel::Reference::fet,  { -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.3, -2.7, -4.2, -6.3, -8.6, -11.1, -13.6 }, 0.7);
    check (CompModel::Reference::opto, { 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 5.0, 4.9, 4.0, 2.2, -0.1, -2.5, -4.9 }, 0.5);
    check (CompModel::Reference::bus,  { 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.4, 2.0, 1.0, -0.3, -1.7, -3.3 }, 0.5);
}

// NaN robustness (tester finding 2026-11-08): one bad input sample must not leave the model silent or broken
TEST_CASE ("CompModel and Enhancer recover from a NaN sample", "[compmodel][nan]")
{
    std::vector<float> L (4096, 0.3f), R (4096, 0.3f);
    float* ch[2] { L.data(), R.data() };
    maxdsp::CompModel cm; cm.prepare (48000);
    L[100] = std::numeric_limits<float>::quiet_NaN();
    cm.process (ch, 2, 4096);
    std::fill (L.begin(), L.end(), 0.3f); std::fill (R.begin(), R.end(), 0.3f);
    cm.process (ch, 2, 4096);
    for (float v : L) REQUIRE (std::isfinite (v));
    CHECK (std::abs (L[4000]) > 0.01f);

    maxdsp::Enhancer en; en.prepare (48000);
    std::fill (L.begin(), L.end(), 0.3f); R[7] = std::numeric_limits<float>::infinity();
    en.process (ch, 2, 4096);
    std::fill (L.begin(), L.end(), 0.3f); std::fill (R.begin(), R.end(), 0.3f);
    en.process (ch, 2, 4096);
    for (float v : R) REQUIRE (std::isfinite (v));
    CHECK (std::abs (R[4000]) > 0.01f);
}

// reset() clears the filters too: silence in after a loud low tone -> silence out
TEST_CASE ("CompModel reset clears the filter memory", "[compmodel]")
{
    maxdsp::CompModel cm; cm.prepare (48000);
    maxdsp::CompModel::Params p; p.scHz = 80; p.lowShelfDb = 6; p.highShelfDb = 3; cm.set (p);
    std::vector<float> L (4800), R (4800);
    for (int i = 0; i < 4800; ++i) L[(size_t) i] = R[(size_t) i] = (float) (0.9 * std::sin (2 * 3.14159265358979 * 60.0 * i / 48000.0));
    float* ch[2] { L.data(), R.data() };
    cm.process (ch, 2, 4800);
    cm.reset();
    std::fill (L.begin(), L.end(), 0.0f); std::fill (R.begin(), R.end(), 0.0f);
    cm.process (ch, 2, 4800);
    float pk = 0; for (float v : L) pk = std::max (pk, std::abs (v));
    CHECK (pk < 1.0e-6f);
}

#include "maxdsp/ATypePresets.h"
TEST_CASE ("A-Type presets: 105 read from the reference's panel, the Default as the plug-in's own default")
{
    const auto& ps = maxdsp::atypePresets();
    CHECK (ps.size() == 105);
    for (auto& p : ps) { CHECK (p.mode >= 0); CHECK (p.mode <= 4); CHECK (p.amountPct >= 0); CHECK (p.amountPct <= 100); CHECK (p.xoverLoHz < p.xoverMidHz); CHECK (p.xoverMidHz < p.xoverHiHz); }
    const maxdsp::ATypePreset* d = nullptr;
    for (auto& p : ps) if (std::string (p.name) == "Default") d = &p;
    REQUIRE (d != nullptr);
    CHECK (d->mode == 0); CHECK (d->amountPct == Catch::Approx (29.0).margin (1.5)); CHECK (d->mixPct == Catch::Approx (100.0).margin (1.0));
    CHECK (d->xoverLoHz == Catch::Approx (80).margin (3)); CHECK (d->xoverMidHz == Catch::Approx (3000).margin (90)); CHECK (d->xoverHiHz == Catch::Approx (9400).margin (300));
    CHECK (d->headroomDbu == 16); CHECK (d->scLink == 1); CHECK (d->autoCal == 1); CHECK (d->compress == 0);
}

TEST_CASE ("CompModel long memory: off by default; when on, a steady tone is turned down more and more over seconds", "[compmodel][memory]")
{
    const double sr = 48000.0, pi = 3.14159265358979323846;
    auto run = [&] (double memAmount, double& early, double& late)
    {
        CompModel::Params p; p.thresholdDb = 0; p.memAmount = memAmount; p.memThresholdDb = -30; p.memAttackMs = 2000; p.memMaxDb = 6;
        CompModel m; m.prepare (sr); m.set (p); m.reset();
        const int n = (int) (6 * sr); std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.1 * std::sin (2 * pi * 500 * i / sr));
        for (int i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; m.process (ch, 2, std::min (512, n - i)); }
        auto rmsDb = [&] (int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) l[(size_t) i] * l[(size_t) i]; return 10 * std::log10 (s / (b - a)); };
        early = rmsDb ((int) (0.1 * sr), (int) (0.4 * sr)); late = rmsDb ((int) (5.5 * sr), n);
    };
    double e0, l0, e1, l1;
    run (0.0, e0, l0); CHECK (l0 - e0 == Catch::Approx (0.0).margin (0.05));
    run (0.3, e1, l1); CHECK (l1 < e1 - 1.0);
}

// (2026-12-26, app6-7) the input and output gain glide when asked to; a gain that stands still is the same sound either way
TEST_CASE ("CompModel: a gain that moves makes no steps")
{
    using namespace maxdsp;
    const double sr = 48000; const int n = 48128;
    auto render = [&] (bool glide, bool moves)
    {
        std::vector<float> x ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (0.1 * std::sin (2 * 3.14159265358979 * 150 * i / sr));
        CompModel m; CompModel::Params p; p.thresholdDb = 0; p.outputDb = 3; m.setGlide (glide); m.prepare (sr); m.set (p);
        for (int i = 0; i < n; i += 512) { if (moves) { p.outputDb = 6.0 * i / n; m.set (p); } float* c[1] = { x.data() + i }; m.process (c, 1, 512); }
        return x;
    };
    auto step = [] (const std::vector<float>& x) { double m = 0; for (size_t i = 24002; i < x.size(); ++i) m = std::max (m, std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2])); return m; };
    CHECK (render (true, false) == render (false, false));
    const double hard = step (render (false, true)), soft = step (render (true, true));
    INFO (hard << " -> " << soft);
    CHECK (soft < 0.5 * hard);
}
