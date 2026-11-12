#include "maxdsp/RackFilters.h"
#include <algorithm>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; }

    Sos Sos::atRate (double fsFrom, double fsTo) const
    {
        if (fsFrom == fsTo || fsFrom <= 0 || fsTo <= 0) return *this;
        // inverse bilinear at fsFrom: z^-1 = (k - s) / (k + s), k = 2 fsFrom  ->  analog  A s^2 + B s + C
        const double k = 2.0 * fsFrom, kk = k * k;
        auto toS = [&] (double c0, double c1, double c2, double& A, double& B, double& C)
        { A = c0 - c1 + c2; B = 2.0 * k * (c0 - c2); C = kk * (c0 + c1 + c2); };
        double nA, nB, nC, dA, dB, dC;
        toS (b0, b1, b2, nA, nB, nC); toS (1.0, a1, a2, dA, dB, dC);
        // bilinear at fsTo: s = q (1 - z^-1) / (1 + z^-1), q = 2 fsTo
        const double q = 2.0 * fsTo, qq = q * q;
        auto toZ = [&] (double A, double B, double C, double& c0, double& c1, double& c2)
        { c0 = A * qq + B * q + C; c1 = 2.0 * (C - A * qq); c2 = A * qq - B * q + C; };
        double n0, n1, n2, d0, d1, d2;
        toZ (nA, nB, nC, n0, n1, n2); toZ (dA, dB, dC, d0, d1, d2);
        Sos o; o.b0 = n0 / d0; o.b1 = n1 / d0; o.b2 = n2 / d0; o.a1 = d1 / d0; o.a2 = d2 / d0;
        return o;
    }

    Sos Sos::warped (double fsFrom, double fsTo, double fScale, double qScale) const
    {
        if (fScale == 1.0 && qScale == 1.0) return atRate (fsFrom, fsTo);
        const double k = 2.0 * fsFrom, kk = k * k;
        auto toS = [&] (double c0, double c1, double c2, double& A, double& B, double& C)
        { A = c0 - c1 + c2; B = 2.0 * k * (c0 - c2); C = kk * (c0 + c1 + c2); };
        double nA, nB, nC, dA, dB, dC;
        toS (b0, b1, b2, nA, nB, nC); toS (1.0, a1, a2, dA, dB, dC);
        // s -> s / r (times r^2): A s^2 + B r s + C r^2 ; then the s^1 terms / q
        const double r = fScale, iq = 1.0 / std::max (1e-6, qScale);
        nB *= r * iq; nC *= r * r; dB *= r * iq; dC *= r * r;
        const double q = 2.0 * fsTo, qq = q * q;
        auto toZ = [&] (double A, double B, double C, double& c0, double& c1, double& c2)
        { c0 = A * qq + B * q + C; c1 = 2.0 * (C - A * qq); c2 = A * qq - B * q + C; };
        double n0, n1, n2, d0, d1, d2;
        toZ (nA, nB, nC, n0, n1, n2); toZ (dA, dB, dC, d0, d1, d2);
        Sos o; o.b0 = n0 / d0; o.b1 = n1 / d0; o.b2 = n2 / d0; o.a1 = d1 / d0; o.a2 = d2 / d0;
        return o;
    }

    void Sos::response (double hz, double fs, double& re, double& im) const
    {
        const double w = 2 * pi * hz / fs, c1 = std::cos (w), s1 = std::sin (w), c2 = std::cos (2 * w), s2 = std::sin (2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2), dd = dr * dr + di * di;
        re = (nr * dr + ni * di) / dd; im = (ni * dr - nr * di) / dd;
    }

    namespace
    {
        inline double runSos (const Sos& f, std::array<double, 4>& z, int ch, double x)
        {
            double& z1 = z[(size_t) (ch * 2)]; double& z2 = z[(size_t) (ch * 2 + 1)];
            const double y = f.b0 * x + z1; z1 = f.b1 * x - f.a1 * y + z2; z2 = f.b2 * x - f.a2 * y;
            return y;
        }
    }

    void SosChain::set (const std::vector<Sos>& sections48k, double gain, double sampleRate)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0; g = gain; s.clear(); orig = sections48k;
        for (auto& x : sections48k) s.push_back (x.atRate (48000.0, fs));
        z.assign (s.size(), {});
    }
    void SosChain::reshape (double fScale, double qScale)
    {
        for (size_t i = 0; i < s.size() && i < orig.size(); ++i) s[i] = orig[i].warped (48000.0, fs, fScale, qScale);
    }
    void SosChain::reset() { for (auto& a : z) a.fill (0.0); }
    float SosChain::process (float x, int ch)
    {
        double y = x * g;
        for (size_t i = 0; i < s.size(); ++i) y = runSos (s[i], z[i], ch & 1, y);
        return (float) y;
    }
    void SosChain::response (double hz, double& r, double& i) const
    {
        r = g; i = 0;
        for (auto& f : s) { double a, b; f.response (hz, fs, a, b); const double nr = r * a - i * b; i = r * b + i * a; r = nr; }
    }
    double SosChain::magnitudeDb (double hz) const
    {
        double r, i; response (hz, r, i);
        return 10.0 * std::log10 (r * r + i * i + 1e-300);
    }

    void ParallelBank::set (double gain0, const std::vector<Sos>& sections48k, double sampleRate)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0; g0 = gain0; s.clear();
        for (auto& x : sections48k) s.push_back (x.atRate (48000.0, fs));
        z.assign (s.size(), {});
    }
    void ParallelBank::reset() { for (auto& a : z) a.fill (0.0); }
    float ParallelBank::process (float x, int ch)
    {
        double y = g0 * x;
        for (size_t i = 0; i < s.size(); ++i) y += runSos (s[i], z[i], ch & 1, x);
        return (float) y;
    }
    double ParallelBank::magnitudeDb (double hz) const
    {
        double r = g0, i = 0;
        for (auto& f : s) { double a, b; f.response (hz, fs, a, b); r += a; i += b; }
        return 10.0 * std::log10 (r * r + i * i + 1e-300);
    }
}
