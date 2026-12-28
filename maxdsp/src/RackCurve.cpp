#include "maxdsp/RackCurve.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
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
        int peakOf (const RackCurveSetting& s)
        {
            int k = 0; for (int i = 1; i < s.firLength; ++i) if (std::abs ((int) s.fir[i]) > std::abs ((int) s.fir[k])) k = i;
            return k;
        }
        static bool padded (const RackCurveSetting& s, double sampleRate, bool whole) { return whole && std::abs (sampleRate - 48000.0) > 1e-6 && peakOf (s) < 16; }
        int firDelay (const RackCurveSetting& s, double sampleRate, bool whole)
        {
            return peakOf (s) >= 16 || padded (s, sampleRate, whole) ? (int) std::lround (32.0 * sampleRate / 48000.0) : 0;
        }
        std::vector<float> firAt (const RackCurveSetting& s, double sampleRate, bool whole)
        {
            auto h = fir (s);
            if (padded (s, sampleRate, whole)) h.insert (h.begin(), 32, 0.0f);
            return FirConvolver::resample48k (h, sampleRate, 32);
        }
        double tableX (int i) { const double t = 2.0 * i / tableSize - 1.0; return 8.0 * t * std::abs (t); }
        float look (const std::vector<float>& table, double x)
        {
            const double t = std::sqrt (std::min (1.0, std::abs (x) / 8.0)), p = (x < 0 ? 1.0 - t : 1.0 + t) * (tableSize / 2);
            const int i = std::min (tableSize - 1, (int) p);
            const double x0 = tableX (i), x1 = tableX (i + 1), w = std::clamp ((x - x0) / (x1 - x0), 0.0, 1.0);   // (even between the points in x)
            return (float) (table[(size_t) i] + w * (table[(size_t) i + 1] - table[(size_t) i]));
        }
    }
    void RackCurveChain::prepare (const RackCurveSetting& s, double sampleRate, int block, bool whole)
    {
        std::memcpy (c, s.curve, sizeof c); table.clear();
        conv.prepare (rackcurve::firAt (s, sampleRate, whole), block);
    }
}
