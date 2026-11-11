#include "maxdsp/RackCurve.h"
#include <cmath>
#include <cstring>

namespace maxdsp
{
    namespace
    {
#include "RackCurveData.inc"
    }
    namespace rackcurve
    {
        int numModules() { return (int) (sizeof (rackCurveModules) / sizeof (rackCurveModules[0])); }
        const RackCurveModule& module (int i) { return rackCurveModules[i]; }
        const RackCurveModule* find (const char* name)
        {
            for (auto& m : rackCurveModules) if (std::strcmp (m.name, name) == 0) return &m;
            return nullptr;
        }
        const RackCurveSetting* setting (const RackCurveModule& m, const char* name)
        {
            for (int i = 0; i < m.numSettings; ++i) if (std::strcmp (m.settings[i].setting, name) == 0) return &m.settings[i];
            return nullptr;
        }
        double curve (const double* c, double u)
        {
            const double v = u + c[0] * u * u + c[1] * u * u * u + c[2] * u * u * u * u * u;
            const double lim = v >= 0 ? c[3] : c[3] * (1.0 + c[5]);
            return v / std::pow (1.0 + std::pow (std::abs (v / lim), c[4]), 1.0 / c[4]);
        }
        std::vector<float> fir (const RackCurveSetting& s)
        {
            std::vector<float> h ((size_t) s.firLength);
            for (int i = 0; i < s.firLength; ++i) h[(size_t) i] = (float) (s.fir[i] * s.firScale);
            return h;
        }
    }
    void RackCurveChain::prepare (const RackCurveSetting& s, double sampleRate, int block)
    {
        std::memcpy (c, s.curve, sizeof c);
        conv.prepare (FirConvolver::resample48k (rackcurve::fir (s), sampleRate, 32), block);
    }
}
