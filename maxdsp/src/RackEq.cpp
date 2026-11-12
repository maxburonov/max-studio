#include "maxdsp/RackEq.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

namespace maxdsp
{
    namespace
    {
#include "RackEqData.inc"
    }
    namespace rackeq
    {
        int numModules() { return (int) (sizeof (rackEqModules) / sizeof (rackEqModules[0])); }
        const RackEqModuleData& module (int i) { return rackEqModules[i]; }
        const RackEqModuleData* find (const char* name)
        {
            for (auto& m : rackEqModules) if (std::strcmp (m.name, name) == 0) return &m;
            return nullptr;
        }
        const double* testHz() { return rackEqTestHz; }
    }

    bool RackEqBand::set (const RackEqModuleData& m, const char* prefix, double value, double sampleRate)
    {
        pts.clear();
        const std::string pre = std::string (prefix) + "_-_";
        for (int i = 0; i < m.numBands; ++i)
        {
            const std::string s = m.bands[i].setting;
            if (s.rfind (pre, 0) != 0) continue;
            Pt p; p.value = std::atof (s.c_str() + pre.size());
            p.chain.set (std::vector<Sos> (m.bands[i].sos, m.bands[i].sos + m.bands[i].numSos), 1.0, sampleRate);
            pts.push_back (std::move (p));
        }
        std::sort (pts.begin(), pts.end(), [] (const Pt& a, const Pt& b) { return a.value < b.value; });
        if (pts.empty()) return false;
        setValue (value); reset(); return true;
    }
    void RackEqBand::setValue (double v)
    {
        if (pts.empty()) return;
        if (v <= pts.front().value) { lo = hi = 0; w = 0; return; }
        if (v >= pts.back().value) { lo = hi = (int) pts.size() - 1; w = 0; return; }
        hi = 1; while (pts[(size_t) hi].value < v) ++hi;
        lo = hi - 1; w = (v - pts[(size_t) lo].value) / (pts[(size_t) hi].value - pts[(size_t) lo].value);
    }
    void RackEqBand::reset() { for (auto& p : pts) p.chain.reset(); }
    void RackEqBand::setShape (double fScale, double qScale) { for (auto& p : pts) p.chain.reshape (fScale, qScale); }
    float RackEqBand::process (float x, int ch)
    {
        if (pts.empty()) return x;
        // every chain keeps running so a knob move never starts a filter from silence
        float out = 0.0f;
        for (int i = 0; i < (int) pts.size(); ++i)
        {
            const float y = pts[(size_t) i].chain.process (x, ch);
            if (i == lo) out += (float) ((1.0 - w) * y);
            if (i == hi && hi != lo) out += (float) (w * y);
        }
        return out;
    }
    double RackEqBand::magnitudeDb (double hz) const
    {
        if (pts.empty()) return 0.0;
        if (lo == hi) return pts[(size_t) lo].chain.magnitudeDb (hz);
        // the blend of the two complex responses (what process() does)
        double r0, i0, r1, i1; pts[(size_t) lo].chain.response (hz, r0, i0); pts[(size_t) hi].chain.response (hz, r1, i1);
        const double r = (1 - w) * r0 + w * r1, im = (1 - w) * i0 + w * i1;
        return 10.0 * std::log10 (r * r + im * im + 1e-300);
    }
}
