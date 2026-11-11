#include "maxdsp/GateModel.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <vector>

using maxdsp::GateModel;
namespace
{
    constexpr double pi = 3.14159265358979323846;
    double gainAt (GateModel::Params p, double ampDb)
    {
        GateModel g; g.prepare (48000); g.set (p); g.reset();
        const int n = 48000; std::vector<float> l (n), r (n); const double a = std::pow (10.0, ampDb / 20.0);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (a * std::sin (2 * pi * 1000 * i / 48000.0));
        for (int i = 0; i < n; i += 512) { float* ch[2] = { l.data() + i, r.data() + i }; g.process (ch, 2, std::min (512, n - i)); }
        double s = 0; for (int i = n / 2; i < n; ++i) s += (double) l[(size_t) i] * l[(size_t) i];
        return 10 * std::log10 (s / (n / 2) / (a * a / 2));
    }
}

TEST_CASE ("GateModel static curve: ratio below the threshold, capped at the range (as measured on Gate Classic)")
{
    GateModel::Params p;   // -36 dB, 4:1, range 20
    p.kneeDb = 0;
    CHECK (GateModel::staticGr (p, -30) == Catch::Approx (0.0));
    CHECK (GateModel::staticGr (p, -39) == Catch::Approx (9.0));
    CHECK (GateModel::staticGr (p, -60) == Catch::Approx (20.0));
    p.rangeDb = 100; CHECK (GateModel::staticGr (p, -48) == Catch::Approx (36.0));
}

TEST_CASE ("GateModel passes a loud tone unchanged and lowers a quiet one by the range")
{
    GateModel::Params p;
    CHECK (gainAt (p, -12) == Catch::Approx (0.0).margin (0.05));
    CHECK (gainAt (p, -60) == Catch::Approx (-20.0).margin (0.3));
}

TEST_CASE ("GateModel silence in, silence out; bad samples do not stick")
{
    GateModel g; g.prepare (48000); g.set ({}); g.reset();
    std::vector<float> l (1024, 0.0f), r (1024, 0.0f); l[10] = NAN;
    float* ch[2] = { l.data(), r.data() }; g.process (ch, 2, 1024);
    for (float v : l) CHECK (v == 0.0f);
}
