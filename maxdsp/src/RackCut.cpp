#include "maxdsp/RackCut.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace maxdsp
{
    namespace
    {
       #include "RackCutData.inc"
        constexpr double pi = 3.14159265358979323846;
        using S = std::array<double, 5>;   // b0 b1 b2 a1 a2
        void poles (double w0, double q, double& a1, double& a2)
        {
            const double z = 1.0 / (2.0 * q);
            a1 = -2.0 * std::exp (-z * w0) * (z <= 1.0 ? std::cos (std::sqrt (1.0 - z * z) * w0) : std::cosh (std::sqrt (z * z - 1.0) * w0));
            a2 = std::exp (-2.0 * z * w0);
        }
        S biquad (bool hp, double fc, double q, double fs)
        {
            const double w0 = 2 * pi * fc / fs; double a1, a2; poles (w0, q, a1, a2);
            const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
            const double s2 = std::pow (std::sin (w0 / 2), 2), p0 = 1 - s2, p1 = s2, p2 = 4 * p0 * p1;
            const double R1 = (A0 * p0 + A1 * p1 + A2 * p2) * q * q;
            if (! hp)
            {
                const double B0 = A0, B1 = (R1 - B0 * p0) / p1, b0 = 0.5 * (std::sqrt (B0) + std::sqrt (std::max (B1, 0.0)));
                return { b0, std::sqrt (B0) - b0, 0.0, a1, a2 };
            }
            const double b0 = std::sqrt (std::max (R1, 0.0)) / (4 * p1);
            return { b0, -2 * b0, b0, a1, a2 };
        }
        S onePole (bool hp, double fc, double fs)
        {
            const double w = 2 * pi * fc / fs, ph = std::pow (std::sin (w / 2), 2), x = fs / 2 / fc;
            double hn, r;
            if (! hp) { hn = 1 / std::sqrt (1 + x * x); r = std::sqrt (std::max (ph * (0.5 - hn * hn), 1e-12) / (0.5 * (1 - ph))); }
            else      { hn = x / std::sqrt (1 + x * x); r = std::sqrt (std::max (ph * (hn * hn - 0.5), 1e-12) / (0.5 * (1 - ph))); }
            const double a1 = (r - 1) / (r + 1), s = hp ? 0.0 : 1 + a1, d = hn * (1 - a1);
            return { (s + d) / 2, (s - d) / 2, 0.0, a1, 0.0 };
        }
        S peaking (double f0, double gdb, double q, double fs)   // RBJ
        {
            const double A = std::pow (10.0, gdb / 40.0), w = 2 * pi * f0 / fs, al = std::sin (w) / (2 * q), cw = std::cos (w), a0 = 1 + al / A;
            return { (1 + al * A) / a0, -2 * cw / a0, (1 - al * A) / a0, -2 * cw / a0, (1 - al / A) / a0 };
        }
    }

    const RackCutData* rackcut::find (const std::string& module)
    {
        for (auto& d : rackCuts) if (module == d.module) return &d;
        return nullptr;
    }

    void RackCut::prepare (const RackCutData& d, double sampleRate)
    {
        data = &d; sr = sampleRate; fc = fcNow = d.fcDefault; q = qNow = 0.71; on = onNow = false; order = orderNow = 1;
        fadeLen = std::max (1, (int) (0.02 * sr)); fadeLeft = 0; secs = build (fcNow, qNow, orderNow); old.clear(); reset();
    }

    bool RackCut::setKnob (const std::string& c, double v)
    {
        if (data == nullptr || c.rfind (std::string (data->prefix) + "_", 0) != 0) return false;
        const std::string what = c.substr (std::string (data->prefix).size() + 1);
        if (what == "Frequency") fc = std::clamp (v, 4.0, 40000.0);
        else if (what == "Q") q = std::clamp (v, 0.2, 8.0);
        else if (what == "Slope") order = std::clamp ((int) std::lround (v / 6.0), 1, 6);
        else return false;
        return true;
    }
    bool RackCut::setChoice (const std::string& c, const std::string& w)
    {
        if (data == nullptr || c.rfind (std::string (data->prefix) + "_", 0) != 0) return false;
        const std::string what = c.substr (std::string (data->prefix).size() + 1);
        if (what == "On") on = w == "On";
        else if (what == "Slope") order = std::clamp (std::atoi (w.c_str()) / 6, 1, 6);   // "12dBOct" / "12dB/Oct"
        else return false;
        return true;
    }

    std::vector<RackCut::Sec> RackCut::build (double fcIn, double qIn, int n) const
    {
        std::vector<Sec> v; const bool hp = data->highPass; const double f = std::min (fcIn * data->fcScale, sr * 0.49);
        auto add = [&] (const S& s) { Sec x; x.b0 = s[0]; x.b1 = s[1]; x.b2 = s[2]; x.a1 = s[3]; x.a2 = s[4]; v.push_back (x); };
        if (n % 2) add (onePole (hp, f, sr));
        for (int k = 0; k < n / 2; ++k)
            add (biquad (hp, f, n % 2 == 0 ? 1.0 / (2.0 * std::cos (pi * (2 * k + 1) / (2.0 * n))) : 1.0 / (2.0 * std::cos (pi * (k + 1) / n)), sr));
        // the Q's bump: the measured peaking sections, between them by log Q (0 dB at the default 0.71); always present, so a
        // Q move keeps the same sections (no click)
        const int nq = data->nq; double kk = 1, g = 0, qq = 1;
        if (nq > 1)
        {
            const double lq = std::log (qIn);
            int i = 0; while (i < nq - 2 && lq > std::log (data->q[i + 1])) ++i;
            const double t = std::clamp ((lq - std::log (data->q[i])) / (std::log (data->q[i + 1]) - std::log (data->q[i])), 0.0, 1.0);
            kk = data->pk[i][0] + t * (data->pk[i + 1][0] - data->pk[i][0]); g = data->pk[i][1] + t * (data->pk[i + 1][1] - data->pk[i][1]);
            qq = data->pk[i][2] + t * (data->pk[i + 1][2] - data->pk[i][2]);
        }
        add (peaking (std::min (f * kk, sr * 0.45), g, std::max (qq, 0.05), sr));
        return v;
    }

    void RackCut::rebuild()
    {
        auto v = build (fcNow, qNow, orderNow);
        for (size_t i = 0; i < v.size() && i < secs.size(); ++i) for (int c = 0; c < 2; ++c) { v[i].z1[c] = secs[i].z1[c]; v[i].z2[c] = secs[i].z2[c]; }
        secs.swap (v);
    }

    void RackCut::reset() { for (auto& s : secs) for (int c = 0; c < 2; ++c) s.z1[c] = s.z2[c] = 0; old.clear(); fadeLeft = 0; fcNow = fc; qNow = q; onNow = on; orderNow = order; if (data != nullptr) secs = build (fcNow, qNow, orderNow); }

    double RackCut::run (std::vector<Sec>& v, double y, int ch)
    {
        for (auto& s : v) { const double o = s.b0 * y + s.z1[ch]; s.z1[ch] = s.b1 * y - s.a1 * o + s.z2[ch]; s.z2[ch] = s.b2 * y - s.a2 * o; y = o; }
        return y;
    }

    float RackCut::process (float x, int ch)
    {
        if (data == nullptr) return x;
        if (ch == 0)
        {
            if ((order != orderNow || on != onNow) && fadeLeft == 0)
            {
                // the old sound keeps running (an "off" one as itself) while the new sections start and fade in
                old = onNow ? secs : std::vector<Sec>(); orderNow = order; onNow = on;
                fcNow = fc; qNow = q; secs = build (fcNow, qNow, orderNow); fadeLeft = fadeLen;
            }
            if (++tick >= 32)
            {
                tick = 0; const double a = 1.0 - std::exp (-32.0 / (0.03 * sr));
                const double lf = std::log (fcNow), lq = std::log (qNow), tf = std::log (fc), tq = std::log (q);
                if (std::abs (tf - lf) > 1e-4 || std::abs (tq - lq) > 1e-4)
                { fcNow = std::exp (lf + (tf - lf) * a); qNow = std::exp (lq + (tq - lq) * a); rebuild(); }
            }
        }
        if (ch == 0) { fadeT = fadeLeft > 0 ? 1.0 - (double) fadeLeft / fadeLen : 1.0; if (fadeLeft > 0) --fadeLeft; }
        const double yNew = onNow ? run (secs, x, ch) : (double) x;
        if (fadeT >= 1.0) return (float) yNew;
        const double yOld = old.empty() ? (double) x : run (old, x, ch);
        return (float) (yOld + (yNew - yOld) * fadeT);
    }

    double RackCut::responseDb (double hz) const
    {
        const double w = 2 * pi * hz / sr; double re = 1, im = 0;
        for (auto& s : secs)
        {
            const double nr = s.b0 + s.b1 * std::cos (w) + s.b2 * std::cos (2 * w), ni = -s.b1 * std::sin (w) - s.b2 * std::sin (2 * w);
            const double dr = 1 + s.a1 * std::cos (w) + s.a2 * std::cos (2 * w), di = -s.a1 * std::sin (w) - s.a2 * std::sin (2 * w);
            const double hr = (nr * dr + ni * di) / (dr * dr + di * di), hi = (ni * dr - nr * di) / (dr * dr + di * di);
            const double r2 = re * hr - im * hi, i2 = re * hi + im * hr; re = r2; im = i2;
        }
        return 10 * std::log10 (re * re + im * im + 1e-30);
    }
}
