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
        const double* fittedDefault (const RackDynModule& m)
        {
            // U73b: no default fit was saved; six of its settings are the default itself, measured and fitted alike
            if (std::strcmp (m.name, "U73b") == 0) for (int i = 0; i < m.numSettings; ++i) if (std::strcmp (m.settings[i].setting, "HPF_-_Off") == 0) return m.settings[i].p;
            return m.def;
        }
        Moved moved (const RackDynModule& m, const std::vector<Knob>& knobs, const std::vector<std::string>& words)
        {
            // two parameters are "off" at 0 and not "very little", so a knob between a setting with and one without them must not
            // go through the numbers near 0: the detector's rms time (its share is faded, the time stays) and the gate's
            // side-chain low-pass (off = above the hearing)
            constexpr double lpOff = 22000.0; constexpr int rms = 9, lp = 10;
            const int n = m.numParams; const double* def = fittedDefault (m);
            auto at = [&] (const double* p, int k) { return m.isGate && k == lp && p[k] <= 0 ? lpOff : p[k]; };
            auto isRms = [&] (const double* p) { return ! m.isGate && p[rms] > 0 ? 1.0 : 0.0; };
            Moved r; for (int k = 0; k < n; ++k) r.v.push_back (at (def, k));
            r.rmsShare = isRms (def);
            auto add = [&] (const double* a, const double* b, double w)
            {
                for (int k = 0; k < n; ++k)
                {
                    double x = at (a, k), y = at (b, k);
                    if (! m.isGate && k == rms) { if (x <= 0) x = y; else if (y <= 0) y = x; }
                    r.v[(size_t) k] += (1 - w) * x + w * y - at (def, k);
                }
                r.rmsShare += (1 - w) * isRms (a) + w * isRms (b) - isRms (def);
            };
            for (auto& c : knobs)
            {
                if (c.value == c.def) continue;
                const std::string pre = c.name + "_-_";
                std::vector<std::pair<double, const double*>> pts { { c.def, def } };
                for (int i = 0; i < m.numSettings; ++i)
                {
                    const auto& s = m.settings[i];
                    if (std::strncmp (s.setting, pre.c_str(), pre.size()) != 0 || s.numParams < n) continue;
                    // (a repeat "8_(2)" is the same setting measured again)
                    if (std::none_of (pts.begin(), pts.end(), [&] (auto& p) { return std::abs (p.first - s.value) < 1.0e-6; })) pts.push_back ({ s.value, s.p });
                }
                std::sort (pts.begin(), pts.end(), [] (auto& a, auto& b) { return a.first < b.first; });
                size_t hi = 0; while (hi + 1 < pts.size() && pts[hi].first < c.value) ++hi;
                const size_t lo = hi > 0 && c.value < pts[hi].first ? hi - 1 : hi;
                add (pts[lo].second, pts[hi].second, hi > lo ? (c.value - pts[lo].first) / (pts[hi].first - pts[lo].first) : 0.0);
            }
            for (auto& w : words)
                for (int i = 0; i < m.numSettings; ++i)
                    if (w == m.settings[i].setting && m.settings[i].numParams >= n) { add (m.settings[i].p, m.settings[i].p, 0.0); break; }
            r.rmsShare = std::clamp (r.rmsShare, 0.0, 1.0);
            if (! m.isGate) r.v[rms] = r.rmsShare > 0 ? std::max (0.02, r.v[rms]) : 0.0;
            else if (r.v[lp] >= lpOff - 1000.0) r.v[lp] = 0.0;
            return r;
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
