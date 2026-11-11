#pragma once
// Max Virtual Mix Rack (299): the saturation modules fitted as a static curve + a measured FIR per setting
// (tools/vmrfit/curvefit.py -> gen_rack_curve.py -> src/RackCurveData.inc): Hollywood, London, New York, VCC Channel,
// VCC MixBuss. The curve is the same family as Max Tape's (a2, a3, a5, T, n, asym).
#include "maxdsp/FirConvolver.h"
#include <cstdint>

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
    }

    // one setting running: curve then FIR (latency = the convolver's block)
    class RackCurveChain
    {
    public:
        void prepare (const RackCurveSetting& s, double sampleRate, int block = 128);
        void reset() { conv.reset(); }
        float process (float x, int ch) { return conv.process ((float) rackcurve::curve (c, x), ch); }
        int latency() const { return conv.latency(); }
    private:
        double c[6] {}; FirConvolver conv;
    };
}
