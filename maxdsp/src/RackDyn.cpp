#include "maxdsp/RackDyn.h"
#include <algorithm>
#include <cstring>

namespace maxdsp
{
    namespace
    {
#include "RackDynData.inc"
    }
    namespace rackdyn
    {
        int numModules() { return (int) (sizeof (rackDynModules) / sizeof (rackDynModules[0])); }
        const RackDynModule& module (int i) { return rackDynModules[i]; }
        const RackDynModule* find (const char* name)
        {
            for (auto& m : rackDynModules) if (std::strcmp (m.name, name) == 0) return &m;
            return nullptr;
        }
        std::vector<double> params (const RackDynModule& m, const std::vector<std::pair<std::string, double>>& knobs)
        {
            const int n = m.numParams;
            std::vector<double> v (m.def, m.def + n);
            for (auto& [ctl, val] : knobs)
            {
                // this control's measured settings, by value ("Attack_-_1.00", "Attack_-_1_(2)": repeats are the same value)
                const std::string pre = ctl + "_-_";
                std::vector<const RackDynSetting*> pts;
                for (int i = 0; i < m.numSettings; ++i)
                    if (std::strncmp (m.settings[i].setting, pre.c_str(), pre.size()) == 0 && m.settings[i].numParams >= n) pts.push_back (&m.settings[i]);
                if (pts.empty()) continue;
                std::stable_sort (pts.begin(), pts.end(), [] (auto* a, auto* b) { return a->value < b->value; });
                const RackDynSetting* lo = pts.front(); const RackDynSetting* hi = pts.front(); double w = 0;
                if (val >= pts.back()->value) lo = hi = pts.back();
                else if (val > pts.front()->value)
                    for (size_t i = 1; i < pts.size(); ++i)
                        if (pts[i]->value >= val) { lo = pts[i - 1]; hi = pts[i]; w = hi->value > lo->value ? (val - lo->value) / (hi->value - lo->value) : 0; break; }
                for (int k = 0; k < n; ++k) v[(size_t) k] += (1 - w) * lo->p[k] + w * hi->p[k] - m.def[k];
            }
            return v;
        }
        CompModel::Params compParams (const std::vector<double>& v)
        {
            CompModel::Params p; auto at = [&] (size_t i, double d) { return i < v.size() ? v[i] : d; };
            p.inputDb = at (0, 0); p.thresholdDb = at (1, -20); p.ratio = std::max (1.0, at (2, 4)); p.kneeDb = std::max (0.0, at (3, 6));
            p.attackMs = std::max (0.02, at (4, 5)); p.releaseMs = std::max (1.0, at (5, 150)); p.slowAttackMs = std::max (0.0, at (6, 0)); p.slowReleaseMs = std::max (0.0, at (7, 0));
            p.programRelease = std::clamp (at (8, 0), 0.0, 1.0); p.rmsMs = std::max (0.0, at (9, 0)); p.scHz = std::max (0.0, at (10, 0));
            p.h2 = at (11, 0); p.h3 = at (12, 0); p.colourGrDb = std::max (0.5, at (13, 10)); p.lowShelfDb = at (14, 0); p.highShelfDb = at (15, 0); p.makeupDb = at (16, 0);
            if (v.size() >= 22) { p.memAmount = std::max (0.0, v[17]); p.memThresholdDb = v[18]; p.memAttackMs = v[19]; p.memReleaseMs = v[20]; p.memMaxDb = v[21]; }
            if (v.size() >= 24) { p.inSat = std::max (0.0, v[22]); p.inSatAsym = v[23]; }
            return p;
        }
        GateModel::Params gateParams (const std::vector<double>& v)
        {
            GateModel::Params p; auto at = [&] (size_t i, double d) { return i < v.size() ? v[i] : d; };
            p.thresholdDb = at (0, -36); p.ratio = std::max (1.0, at (1, 4)); p.rangeDb = std::max (0.0, at (2, 20)); p.kneeDb = std::max (0.0, at (3, 2));
            p.attackMs = std::max (0.005, at (4, 1)); p.holdMs = std::max (0.0, at (5, 0)); p.releaseMs = std::max (0.05, at (6, 500)); p.releaseLin = std::clamp (at (7, 0.5), 0.0, 1.0);
            p.detFallMs = std::max (0.01, at (8, 10)); p.scHpHz = std::max (0.0, at (9, 0)); p.scLpHz = std::max (0.0, at (10, 0)); p.gainDb = at (11, 0);
            if (v.size() >= 17) { p.scOrder = v[12] >= 3 ? 4 : 2; p.transWeight = std::clamp (v[13], 0.0, 1.0); p.transOffsetDb = v[14]; p.transFastMs = v[15]; p.transSlowMs = v[16]; }
            return p;
        }
    }
}
