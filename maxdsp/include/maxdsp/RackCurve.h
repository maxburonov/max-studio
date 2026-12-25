#pragma once
// Max Virtual Mix Rack (299): the saturation modules fitted as a static curve + a measured FIR per setting
// (tools/vmrfit/curvefit.py -> gen_rack_curve.py -> src/RackCurveData.inc): Hollywood, London, New York, VCC Channel,
// VCC MixBuss. The curve is the same family as Max Tape's (a2, a3, a5, T, n, asym).
#include "maxdsp/FirConvolver.h"
#include <cstdint>
#include <utility>

namespace maxdsp
{
    struct RackCurveSetting { const char* setting; double curve[6]; double firScale; const int16_t* fir; int firLength; float test[32]; };
    struct RackCurveModule { const char* name; const RackCurveSetting* settings; int numSettings; };
    namespace rackcurve
    {
        int numModules();
        const RackCurveModule& module (int i);
        const RackCurveModule* find (const char* name);
        const RackCurveSetting* setting (const RackCurveModule& m, const char* name);
        double curve (const double* c, double u);
        // the setting's FIR as floats at 48 kHz
        std::vector<float> fir (const RackCurveSetting& s);
        // the FIR at another rate. (2026-12-26, plugins-3) whole: a FIR whose peak is at its start gets 32 zeros in front
        // first, else half of the interpolation's sinc is cut off (2.5 .. 4 dB too quiet); firDelay = what that adds
        std::vector<float> firAt (const RackCurveSetting& s, double sampleRate, bool whole);
        int peakOf (const RackCurveSetting& s);
        int firDelay (const RackCurveSetting& s, double sampleRate, bool whole);
        // a curve as a table (4097 points over +-8, closer together near zero)
        constexpr int tableSize = 4096;
        double tableX (int i);
        float look (const std::vector<float>& table, double x);
    }

    // one setting running: curve then FIR (latency = the convolver's block)
    class RackCurveChain
    {
    public:
        void prepare (const RackCurveSetting& s, double sampleRate, int block = 128, bool whole = true);
        // several controls together: a curve as a table and a FIR at the host rate
        void prepare (std::vector<float> curveTable, const std::vector<float>& kernel, int block = 128) { table = std::move (curveTable); conv.prepare (kernel, block); }
        void reset() { conv.reset(); }
        float process (float x, int ch) { return conv.process (table.empty() ? (float) rackcurve::curve (c, x) : rackcurve::look (table, x), ch); }
        int latency() const { return conv.latency(); }
    private:
        double c[6] {}; std::vector<float> table; FirConvolver conv;
    };
}
