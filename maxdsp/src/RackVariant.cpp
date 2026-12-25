#include "maxdsp/RackVariant.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace
    {
       #include "RackVariantData.inc"
        constexpr double pi = 3.14159265358979323846;
    }

    std::vector<const RackVariantData*> rackvariant::of (const std::string& module)
    {
        std::vector<const RackVariantData*> v;
        for (auto& d : rackVariants) if (module == d.module) v.push_back (&d);
        return v;
    }

    void RackVariants::prepare (const std::string& module, double sampleRate)
    {
        all = rackvariant::of (module); sr = sampleRate; words.clear(); amounts.clear(); off.clear();
        for (auto* d : all) if (std::find_if (amounts.begin(), amounts.end(), [&] (auto& a) { return a.first == d->amount; }) == amounts.end()) amounts.push_back ({ d->amount, d->measuredAmount });
        rebuild(); secs.reserve (maxSections); next.reserve (maxSections); secs = next; dirty = false;
    }

    bool RackVariants::setChoice (const std::string& c, const std::string& w)
    {
        bool mine = false; for (auto* d : all) if (c == d->control) mine = true;
        if (! mine) return false;
        auto it = std::find_if (words.begin(), words.end(), [&] (auto& p) { return p.first == c; });
        if (it == words.end()) words.push_back ({ c, w }); else it->second = w;
        rebuild(); return true;
    }
    bool RackVariants::setKnob (const std::string& c, double v)
    {
        auto it = std::find_if (amounts.begin(), amounts.end(), [&] (auto& p) { return p.first == c; });
        if (it == amounts.end()) return false;
        it->second = v; rebuild(); return false;   // the amount still drives the module's own band too
    }
    void RackVariants::setSectionOff (const std::string& sec, bool o)
    {
        off.erase (std::remove (off.begin(), off.end(), sec), off.end()); if (o) off.push_back (sec);
        rebuild();
    }

    void RackVariants::rebuild()
    {
        std::vector<Biq> v;
        for (auto* d : all)
        {
            auto w = std::find_if (words.begin(), words.end(), [&] (auto& p) { return p.first == d->control; });
            if (w == words.end() || w->second != d->word) continue;
            bool isOff = false; for (auto& s : off) if (std::string (d->control).rfind (s, 0) == 0) isOff = true;
            if (isOff) continue;
            auto a = std::find_if (amounts.begin(), amounts.end(), [&] (auto& p) { return p.first == d->amount; });
            const double scale = d->measuredAmount != 0 && a != amounts.end() ? a->second / d->measuredAmount : 1.0;
            for (int k = 0; k < d->n; ++k)
            {
                const auto& s = d->s[k]; const double A = std::pow (10.0, s.gain * scale / 40.0), w0 = 2 * pi * std::min (s.f0, sr * 0.45) / sr;
                const double cw = std::cos (w0), al = std::sin (w0) / (2 * s.q); double b0, b1, b2, a0, a1, a2;
                if (s.kind == 'p') { b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A; }
                else if (s.kind == 'l')
                { const double r = 2 * std::sqrt (A) * al;
                  b0 = A * ((A + 1) - (A - 1) * cw + r); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - r);
                  a0 = (A + 1) + (A - 1) * cw + r; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - r; }
                else
                { const double r = 2 * std::sqrt (A) * al;
                  b0 = A * ((A + 1) + (A - 1) * cw + r); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - r);
                  a0 = (A + 1) - (A - 1) * cw + r; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - r; }
                Biq q; q.b0 = b0 / a0; q.b1 = b1 / a0; q.b2 = b2 / a0; q.a1 = a1 / a0; q.a2 = a2 / a0; v.push_back (q);
            }
        }
        next = v; dirty = true;
    }

    void RackVariants::reset() { for (auto& s : secs) for (int c = 0; c < 2; ++c) s.z1[c] = s.z2[c] = 0; }

    float RackVariants::process (float x, int ch)
    {
        if (dirty && ch == 0)
        {
            for (size_t i = 0; i < next.size() && i < secs.size(); ++i) for (int c = 0; c < 2; ++c) { next[i].z1[c] = secs[i].z1[c]; next[i].z2[c] = secs[i].z2[c]; }
            secs.swap (next); dirty = false;
        }
        double y = x;
        for (auto& s : secs) { const double o = s.b0 * y + s.z1[ch]; s.z1[ch] = s.b1 * y - s.a1 * o + s.z2[ch]; s.z2[ch] = s.b2 * y - s.a2 * o; y = o; }
        return (float) y;
    }

    double RackVariants::responseDb (double hz) const
    {
        const double w = 2 * pi * hz / sr; double mag = 1;
        for (auto& s : secs)
        {
            const double nr = s.b0 + s.b1 * std::cos (w) + s.b2 * std::cos (2 * w), ni = -s.b1 * std::sin (w) - s.b2 * std::sin (2 * w);
            const double dr = 1 + s.a1 * std::cos (w) + s.a2 * std::cos (2 * w), di = -s.a1 * std::sin (w) - s.a2 * std::sin (2 * w);
            mag *= std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
        }
        return 20 * std::log10 (mag + 1e-30);
    }
}
