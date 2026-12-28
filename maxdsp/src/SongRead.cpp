#include "maxdsp/SongRead.h"
#include "pocketfft_hdronly.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <numeric>
#include <set>
#include <thread>

namespace maxdsp::song
{
namespace
{
using V = std::vector<float>; using D = std::vector<double>;
constexpr double pi = 3.14159265358979323846;
constexpr int FS = 44100, SR = 22050, HOP = 256, BPO = 36, NB = BPO * 7 + 24, NP = 80;      // salience: MIDI 24 .. 103
const double LO = 32.70319566257483;                                                        // C1

template <class T> double pct (std::vector<T> v, double p)
{
    if (v.empty()) return 0;
    std::sort (v.begin(), v.end());
    const double k = p / 100.0 * (double) (v.size() - 1); const size_t i = (size_t) k;
    return i + 1 < v.size() ? (double) v[i] + (k - (double) i) * ((double) v[i + 1] - (double) v[i]) : (double) v[i];
}
template <class T> double med (std::vector<T> v) { return pct (std::move (v), 50); }
int mod (int a, int b) { return ((a % b) + b) % b; }

//---- filters: 4th order Butterworth, forward and backward
struct Bq { double b0, b1, b2, a1, a2; };
Bq biquad (bool high, double f, double q, double fs)
{
    const double w = 2 * pi * std::min (f, fs * 0.49) / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
    if (high) return { (1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0 };
    return { (1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - al) / a0 };
}
void run (V& x, const Bq& q)
{
    double z1 = 0, z2 = 0;
    for (auto& v : x) { const double in = v, o = q.b0 * in + z1; z1 = q.b1 * in - q.a1 * o + z2; z2 = q.b2 * in - q.a2 * o; v = (float) o; }
}
V band (V x, double lo, double hi, double fs)
{
    for (int dir = 0; dir < 2; ++dir)
    {
        for (double q : { 0.54119610, 1.3065630 }) { if (lo > 0) run (x, biquad (true, lo, q, fs)); if (hi > 0) run (x, biquad (false, hi, q, fs)); }
        std::reverse (x.begin(), x.end());
    }
    return x;
}
V half (const V& x)          // 44100 -> 22050
{
    auto y = band (x, 0, 9800, FS); V o (y.size() / 2);
    for (size_t i = 0; i < o.size(); ++i) o[i] = y[i * 2];
    return o;
}

//---- spectra
void rfft (const double* in, std::complex<double>* out, size_t n)
{
    pocketfft::r2c (pocketfft::shape_t { n }, pocketfft::stride_t { sizeof (double) }, pocketfft::stride_t { sizeof (std::complex<double>) }, 0, pocketfft::FORWARD, in, out, 1.0);
}
struct Cqt { int frames = 0; V a; float at (int f, int b) const { return a[(size_t) f * NB + (size_t) b]; } };
struct Kernel { int from; std::vector<std::complex<double>> c; };
const std::vector<Kernel>& kernels()
{
    static const std::vector<Kernel> K = []
    {
        constexpr size_t N = 32768; std::vector<Kernel> k; const double Q = 0.7 / (std::pow (2.0, 1.0 / BPO) - 1);
        std::vector<std::complex<double>> t (N), F (N);
        for (int b = 0; b < NB; ++b)
        {
            const double f = LO * std::pow (2.0, b / (double) BPO), L = Q * SR / f; const int n = (int) L; double sum = 0;
            std::fill (t.begin(), t.end(), 0.0);
            for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * pi * (i + 0.5) / n); sum += w; const int at = (int) N / 2 - n / 2 + i; t[(size_t) at] = std::polar (w, 2 * pi * f * (i - n / 2) / SR); }
            for (auto& v : t) v /= sum;
            pocketfft::c2c (pocketfft::shape_t { N }, pocketfft::stride_t { sizeof (t[0]) }, pocketfft::stride_t { sizeof (t[0]) }, { 0 }, pocketfft::FORWARD, t.data(), F.data(), 1.0);
            double mx = 0; for (size_t i = 0; i <= N / 2; ++i) mx = std::max (mx, std::abs (F[i]));
            size_t a = 0, z = N / 2; while (a < z && std::abs (F[a]) < mx * 0.006) ++a; while (z > a && std::abs (F[z]) < mx * 0.006) --z;
            Kernel q; q.from = (int) a; for (size_t i = a; i <= z; ++i) q.c.push_back (std::conj (F[i]) * std::sqrt (L) / (double) N);
            k.push_back (std::move (q));
        }
        return k;
    }();
    return K;
}
Cqt cqt (const V& x)
{
    constexpr size_t N = 32768; const auto& K = kernels(); Cqt r; r.frames = (int) x.size() / HOP + 1; r.a.assign ((size_t) r.frames * NB, 0.0f);
    D in (N); std::vector<std::complex<double>> X (N / 2 + 1);
    for (int f = 0; f < r.frames; ++f)
    {
        const long c = (long) f * HOP - (long) N / 2; double e = 0;
        for (size_t i = 0; i < N; ++i) { const long p = c + (long) i; in[i] = p >= 0 && p < (long) x.size() ? x[(size_t) p] : 0.0f; e += in[i] * in[i]; }
        if (e < 1e-9) continue;
        rfft (in.data(), X.data(), N);
        for (int b = 0; b < NB; ++b)
        {
            std::complex<double> s = 0; const auto& k = K[(size_t) b]; const auto* p = X.data() + k.from;
            for (size_t i = 0; i < k.c.size(); ++i) s += p[i] * k.c[i];
            r.a[(size_t) f * NB + (size_t) b] = (float) std::abs (s);
        }
    }
    return r;
}
// 12 pitch classes of the frames [a, z), from MIDI note "low" up over "oct" octaves
std::array<double, 12> chroma (const Cqt& c, int a, int z, int low, int oct = 7)
{
    std::array<double, 12> o {}; a = std::max (0, a); z = std::min (std::max (z, a + 1), c.frames);
    for (int f = a; f < z; ++f) for (int m = low; m < std::min (104, low + 12 * oct); ++m) for (int d = -1; d <= 1; ++d) { const int b = (m - 24) * 3 + d; if (b >= 0 && b < NB) o[(size_t) (m % 12)] += c.at (f, b); }
    for (auto& v : o) v /= std::max (1, z - a);
    return o;
}

// onset strength: rise of the log mel spectrum, frame by frame (late by half a window like the usual ones, so peaks sit on the attack)
V onsets (const V& x, int hop, int nfft)
{
    constexpr int M = 128; const int nb = nfft / 2 + 1; auto mel = [] (double f) { return f < 1000 ? f * 3 / 200 : 15 + std::log (f / 1000) / (std::log (6.4) / 27); };
    auto hz = [] (double m) { return m < 15 ? m * 200 / 3 : 1000 * std::exp ((m - 15) * std::log (6.4) / 27); };
    std::vector<std::vector<std::pair<int, float>>> fb (M); const double top = mel (SR / 2.0);
    for (int i = 0; i < M; ++i)
    {
        const double a = hz (top * i / (M + 1)), b = hz (top * (i + 1) / (M + 1)), c = hz (top * (i + 2) / (M + 1));
        for (int k = 0; k < nb; ++k) { const double f = k * (double) SR / nfft, w = std::max (0.0, std::min ((f - a) / (b - a), (c - f) / (c - b))); if (w > 0) fb[(size_t) i].push_back ({ k, (float) (w * 2 / (c - a)) }); }
    }
    const int n = (int) x.size() / hop + 1; std::vector<float> L ((size_t) n * M); D in ((size_t) nfft); std::vector<std::complex<double>> X ((size_t) nb); float mx = -200;
    for (int f = 0; f < n; ++f)
    {
        const long c = (long) f * hop - nfft / 2;
        for (int i = 0; i < nfft; ++i) { const long p = c + i; in[(size_t) i] = (p >= 0 && p < (long) x.size() ? x[(size_t) p] : 0.0f) * (0.5 - 0.5 * std::cos (2 * pi * i / nfft)); }
        rfft (in.data(), X.data(), (size_t) nfft);
        for (int i = 0; i < M; ++i) { double s = 0; for (auto& [k, w] : fb[(size_t) i]) s += w * std::norm (X[(size_t) k]); const float v = 10 * std::log10 (std::max (1e-10, s)); L[(size_t) f * M + (size_t) i] = v; mx = std::max (mx, v); }
    }
    for (auto& v : L) v = std::max (v, mx - 80);
    V o ((size_t) n, 0.0f); const int late = nfft / (2 * hop);
    for (int f = 1; f + late < n; ++f) { float s = 0; for (int i = 0; i < M; ++i) s += std::max (0.0f, L[(size_t) f * M + (size_t) i] - L[(size_t) (f - 1) * M + (size_t) i]); o[(size_t) (f + late)] = s / M; }
    return o;
}

//---- the overtone combs and the least squares (coordinate descent, x >= 0)
struct Combs { V d, g; };          // d: [atom][bin], g: atom x atom
const Combs& combs()
{
    static const Combs C = []
    {
        constexpr int A = NP * 3; Combs c; c.d.assign ((size_t) A * NB, 0.0f); int at = 0;
        for (double dec : { 0.55, 0.8, 0.3 })
            for (int i = 0; i < NP; ++i, ++at)
            {
                float* p = c.d.data() + (size_t) at * NB;
                for (int h = 1; h <= 10; ++h) { const double b = i * 3 + BPO * std::log2 ((double) h); for (int e = -1; e <= 1; ++e) { const int k = (int) std::lround (b) + e; if (k >= 0 && k < NB) p[k] += (float) (std::pow (dec, h - 1) * std::exp (-0.5 * std::pow ((b - k) / 0.8, 2))); } }
                double s = 0; for (int k = 0; k < NB; ++k) s += p[k] * p[k]; s = std::sqrt (s); for (int k = 0; k < NB; ++k) p[k] /= (float) s;
            }
        c.g.assign ((size_t) A * A, 0.0f);
        for (int a = 0; a < A; ++a) for (int b = a; b < A; ++b) { float s = 0; for (int k = 0; k < NB; ++k) s += c.d[(size_t) a * NB + (size_t) k] * c.d[(size_t) b * NB + (size_t) k]; c.g[(size_t) a * A + (size_t) b] = c.g[(size_t) b * A + (size_t) a] = s; }
        return c;
    }();
    return C;
}
void nnls (const float* v, float* out)
{
    constexpr int A = NP * 3; const auto& C = combs(); std::array<float, A> x {}, r;          // r = D'v - G x
    float mx = 0;
    for (int a = 0; a < A; ++a) { float s = 0; for (int k = 0; k < NB; ++k) s += C.d[(size_t) a * NB + (size_t) k] * v[k]; r[(size_t) a] = s; mx = std::max (mx, s); }
    for (int it = 0; it < 400; ++it)
    {
        float big = 0;
        for (int a = 0; a < A; ++a)
        {
            const float nx = std::max (0.0f, x[(size_t) a] + r[(size_t) a]), d = nx - x[(size_t) a];
            if (std::abs (d) < mx * 1e-5f) continue;
            x[(size_t) a] = nx; big = std::max (big, std::abs (d)); const float* g = C.g.data() + (size_t) a * A;
            for (int b = 0; b < A; ++b) r[(size_t) b] -= d * g[b];
        }
        if (big < mx * 1.5e-3f) break;
    }
    for (int i = 0; i < NP; ++i) out[i] = x[(size_t) i] + x[(size_t) (i + NP)] + x[(size_t) (i + 2 * NP)];
}

//==============================================================================
struct Hit { double t, db; };
struct Work
{
    const std::vector<Stem>& st; Song& s; std::vector<V> x22; std::vector<Cqt> C; std::map<std::string, std::vector<Hit>> H; double dur = 0, sp = 0.5; V drum;
    std::vector<std::vector<float>> sal;           // per part: [slot][NP]
    std::vector<V> lvOf; std::vector<std::vector<char>> onOf;      // per stem: its level and whether it sounds, per bar
    // (2026-12-26, c8-4) the bass: all bass stems together (an 808 and a bass), read as one line
    std::vector<int> bassStems {}; V bass44 {}, bass22 {}; Cqt bassC {};
    void joinBass()
    {
        for (size_t i = 0; i < st.size(); ++i) if (st[i].kind == Kind::bass) { bassStems.push_back ((int) i); const auto& x = st[i].x; if (bass44.size() < x.size()) bass44.resize (x.size(), 0.0f); for (size_t k = 0; k < x.size(); ++k) bass44[k] += x[k]; }
        if (bassStems.empty()) return;
        bass22 = mix (bassStems); bassC = bassStems.size() == 1 ? C[(size_t) bassStems[0]] : cqt (bass22);
    }
    int find (Kind k) const { for (size_t i = 0; i < st.size(); ++i) if (st[i].kind == k) return (int) i; return -1; }
    double T (double b) const { return s.off + b * sp; }
    int fr (double t) const { return (int) (t * SR / HOP); }

    std::vector<Hit> hits (double lo, double hi) const
    {
        const auto x = band (drum, lo, hi, FS); const int h = (int) (FS * 0.002), m = (int) x.size() / h; D e ((size_t) m), L ((size_t) m);
        for (int i = 0; i < m; ++i) { double q = 0; for (int k = 0; k < h; ++k) q += (double) x[(size_t) (i * h + k)] * x[(size_t) (i * h + k)]; e[(size_t) i] = std::sqrt (q / h); }
        for (int i = 0; i < m; ++i) { double q = 0; for (int k = -2; k < 2; ++k) if (i + k >= 0 && i + k < m) q += e[(size_t) (i + k)]; L[(size_t) i] = 20 * std::log10 (q / 4 + 1e-6); }
        std::vector<Hit> o; const int n = m - 6; int i = 0; auto d = [&] (int k) { return L[(size_t) (k + 6)] - L[(size_t) k]; };
        while (i < n - 1)
        {
            if (d (i) > 6)
            {
                bool top = true; for (int k = std::max (0, i - 20); k <= std::min (n - 1, i + 20) && top; ++k) top = d (k) <= d (i);
                if (top) { double pk = -200; for (int k = i; k < std::min (m, i + 20); ++k) pk = std::max (pk, L[(size_t) k]); if (pk > -50) { o.push_back ({ (i + 3) * h / (double) FS, pk }); i += 20; continue; } }
            }
            ++i;
        }
        return o;
    }

    bool grid (double hint)
    {
        for (auto& [n, lo, hi] : std::vector<std::tuple<const char*, double, double>> { { "kick", 35, 110 }, { "snare", 180, 420 }, { "clap", 1200, 4000 }, { "hat", 8000, 0 } }) H[n] = hits (lo, hi);
        D t, w; auto top = [] (const std::vector<Hit>& h) { D v; for (auto& x : h) v.push_back (x.db); return pct (v, 90); };
        for (auto* k : { "kick", "clap", "hat" }) { const double q = top (H[k]); for (auto& h : H[k]) { t.push_back (h.t); w.push_back (std::pow (10.0, (h.db - q) / 30)); } }
        const double W = std::accumulate (w.begin(), w.end(), 0.0); if (t.size() < 16 || W <= 0) return false;
        auto turn = [&] (double per, double a = -1, double z = 1e9, double o = 0) { std::complex<double> c = 0; for (size_t i = 0; i < t.size(); ++i) if (t[i] >= a && t[i] < z) c += std::polar (w[i], 2 * pi * (t[i] - o) / per); return c; };
        auto lk = [&] (double per) { return std::abs (turn (per)) / W; };
        struct Q { double b, s16, s4; }; std::vector<Q> r;
        auto fine = [&] (double b) { double best = b, v = -1; for (double f = b - 0.05; f < b + 0.05; f += 0.001) if (const double q = lk (15 / f); q > v) { v = q; best = f; } return Q { best, v, lk (60 / best) }; };
        {
            std::vector<std::pair<double, double>> S; for (double b = 62; b < 184; b += 0.04) S.push_back ({ lk (15 / b) + 0.5 * lk (60 / b), b });
            std::sort (S.rbegin(), S.rend());
            for (auto& [v, b] : S) { bool far = true; for (auto& q : r) far = far && std::abs (q.b - b) > 1.5; if (far) r.push_back (fine (b)); if (r.size() == 5) break; }
        }
        Q pick = r[0];
        if (hint > 0) { Q q { hint, -1, 0 }; for (double b = hint - 1; b <= hint + 1; b += 0.02) if (const double v = lk (15 / b); v > q.s16) q = { b, v, 0 }; pick = fine (q.b); }
        if (hint <= 0 || pick.s16 < r[0].s16 - 0.25)          // (a project tempo that does not fit the stems at all is not believed)
        {
            double v = -1; for (auto& q : r) if (const double k = q.s16 + 0.5 * q.s4 + (q.b >= 80 && q.b <= 130 ? 0.15 : 0); k > v) { v = k; pick = q; }
            if (pick.b > 150) for (auto& q : r) if (std::abs (q.b * 2 - pick.b) < 0.4 && q.s16 > 0.8) { pick = q; break; }
        }
        for (auto& q : r) s.tempos.push_back ({ q.b, q.s16 });
        s.bpm = std::abs (pick.b - std::round (pick.b * 2) / 2) < 0.03 ? std::round (pick.b * 2) / 2 : pick.b; sp = 60 / s.bpm; s.gridFit = lk (sp / 4);
        const double ph = std::arg (turn (sp / 4)) / (2 * pi) * (sp / 4);
        Cqt all; for (size_t i = 0; i < st.size(); ++i) if (st[i].kind == Kind::bass || st[i].kind == Kind::harmony) { if (all.frames == 0) all = C[i]; else for (size_t k = 0; k < std::min (all.a.size(), C[i].a.size()); ++k) all.a[k] += C[i].a[k]; }
        double best = -1e9; const double qk = top (H["kick"]), qc = top (H["clap"]);
        for (int q = 0; q < 16; ++q)
        {
            double o = std::fmod (ph + q * sp / 4 + 8 * sp, 4 * sp); double a = 0, z = 0;
            for (auto& h : H["kick"]) { const double v = std::pow (10.0, (h.db - qk) / 20); const int b = mod ((int) std::lround ((h.t - o) / (sp / 4)), 16); z += v; if (b == 0) a += v; if (b == 8) a += v * 0.5; }
            for (auto& h : H["clap"]) { const double v = std::pow (10.0, (h.db - qc) / 20); const int b = mod ((int) std::lround ((h.t - o) / (sp / 4)), 16); z += v; if (b == 4 || b == 12) a += v; }
            const int nb = (int) ((dur - o) / (4 * sp)); std::vector<std::array<double, 12>> M;
            for (int i = 0; i < nb && all.frames > 0; ++i) { auto m = chroma (all, fr (o + i * 4 * sp), fr (o + (i + 1) * 4 * sp), 24); double e = 1e-9; for (auto v : m) e += v * v; for (auto& v : m) v /= std::sqrt (e); M.push_back (m); }
            double cc = 0; if (! M.empty()) for (int p = 0; p < 12; ++p) { double me = 0, sq = 0; for (auto& m : M) { me += m[(size_t) p]; sq += m[(size_t) p] * m[(size_t) p]; } me /= (double) M.size(); cc += std::sqrt (std::max (0.0, sq / (double) M.size() - me * me)) / 12; }
            if (const double v = a / (z + 1e-9) + 3 * cc; v > best) { best = v; s.off = o; }
        }
        s.bars = (int) ((dur - s.off) / (4 * sp));
        for (double a = 0; a < dur - 20; a += 30) { int c = 0; for (auto v : t) c += v >= a && v < a + 30; if (c > 30) s.driftMs.push_back (std::arg (turn (sp / 4, a, a + 30, s.off)) / (2 * pi) * sp / 4 * 1000); }
        return s.bars >= 4;
    }

    void levels()
    {
        for (auto& m : st)
        {
            V lv; std::vector<char> o;
            for (int b = 0; b < s.bars; ++b) { const long a = std::max (0L, (long) (T (b * 4) * FS)), z = std::min ((long) m.x.size(), (long) (T (b * 4 + 4) * FS)); double q = 0; for (long i = a; i < z; ++i) q += (double) m.x[(size_t) i] * m.x[(size_t) i]; lv.push_back ((float) (20 * std::log10 (std::sqrt (q / (double) std::max (1L, z - a) + 1e-12) + 1e-6))); }
            const double th = std::max (-50.0, pct (lv, 90) - 22); for (auto v : lv) o.push_back (v > th);
            onOf.push_back (o); lvOf.push_back (lv);        // (2026-12-26, dsp-34) by the stem's number: two stems may have one name
            auto& L = s.level[m.name]; auto& O = s.on[m.name];
            if (L.empty()) { L = lv; O = o; } else for (size_t b = 0; b < lv.size(); ++b) { L[b] = std::max (L[b], lv[b]); O[b] |= o[b]; }
        }
    }
    std::vector<std::vector<int>> groups() const
    {
        std::vector<std::pair<double, int>> n;
        for (size_t i = 0; i < st.size(); ++i) if (st[i].kind == Kind::harmony) { const auto& o = onOf[i]; if (std::count (o.begin(), o.end(), 1) < 4) continue; double q = 0; for (auto v : x22[i]) q += v * v; n.push_back ({ -q, (int) i }); }
        std::sort (n.begin(), n.end()); std::map<int, V> F; for (auto& [q, i] : n) F[i] = onsets (x22[(size_t) i], 512, 2048);
        std::vector<std::vector<int>> G;
        for (auto& [q, i] : n)
        {
            bool in = false;
            for (auto& g : G)
            {
                const auto &a = F[g[0]], &b = F[i]; const size_t m = std::min (a.size(), b.size()); double sa = 0, sb = 0, aa = 0, bb = 0, ab = 0;
                for (size_t k = 0; k < m; ++k) { sa += a[k]; sb += b[k]; aa += a[k] * a[k]; bb += b[k] * b[k]; ab += a[k] * b[k]; }
                const double N = (double) m, c = (ab - sa * sb / N) / std::sqrt (std::max (1e-12, (aa - sa * sa / N) * (bb - sb * sb / N)));
                if (c > 0.7) { g.push_back (i); in = true; break; }
            }
            if (! in) G.push_back ({ i });
        }
        return G;
    }
    Cqt sum (const std::vector<int>& g) const { Cqt c = C[(size_t) g[0]]; for (size_t k = 1; k < g.size(); ++k) for (size_t i = 0; i < std::min (c.a.size(), C[(size_t) g[k]].a.size()); ++i) c.a[i] += C[(size_t) g[k]].a[i]; return c; }
    V mix (const std::vector<int>& g) const { V o; for (int i : g) { const auto& x = x22[(size_t) i]; if (o.size() < x.size()) o.resize (x.size(), 0.0f); for (size_t k = 0; k < x.size(); ++k) o[k] += x[k]; } return o; }

    void chords (const std::vector<std::vector<int>>& G)
    {
        static const double MAJ[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 }, MIN[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        const int n = s.bars * 2; const bool ib = ! bassStems.empty(); std::vector<int> all; for (auto& g : G) all.insert (all.end(), g.begin(), g.end());
        Cqt h; if (! all.empty()) h = sum (all); else if (ib) h = bassC; else return;
        using P12 = std::array<double, 12>; std::vector<P12> c ((size_t) n), b ((size_t) n), nC ((size_t) n), nB ((size_t) n); P12 tc {}, tb {};
        for (int i = 0; i < n; ++i)
        {
            const int a = fr (T (i * 2)), z = fr (T (i * 2 + 2)); c[(size_t) i] = chroma (h, a, z, 36); if (ib) b[(size_t) i] = chroma (bassC, a, z, 24, 3);
            double e = 1e-9, mb = 1e-9; for (int p = 0; p < 12; ++p) { e += c[(size_t) i][(size_t) p] * c[(size_t) i][(size_t) p]; mb = std::max (mb, b[(size_t) i][(size_t) p]); }
            for (size_t p = 0; p < 12; ++p) { nC[(size_t) i][p] = c[(size_t) i][p] / std::sqrt (e); nB[(size_t) i][p] = b[(size_t) i][p] / mb; tc[p] += c[(size_t) i][p]; tb[p] += b[(size_t) i][p]; }
        }
        const double sc = std::accumulate (tc.begin(), tc.end(), 1e-9), sb = std::accumulate (tb.begin(), tb.end(), 1e-9); double bk = -9;
        for (int q = 0; q < 2; ++q) for (int k = 0; k < 12; ++k)
        {
            const double* m = q ? MIN : MAJ; double x = 0, y = 0, xx = 0, yy = 0, xy = 0;
            for (int p = 0; p < 12; ++p) { const double u = tc[(size_t) p] / sc + 0.6 * tb[(size_t) p] / sb, v = m[mod (p - k, 12)]; x += u; y += v; xx += u * u; yy += v * v; xy += u * v; }
            if (const double r = (xy - x * y / 12) / std::sqrt ((xx - x * x / 12) * (yy - y * y / 12)); r > bk) { bk = r; s.tonic = k; s.minor = q; }
        }
        auto scaleOf = [] (int t, bool mi, bool lead) { std::set<int> o; for (int v : mi ? std::vector<int> { 0, 2, 3, 5, 7, 8, 10 } : std::vector<int> { 0, 2, 4, 5, 7, 9, 11 }) o.insert ((t + v) % 12); if (mi && lead) o.insert ((t + 11) % 12); return o; };
        auto scale = scaleOf (s.tonic, s.minor, true); std::vector<std::array<double, 24>> E ((size_t) n), Vt ((size_t) n); std::vector<std::array<int, 24>> back ((size_t) n);
        for (int j = 0; j < 24; ++j)
        {
            const int r0 = j / 2; const bool mi = j % 2; const int third = (r0 + (mi ? 3 : 4)) % 12, fifth = (r0 + 7) % 12; const double nv = std::sqrt (1.1 * 1.1 + 0.81 * 2);
            const double in = scale.count (r0) && scale.count (third) && scale.count (fifth) ? 0.10 : 0;
            for (int i = 0; i < n; ++i) E[(size_t) i][(size_t) j] = (nC[(size_t) i][(size_t) r0] * 1.1 + nC[(size_t) i][(size_t) third] * 0.9 + nC[(size_t) i][(size_t) fifth] * 0.9) / nv + 0.22 * nB[(size_t) i][(size_t) r0] + in;
        }
        Vt[0] = E[0];
        for (int i = 1; i < n; ++i)
        {
            const auto& p = Vt[(size_t) (i - 1)]; const int k = (int) (std::max_element (p.begin(), p.end()) - p.begin()); const double st_ = p[(size_t) k] - (i % 2 == 0 ? 0.10 : 0.28);
            for (size_t j = 0; j < 24; ++j) { const bool stay = p[j] >= st_; back[(size_t) i][j] = stay ? (int) j : k; Vt[(size_t) i][j] = (stay ? p[j] : st_) + E[(size_t) i][j]; }
        }
        int j = (int) (std::max_element (Vt.back().begin(), Vt.back().end()) - Vt.back().begin()); s.chords.assign ((size_t) n, {});
        for (int i = n - 1; i >= 0; --i) { s.chords[(size_t) i] = { j / 2, j % 2 == 1 }; if (i > 0) j = back[(size_t) i][(size_t) j]; }
        P12 w {}; for (auto& q : s.chords) for (int v : { 0, q.minor ? 3 : 4, 7 }) w[(size_t) ((q.root + v) % 12)] += 1;
        const double sw = std::accumulate (w.begin(), w.end(), 1e-9); bk = -9;
        for (int t0 = 0; t0 < 12; ++t0) for (int mi = 1; mi >= 0; --mi)
        {
            double home = 0, in = 0; for (auto& q : s.chords) if (q.root == t0) home += q.minor == (mi == 1) ? 1 : 0.3;
            for (int v : scaleOf (t0, mi == 1, false)) in += w[(size_t) v] / sw;
            if (const double r = in + 0.8 * home / n; r > bk) { bk = r; s.tonic = t0; }
        }
        s.minor = tc[(size_t) ((s.tonic + 3) % 12)] > tc[(size_t) ((s.tonic + 4) % 12)]; for (int v : scaleOf (s.tonic, s.minor, true)) s.scale.push_back (v);
        // the loop: the shortest of 4 / 8 / 16 bars that repeats well
        std::vector<D> X ((size_t) s.bars, D (48)); D mean (48);
        for (int i = 0; i < s.bars; ++i) for (size_t p = 0; p < 12; ++p) { auto& v = X[(size_t) i]; v[p] = nC[(size_t) i * 2][p]; v[12 + p] = nB[(size_t) i * 2][p] * 0.5; v[24 + p] = nC[(size_t) i * 2 + 1][p]; v[36 + p] = nB[(size_t) i * 2 + 1][p] * 0.5; }
        for (auto& v : X) for (size_t p = 0; p < 48; ++p) mean[p] += v[p] / s.bars;
        for (auto& v : X) for (size_t p = 0; p < 48; ++p) v[p] -= mean[p];
        auto cs = [] (const D& a, const D& q) { double x = 0, y = 0, z = 0; for (size_t p = 0; p < a.size(); ++p) { x += a[p] * q[p]; y += a[p] * a[p]; z += q[p] * q[p]; } return x / (std::sqrt (y * z) + 1e-9); };
        double bst = -9; for (int L : { 2, 4, 8, 16 }) if (L < s.bars) { double v = 0; for (int i = 0; i + L < s.bars; ++i) v += cs (X[(size_t) i], X[(size_t) (i + L)]); s.loopLikeness[L] = v / (s.bars - L); bst = std::max (bst, s.loopLikeness[L]); }
        for (int L : { 4, 8, 16 }) if (s.loopLikeness.count (L) && s.loopLikeness[L] > bst - 0.06) { s.loop = L; break; }
    }

    void form()
    {
        std::vector<V> M; for (auto& m : st) { V a, l; const double k = m.kind == Kind::drums || m.kind == Kind::bass ? 2 : 1; for (int b = 0; b < s.bars; ++b) { a.push_back ((float) (onOf[(size_t) (&m - st.data())][(size_t) b] * k)); l.push_back (std::clamp ((lvOf[(size_t) (&m - st.data())][(size_t) b] + 45) / 25, 0.0f, 1.0f)); } M.push_back (a); M.push_back (l); }
        D d ((size_t) s.bars, 0.0);
        for (int b = 2; b <= s.bars - 2; ++b) for (auto& m : M) { double x = 0, y = 0; const int a = std::max (0, b - 4), z = std::min (s.bars, b + 4); for (int i = a; i < b; ++i) x += m[(size_t) i]; for (int i = b; i < z; ++i) y += m[(size_t) i]; d[(size_t) b] += std::abs (x / (b - a) - y / (z - b)); }
        int ph = 0; double best = -1; for (int q = 0; q < 4; ++q) { D v; for (int b = q; b < s.bars; b += 4) v.push_back (d[(size_t) b]); std::sort (v.rbegin(), v.rend()); double x = 0; for (size_t i = 0; i < std::min<size_t> (8, v.size()); ++i) x += v[i]; if (x > best) { best = x; ph = q; } }
        std::vector<int> cut { 0 }; const double th = std::max (1.6, pct (d, 72)); for (int b = ph; b < s.bars; b += 4) if (b - cut.back() >= 4 && d[(size_t) b] > th) cut.push_back (b);
        cut.push_back (s.bars); for (size_t i = 0; i + 1 < cut.size(); ++i) if (cut[i + 1] > cut[i]) s.sections.push_back ({ cut[i], cut[i + 1] });
    }
    bool inScale (int p) const { return std::find (s.scale.begin(), s.scale.end(), mod (p, 12)) != s.scale.end(); }

    // one pitched part: two readers, then the song's own repeats
    std::vector<Note> part (const std::vector<int>& g, const Cqt& c, const Posteriors& P, V& S, int& nraw) const
    {
        const int n = s.bars * 16; S.assign ((size_t) n * NP, 0.0f);
        {
            const int threads = (int) std::clamp (std::thread::hardware_concurrency(), 1u, 8u); std::vector<std::thread> th; combs();
            for (int k = 0; k < threads; ++k) th.emplace_back ([&, k]
            {
                for (int i = k; i < n; i += threads)
                {
                    const double t = T (i / 4.0); const int a = (int) std::ceil ((t + 0.015) * SR / HOP), b = std::min (c.frames, std::max (a + 1, (int) ((t + sp / 4) * SR / HOP))); if (a < 0 || a >= c.frames) continue;
                    V v ((size_t) NB, 0.0f); float mx = 0; for (int f = a; f < b; ++f) for (int q = 0; q < NB; ++q) v[(size_t) q] += c.at (f, q) / (float) (b - a); for (auto q : v) mx = std::max (mx, q);
                    if (mx > 1e-3f) nnls (v.data(), S.data() + (size_t) i * NP);
                }
            });
            for (auto& t : th) t.join();
        }
        auto sal_ = [&] (int q, int p) { return q >= 0 && q < n && p >= 0 && p < NP ? (double) S[(size_t) q * NP + (size_t) p] : 0.0; };
        D top; for (int i = 0; i < n; ++i) top.push_back (*std::max_element (S.begin() + (long) i * NP, S.begin() + (long) (i + 1) * NP)); const double ref = pct (top, 92) + 1e-9;
        std::vector<char> lev ((size_t) n, 0); for (int i : g) for (int q = 0; q < n; ++q) lev[(size_t) q] |= onOf[(size_t) i][(size_t) (q / 16)];
        struct R { int p; double b, l, e, o, h; }; std::vector<R> raw; const long N = (long) P.t.size(); D b; for (auto t : P.t) b.push_back ((t - s.off) / sp);
        for (int p = 36; p < 98; ++p)
        {
            auto O = [&] (long i) { return P.onsets[(size_t) i * 88 + (size_t) (p - 21)]; }; auto A = [&] (long i) { return P.frames[(size_t) i * 88 + (size_t) (p - 21)]; };
            auto peak = [&] (long i) { for (long k = std::max (0L, i - 3); k < std::min (N, i + 4); ++k) if (O (k) > O (i)) return false; return true; };
            long i = std::lower_bound (b.begin(), b.end(), -0.1) - b.begin();
            while (i < N - 4)
            {
                if (O (i) > 0.28f && peak (i))
                {
                    long j = i + 2; while (j < N - 1 && A (j) > 0.27f && ! (O (j) > 0.4f && j - i > 8 && peak (j))) ++j;
                    const int q = (int) std::lround (b[(size_t) i] * 4);
                    if (q >= 0 && q < n && lev[(size_t) q])
                    {
                        const double e = std::max (sal_ (q, p - 24), sal_ (q + 1, p - 24)) / ref; double h = 0; for (int d : { 12, 19, 24, 28 }) h = std::max ({ h, sal_ (q, p - 24 - d) / ref, sal_ (q + 1, p - 24 - d) / ref });
                        raw.push_back ({ p, b[(size_t) i], std::max (0.2, b[(size_t) std::min (j, N - 1)] - b[(size_t) i]), e, O (i), h });
                    }
                    i = std::max (i + 4, j - i > 8 ? j - 1 : i + 4);
                }
                else ++i;
            }
        }
        std::sort (raw.begin(), raw.end(), [] (auto& x, auto& y) { return x.b < y.b; }); nraw = (int) raw.size();
        std::map<std::pair<int, int>, double> grid_; D own; const int L = s.loop * 16;
        for (auto& r : raw) { const double w = std::min (1.0, 1.6 * r.e) * 0.55 + r.o * 0.45 - (r.e < 0.26 * r.h ? 0.45 : 0); own.push_back (w); auto& v = grid_[{ (int) std::lround (r.b * 4), r.p }]; v = std::max (v, w); }
        std::map<int, std::vector<Note>> by;
        for (size_t i = 0; i < raw.size(); ++i)
        {
            const auto& r = raw[i]; const double w = own[i]; const int q = (int) std::lround (r.b * 4); int c0 = 0, c1 = 0;
            for (int k = -6; k <= 6; ++k) if (const int z = q + k * L; k != 0 && z >= 0 && z < n && lev[(size_t) z]) { ++c0; auto it = grid_.find ({ z, r.p }); c1 += it != grid_.end() && it->second > 0.22; }
            const double f = c0 > 0 ? c1 / (double) c0 : 0.4;
            if ((w > 0.52 || (w > 0.24 && f >= 0.45) || (w > 0.34 && f >= 0.25)) && (inScale (r.p) || w > 0.62 || f > 0.6)) by[q].push_back ({ r.p, q / 4.0, r.l, 0, w });
        }
        std::vector<Note> o;
        for (auto& [q, v] : by) { std::stable_sort (v.begin(), v.end(), [] (auto& x, auto& y) { return x.sure > y.sure; }); std::set<int> have; int k = 0; for (auto& x : v) if (k < 6 && x.sure > 0.38 * v[0].sure && have.insert (x.pitch).second) { o.push_back (x); ++k; } }
        std::sort (o.begin(), o.end(), [] (auto& x, auto& y) { return x.beat < y.beat || (x.beat == y.beat && x.pitch < y.pitch); });
        std::map<int, size_t> last; D sure; for (auto& x : o) sure.push_back (x.sure); const double mx = std::max (1e-6, pct (sure, 90));
        for (size_t i = 0; i < o.size(); ++i)
        {
            auto& x = o[i]; x.len = std::max (0.25, std::round (x.len * 4) / 4) - 0.03; x.vel = (int) std::clamp (48 + 56 * x.sure / mx, 40.0, 118.0);
            if (auto it = last.find (x.pitch); it != last.end()) if (auto& y = o[it->second]; y.beat + y.len > x.beat - 0.02) y.len = std::max (0.1, x.beat - y.beat - 0.03);
            last[x.pitch] = i;
        }
        return o;
    }

    // the bass: one voice; pitch by autocorrelation (YIN's difference), starts from the attack and from a new pitch
    std::vector<Note> bassLine() const
    {
        const auto& x = bass22; const auto y0 = band (x, 0, 1200, SR); V y (y0.size() / 2); for (size_t i = 0; i < y.size(); ++i) y[i] = y0[i * 2];
        constexpr int H = 128, W = 1024, FSB = 11025; const int nf = (int) y.size() / H; D m ((size_t) std::max (0, nf), std::nan ("")), ft; const int hi = FSB / 28, lo = FSB / 260;
        {
            const int threads = (int) std::clamp (std::thread::hardware_concurrency(), 1u, 8u); std::vector<std::thread> th;
            for (int k = 0; k < threads; ++k) th.emplace_back ([&, k]
            {
                D d ((size_t) hi + 2);
                for (int f = k; f < nf; f += threads)
                {
                    const long c = (long) f * H - (W + hi) / 2; double e = 0; auto at = [&] (long i) { return i >= 0 && i < (long) y.size() ? y[(size_t) i] : 0.0f; };
                    std::array<float, W + 420> b; for (int i = 0; i < W + hi + 1; ++i) { b[(size_t) i] = at (c + i); e += b[(size_t) i] * b[(size_t) i]; }
                    if (e / W < 1e-7) continue;
                    double run_ = 0; d[0] = 1; for (int t = 1; t <= hi; ++t) { float q = 0; for (int i = 0; i < W; i += 1) { const float v = b[(size_t) i] - b[(size_t) (i + t)]; q += v * v; } run_ += q; d[(size_t) t] = q * t / std::max (1e-12, run_); }
                    int best = -1; for (int t = lo; t < hi; ++t) if (d[(size_t) t] < 0.12) { while (t + 1 < hi && d[(size_t) t + 1] < d[(size_t) t]) ++t; best = t; break; }
                    if (best < 0) { best = (int) (std::min_element (d.begin() + lo, d.begin() + hi) - d.begin()); if (d[(size_t) best] > 0.35) continue; }
                    double t = best; if (best > lo && best < hi) { const double a = d[(size_t) best - 1], q = d[(size_t) best], z = d[(size_t) best + 1], den = a + z - 2 * q; if (std::abs (den) > 1e-12) t += 0.5 * (a - z) / den; }
                    m[(size_t) f] = 69 + 12 * std::log2 (FSB / t / 440);
                }
            });
            for (auto& t : th) t.join();
        }
        for (int i = 0; i < nf; ++i) ft.push_back (i * (double) H / FSB);
        const auto& X = bass44; constexpr int h = 96; const int ne = (int) X.size() / h; D e0 ((size_t) ne), e ((size_t) ne);
        for (int i = 0; i < ne; ++i) { double q = 0; for (int k = 0; k < h; ++k) q += (double) X[(size_t) (i * h + k)] * X[(size_t) (i * h + k)]; e0[(size_t) i] = std::sqrt (q / h); }
        for (int i = 0; i < ne; ++i) { double q = 0; for (int k = -4; k < 4; ++k) if (i + k >= 0 && i + k < ne) q += e0[(size_t) (i + k)]; e[(size_t) i] = q / 8; }
        const auto o = onsets (x, 128, 1024); const double delta = pct (o, 98) * 0.13; D t; long lastPk = -100;
        for (long i = 0; i < (long) o.size(); ++i)
        {
            bool top = true; for (long k = std::max (0L, i - 8); k < std::min ((long) o.size(), i + 8) && top; ++k) top = o[(size_t) k] <= o[(size_t) i]; if (! top) continue;
            double me = 0; int c = 0; for (long k = std::max (0L, i - 30); k < std::min ((long) o.size(), i + 30); ++k) { me += o[(size_t) k]; ++c; }
            if (o[(size_t) i] >= me / c + delta && i - lastPk > 12) { t.push_back (i * 128.0 / SR); lastPk = i; }
        }
        double lastG = std::nan ("");
        for (int i = 0; i < nf;)
        {
            const double g = std::round (m[(size_t) i]); if (std::isnan (g)) { ++i; continue; }
            int j = i; while (j < nf && std::round (m[(size_t) j]) == g) ++j;
            if (j - i >= 8) { if (! std::isnan (lastG) && lastG != g) { bool far = true; for (auto u : t) far = far && std::abs (ft[(size_t) i] - u) > 0.09; if (far) t.push_back (ft[(size_t) i]); } lastG = g; }
            i = j;
        }
        std::sort (t.begin(), t.end()); struct B { int p; double b, l, db; }; std::vector<B> N;
        for (size_t i = 0; i < t.size(); ++i)
        {
            const double a = t[i], c = i + 1 < t.size() ? t[i + 1] : dur; D k; for (int f = std::max (0, (int) ((a + 0.025) * FSB / H)); f < nf && ft[(size_t) f] < std::min (c, a + 0.35); ++f) if (ft[(size_t) f] > a + 0.025 && ! std::isnan (m[(size_t) f])) k.push_back (m[(size_t) f]);
            const int ia = (int) std::ceil (a * FS / h), iz = std::min (ne, (int) (c * FS / h)); if (k.size() < 4 || iz - ia < 8) continue;
            const int w = std::min (iz, ia + std::max (8, (int) (0.12 * FS / h))); int z = ia; for (int q = ia; q < w; ++q) if (e[(size_t) q] > e[(size_t) z]) z = q; const double top = e[(size_t) z]; double l = c - a; for (int q = z; q < iz; ++q) if (e[(size_t) q] < top * 0.16) { l = (q - ia) * h / (double) FS; break; }
            N.push_back ({ (int) std::lround (med (k)), (a - s.off) / sp, l / sp, 20 * std::log10 (top + 1e-6) });
        }
        std::map<int, Note> by;
        for (auto& x0 : N)
        {
            D loc; for (auto& y1 : N) if (std::abs (y1.b - x0.b) < 8) loc.push_back (y1.db); const double r = pct (loc, 75); const int q = (int) std::lround (x0.b * 4);
            if (x0.db > r - 12 && q >= 0 && q < s.bars * 16 && x0.db > -46) { Note k { x0.p, q / 4.0, std::max (0.25, std::round (x0.l * 4) / 4) - 0.03, (int) std::clamp (104 + (x0.db - r) * 2.6, 52.0, 118.0), 1 }; if (! by.count (q) || k.vel > by[q].vel) by[q] = k; }
        }
        std::vector<Note> out; for (auto& [q, k] : by) out.push_back (k);
        for (size_t i = 0; i < out.size(); ++i) if (! inScale (out[i].pitch) && out[i].len < 0.5)
        {
            int best = -1; std::pair<double, double> bd { 1e9, 1e9 };
            for (size_t j = i >= 2 ? i - 2 : 0; j < std::min (out.size(), i + 3); ++j) if (j != i && inScale (out[j].pitch)) { std::pair<double, double> d { std::abs (out[j].pitch - out[i].pitch), std::abs (out[j].beat - out[i].beat) }; if (d < bd) { bd = d; best = out[j].pitch; } }
            if (best >= 0) out[i].pitch = best;
        }
        // a note alone against what the same place of the loop says every other time (same chord there) is a slip: most often an octave
        std::map<int, int> at; for (auto& k : out) at[(int) std::lround (k.beat * 4)] = k.pitch; const int L = s.loop * 16;
        for (auto& k : out)
        {
            const int q = (int) std::lround (k.beat * 4); std::map<int, int> votes; int all = 0; const auto c0 = s.chords[(size_t) std::min ((int) s.chords.size() - 1, q / 8)];
            for (int r = -6; r <= 6; ++r) if (const auto it = at.find (q + r * L); r != 0 && it != at.end()) { const auto c = s.chords[(size_t) std::min ((int) s.chords.size() - 1, it->first / 8)]; if (c.root == c0.root) { ++votes[it->second]; ++all; } }
            if (all < 3 || votes[k.pitch] * 5 > all) continue; int b = k.pitch; for (auto& [p, v] : votes) if (v > votes[b]) b = p; if (votes[b] * 5 >= all * 3) k.pitch = b;
        }
        for (size_t i = 0; i + 1 < out.size(); ++i) out[i].len = std::min (out[i].len, out[i + 1].beat - out[i].beat - 0.02);
        return out;
    }

    std::vector<Note> drums()
    {
        const int n = s.bars * 16; std::map<std::string, D> lv;
        for (auto* k : { "kick", "snare", "clap", "hat" })
        {
            D v ((size_t) n, -99.0), db; for (auto& h : H[k]) { const int i = (int) std::lround ((h.t - s.off) / sp * 4); if (i >= 0 && i < n) v[(size_t) i] = std::max (v[(size_t) i], h.db); db.push_back (h.db); }
            const double r = pct (db, 88); for (auto& x : v) x = std::clamp ((x - r + 24) / 24, 0.0, 1.15); lv[k] = v;
        }
        const auto &K = lv["kick"], &Cc = lv["clap"], &Hh = lv["hat"]; std::vector<char> on ((size_t) n); for (auto& m : st) if (m.kind == Kind::drums) for (int i = 0; i < n; ++i) if (onOf[(size_t) (&m - st.data())][(size_t) (i / 16)]) on[(size_t) i] = 1;
        auto otsu = [] (const D& v, int steps, double& gap) { const double a = pct (v, 3), z = pct (v, 97); double best = -1, cut = a; gap = 0; for (int k = 0; k < steps; ++k) { const double t = a + (z - a) * k / (steps - 1); double x = 0, y = 0; int c = 0, d = 0; for (auto q : v) if (q <= t) { x += q; ++c; } else { y += q; ++d; } if (c == 0 || d == 0) continue; const double g = y / d - x / c, b = c * (double) d * g * g; if (b > best) { best = b; cut = t; gap = g; } } return cut; };
        auto split = [&] (const D& L, double& d) { D v; for (auto x : L) if (x > 0.12) v.push_back (x); if (v.size() < 30) { d = 0; return 0.6; } double g; const double c = otsu (v, 60, g); d = 24 * g; return c; };
        double ds, dk; const double xs = split (Cc, ds), xk = split (K, dk); std::vector<char> isS ((size_t) n), isK ((size_t) n), isH ((size_t) n);
        for (size_t i = 0; i < (size_t) n; ++i) { isS[i] = Cc[i] > (ds > 4 ? xs : 0.62); isK[i] = K[i] > (dk > 5 ? xk : 0.42); isH[i] = Hh[i] > 0.30; }
        // a kick clicks and is gone; a snare or clap still rustles 45 - 95 ms later: that tail tells them apart
        const auto x = band (drum, 1500, 5500, FS); D tl ((size_t) n, -99.0), v;
        for (int i = 0; i < n; ++i) if (Cc[(size_t) i] > 0.12) { const long a = std::max (0L, (long) ((T (i / 4.0) + 0.045) * FS)), z = std::min ((long) x.size(), a + (long) (0.05 * FS)); double q = 0; for (long k = a; k < z; ++k) q += (double) x[(size_t) k] * x[(size_t) k]; if (z > a) tl[(size_t) i] = 20 * std::log10 (std::sqrt (q / (double) (z - a) + 1e-14)); }
        for (auto q : tl) if (q > -90) v.push_back (q);
        double gap = 0, cut = -99; if (! v.empty()) cut = otsu (v, 80, gap); if (gap > 5) for (size_t i = 0; i < (size_t) n; ++i) isS[i] = tl[i] > cut && Cc[i] > 0.35;
        for (auto& [a, b] : s.sections)
        {
            D bt; for (int i = a * 16; i < std::min (n, b * 16); ++i) if ((i % 16 == 4 || i % 16 == 12) && tl[(size_t) i] > -90) bt.push_back (tl[(size_t) i]); if (bt.size() < 6) continue; const double q = med (bt);
            for (int i = a * 16; i < std::min (n, b * 16); ++i) { const auto k = (size_t) i; if (i % 16 == 4 || i % 16 == 12) { if (q > cut - 6 && tl[k] > q - 7 && Cc[k] > 0.3) isS[k] = 1; } else if (tl[k] <= q - 2.5) isS[k] = 0; }
        }
        auto settle = [&] (const std::vector<char>& x_, const D& w) { std::vector<char> o ((size_t) n, 0); for (auto& [a, b] : s.sections) { D c (32), m (32); for (int j = a * 16; j < b * 16; ++j) { c[(size_t) (j % 32)] += x_[(size_t) j] && on[(size_t) j]; m[(size_t) (j % 32)] += on[(size_t) j]; } for (int j = a * 16; j < b * 16; ++j) { const double f = c[(size_t) (j % 32)] / std::max (1.0, m[(size_t) (j % 32)]); o[(size_t) j] = on[(size_t) j] && ((x_[(size_t) j] && (f > 0.22 || w[(size_t) j] > 0.85)) || f > 0.58); } } return o; };
        const auto k = settle (isK, K), sn = settle (isS, Cc), h = settle (isH, Hh); std::vector<Note> P;
        for (int j = 0; j < n; ++j)
        {
            const double t = j / 4.0; const auto i = (size_t) j;
            if (k[i]) P.push_back ({ 36, t, 0.2, (int) std::clamp (84 + 34 * std::max (K[i], 0.75), 60.0, 120.0) });
            if (sn[i]) { P.push_back ({ 38, t, 0.2, (int) std::clamp (60 + 48 * std::max (Cc[i], 0.7), 50.0, 116.0) }); P.push_back ({ 39, t, 0.2, (int) std::clamp (50 + 46 * std::max (Cc[i], 0.7), 40.0, 110.0) }); }
            if (h[i]) P.push_back ({ 42, t, 0.12, (int) std::clamp (34 + 66 * std::max (Hh[i], 0.35), 36.0, 106.0) });
        }
        D odd, even; for (auto& q : H["hat"]) { const double e = (q.t - s.off) / sp * 4; (std::lround (e) % 2 ? odd : even).push_back (e - std::round (e)); }
        s.swing = odd.size() > 40 && ! even.empty() ? med (odd) - med (even) : 0; return P;
    }

    // a thick part is first asked what it is: chords (when they are struck) and, above them, a tune of its own
    bool roles (const std::vector<int>& g, const std::vector<Note>& notes, const V& S, std::vector<Note>& ch, std::vector<Note>& tune) const
    {
        const int n = s.bars * 16; auto sal_ = [&] (int q, int p) { return q >= 0 && q < n && p >= 0 && p < NP ? (double) S[(size_t) q * NP + (size_t) p] : 0.0; };
        std::map<int, std::vector<const Note*>> Q; for (auto& x : notes) Q[(int) std::lround (x.beat * 4)].push_back (&x);
        double many = 0; for (auto& [q, v] : Q) many += v.size() >= 3; many /= std::max<size_t> (1, Q.size()); const auto& on = onOf[(size_t) g[0]]; const auto& lvl = lvOf[(size_t) g[0]]; const double bars = std::max<double> (1, (double) std::count (on.begin(), on.end(), 1));
        if (many < 0.3 || (double) notes.size() / bars < 40) return false;
        D top; for (int i = 0; i < n; ++i) top.push_back (*std::max_element (S.begin() + (long) i * NP, S.begin() + (long) (i + 1) * NP)); const double ref = pct (top, 92) + 1e-9;
        const auto y = mix (g); const auto o = onsets (y, 256, 1024); D os ((size_t) n, 0.0), rm;
        for (size_t f = 0; f * 256 < y.size(); ++f) { double q = 0; int c = 0; for (long i = (long) f * 256 - 1024; i < (long) f * 256 + 1024; ++i) if (i >= 0 && i < (long) y.size()) { q += y[(size_t) i] * y[(size_t) i]; ++c; } rm.push_back (std::sqrt (q / std::max (1, c))); }
        for (int q = 0; q < n; ++q) { const int a = std::max (0, (int) ((T (q / 4.0) - 0.035) * SR / 256)), z = std::min ((int) o.size(), std::max (a + 1, (int) ((T (q / 4.0) + 0.05) * SR / 256))); for (int k = a; k < z; ++k) os[(size_t) q] = std::max (os[(size_t) q], (double) o[(size_t) k]); }
        const double lv65 = pct (lvl, 65); std::vector<int> prev;
        for (auto& [sa, sb] : s.sections)
        {
            std::vector<int> ix; D v; for (int q = sa * 16; q < std::min (n, sb * 16); ++q) if (on[(size_t) (q / 16)]) { ix.push_back (q); v.push_back (os[(size_t) q]); } if (ix.empty()) continue;
            const double q92 = pct (v, 92) + 1e-9; D w, fold (32), m (32);
            for (int q : ix) { auto it = Q.find (q); const double c = it == Q.end() ? 0 : std::min<size_t> (4, it->second.size()) / 4.0, x = 0.6 * std::min (1.0, os[(size_t) q] / q92) + 0.4 * c; w.push_back (x); fold[(size_t) (q % 32)] += x; m[(size_t) (q % 32)] += 1; }
            for (size_t k = 0; k < 32; ++k) fold[k] /= std::max (1.0, m[k]); const double mn = *std::min_element (fold.begin(), fold.end()), mx = *std::max_element (fold.begin(), fold.end()), thr = std::max (0.42, mn + 0.5 * (mx - mn));
            std::vector<int> hit; for (size_t k = 0; k < ix.size(); ++k) if ((fold[(size_t) (ix[k] % 32)] >= thr && w[k] > 0.3) || w[k] > 0.85) hit.push_back (ix[k]);
            for (size_t hI = 0; hI < hit.size(); ++hI)
            {
                const int q = hit[hI]; const auto c = s.chords[(size_t) std::min ((int) s.chords.size() - 1, q / 8)]; std::vector<int> want { c.root, (c.root + (c.minor ? 3 : 4)) % 12, (c.root + 7) % 12 };
                D pc (12); for (int k = 0; k < 3; ++k) for (int p = 24; p < 72; ++p) pc[(size_t) ((p + 24) % 12)] += sal_ (q + k, p); const double pm = *std::max_element (pc.begin(), pc.end()) + 1e-9; int ex = -1; for (int p = 0; p < 12; ++p) if (std::find (want.begin(), want.end(), p) == want.end() && inScale (p) && pc[(size_t) p] / pm > 0.72 && (ex < 0 || pc[(size_t) p] > pc[(size_t) ex])) ex = p; if (ex >= 0) want.push_back (ex);
                double ce = 60; if (! prev.empty()) ce = std::accumulate (prev.begin(), prev.end(), 0.0) / (double) prev.size(); std::set<int> vo; for (int k : want) { int bp = -1; for (int p = 50; p < 75; ++p) if (p % 12 == k && (bp < 0 || std::abs (p - ce) < std::abs (bp - ce))) bp = p; vo.insert (bp); }
                const double nx = hI + 1 < hit.size() ? (hit[hI + 1] - q) / 4.0 : 1; const int ra = std::max (0, (int) (T (q / 4.0) * SR / 256)), rz = std::min ((int) rm.size(), (int) (T (q / 4.0 + std::min (nx, 4.0)) * SR / 256)); double d = 0.5;
                if (rz > ra) { int pk = ra; for (int k = ra; k < rz; ++k) if (rm[(size_t) k] > rm[(size_t) pk]) pk = k; int e = rz; for (int k = pk; k < rz; ++k) if (rm[(size_t) k] < rm[(size_t) pk] * 0.35) { e = k; break; } d = (e - ra) * 256.0 / SR / sp; }
                const double ln = std::max (0.22, std::min (nx - 0.04, std::max (0.5, std::round (d * 4) / 4))); const int vel = (int) std::clamp (62 + 36 * std::min (1.15, os[(size_t) q] / q92), 52.0, 108.0); int j = 0; prev.assign (vo.begin(), vo.end());
                for (int p : prev) ch.push_back ({ p, q / 4.0, ln, vel - 2 * j++ }); if (lvl[(size_t) (q / 16)] > lv65) ch.push_back ({ prev[0] + 12, q / 4.0, ln, vel - 14 });
            }
        }
        std::vector<std::pair<Note, bool>> tp;
        for (auto& [q, v] : Q)
        {
            const Note* b = nullptr; double be = -1; auto en = [&] (int p) { return std::max (sal_ (q, p - 24), sal_ (q + 1, p - 24)); }; for (auto* x : v) if (x->pitch >= 66 && en (x->pitch) > be) { be = en (x->pitch); b = x; } if (b == nullptr) continue;
            double all = 0; for (int p = 0; p < NP; ++p) all = std::max ({ all, sal_ (q, p), sal_ (q + 1, p) }); const auto c = s.chords[(size_t) std::min ((int) s.chords.size() - 1, q / 8)]; const int r = mod (b->pitch - c.root, 12); if (be > 0.45 * all && be > 0.30 * ref) tp.push_back ({ *b, r == 0 || r == 7 || r == (c.minor ? 3 : 4) });
        }
        for (auto& x : tp) { int c = 0, out = 0; std::set<int> p; for (auto& z : tp) if (std::abs (z.first.beat - x.first.beat) <= 4) { ++c; out += ! z.second; p.insert (z.first.pitch); } if (c >= 5 && p.size() >= 3 && out > 0.22 * c) { tune.push_back (x.first); tune.back().vel = std::min (112, tune.back().vel + 8); } }
        for (size_t i = 0; i + 1 < tune.size(); ++i) if (tune[i + 1].beat > tune[i].beat) tune[i].len = std::min (std::max (tune[i].len, 0.22), tune[i + 1].beat - tune[i].beat - 0.02);
        if (tune.size() < 16) tune.clear(); return ! ch.empty();
    }
};

Check checkOn (const Cqt& c, const V& x, const Song& s, const std::vector<Note>& notes)
{
    const int n = s.bars * 8; Check r; std::vector<std::array<double, 12>> M ((size_t) n); for (auto& m : M) m.fill (0);
    for (auto& k : notes) for (int i = std::max (0, (int) (k.beat * 2)); i < std::min (n, (int) std::ceil ((k.beat + k.len) * 2 - 1e-6)); ++i) M[(size_t) i][(size_t) (k.pitch % 12)] += std::min (1.0, (std::min (k.beat + k.len, (i + 1) / 2.0) - std::max (k.beat, i / 2.0)) * 2);
    D q ((size_t) n, -1.0); int on = 0, both = 0; double sum = 0;
    for (int i = 0; i < n; ++i)
    {
        const double a = s.sec (i / 2.0), z = s.sec (i / 2.0 + 0.5); double e = 0; const long ia = std::max (0L, (long) (a * SR)), iz = std::min ((long) x.size(), (long) (z * SR)); for (long k = ia; k < iz; ++k) e += x[(size_t) k] * x[(size_t) k]; if (iz <= ia || std::sqrt (e / (double) (iz - ia)) < std::pow (10.0, -45 / 20.0)) continue; ++on;
        double pl = 0, mm = 0, cc = 0, cm = 0; const auto C = chroma (c, (int) (a * SR / HOP), (int) (z * SR / HOP), 24); for (size_t p = 0; p < 12; ++p) { pl += M[(size_t) i][p]; mm += M[(size_t) i][p] * M[(size_t) i][p]; cc += C[p] * C[p]; cm += C[p] * M[(size_t) i][p]; }
        if (pl <= 0) continue; ++both; q[(size_t) i] = cm / (std::sqrt (cc * mm) + 1e-9); sum += q[(size_t) i];
    }
    r.match = both > 0 ? sum / both : 0; r.covered = on > 0 ? both / (double) on : 0;
    for (int b = 0; b < s.bars; ++b) { double v = 0; int k = 0; for (int i = b * 8; i < b * 8 + 8; ++i) if (q[(size_t) i] >= 0) { v += q[(size_t) i]; ++k; } r.bar.push_back (k > 0 ? v / k : -1); }
    return r;
}
}

const char* noteName (int p) { static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return n[mod (p, 12)]; }

Song read (const std::vector<Stem>& in, double hint, const NoteNet& net, const std::function<bool (float, const char*)>& progress)
{
    Song s; Work w { in, s, {}, {}, {}, 0, 0.5, {}, {}, {}, {} }; auto step = [&] (float p, const char* t) { if (progress && ! progress (p, t)) { s.error = "stopped"; return false; } return true; };
    if (w.find (Kind::drums) < 0) { s.error = "no drum stem: the grid is read from it"; return s; }
    for (auto& m : in) { w.dur = std::max (w.dur, (double) m.x.size() / FS); if (m.kind == Kind::drums) { if (w.drum.size() < m.x.size()) w.drum.resize (m.x.size(), 0.0f); for (size_t i = 0; i < m.x.size(); ++i) w.drum[i] += m.x[i]; } }        // (2026-12-26, tools-16: kick, snare, hat ... as stems of their own: all of them)
    if (w.dur < 8) { s.error = "the stems are shorter than 8 seconds"; return s; }
    if (! step (0.02f, "listening")) return s;
    w.x22.resize (in.size()); w.C.resize (in.size()); kernels();
    {
        std::vector<size_t> todo; for (size_t i = 0; i < in.size(); ++i) if (in[i].kind == Kind::bass || in[i].kind == Kind::harmony) todo.push_back (i); std::atomic<size_t> nx { 0 }; std::vector<std::thread> th;
        for (unsigned k = 0; k < std::clamp (std::thread::hardware_concurrency(), 1u, 6u); ++k) th.emplace_back ([&] { for (;;) { const size_t i = nx++; if (i >= todo.size()) return; w.x22[todo[i]] = half (in[todo[i]].x); w.C[todo[i]] = cqt (w.x22[todo[i]]); } }); for (auto& t : th) t.join();
    }
    w.joinBass();
    if (! step (0.30f, "the grid")) return s;
    if (! w.grid (hint)) { s.error = "no steady beat found in the drum stem"; return s; }
    w.levels(); const auto G = w.groups(); if (! step (0.38f, "key and chords")) return s; w.chords (G); w.form(); if (s.chords.empty()) { s.error = "no bass or harmony stem: no chords to read"; return s; }
    auto add = [&] (Part p, const Cqt& c, const V& x) { const auto k = checkOn (c, x, s, p.notes); p.match = k.match; for (int b = 0; b < s.bars; ++b) if (k.bar[(size_t) b] >= 0 && k.bar[(size_t) b] < 0.7) p.weakBars.push_back (b); s.parts.push_back (std::move (p)); };
    { Part d; d.name = "Drums"; d.kind = Kind::drums; for (auto& m : in) if (m.kind == Kind::drums) d.stems.push_back (m.name); d.notes = w.drums(); d.match = -1; s.parts.push_back (d); }
    if (! step (0.42f, "the bass line")) return s;
    if (! w.bassStems.empty()) { Part p; p.name = "Bass"; p.kind = Kind::bass; for (int b : w.bassStems) p.stems.push_back (in[(size_t) b].name); p.notes = w.bassLine(); if (! p.notes.empty()) add (p, w.bassC, w.bass22); }
    int k = 0;
    for (auto& g : G)
    {
        if (! step (0.5f + 0.5f * (float) k++ / (float) G.size(), "the other parts")) return s;
        Part p; for (int i : g) { p.stems.push_back (in[(size_t) i].name); p.name += (p.name.empty() ? "" : " + ") + in[(size_t) i].name; } Posteriors P; const auto x = w.mix (g); if (! net (x, P) || P.t.empty()) { s.error = "the note net did not run"; return s; }
        const auto c = w.sum (g); V S; p.notes = w.part (g, c, P, S, p.readRaw); if (p.notes.empty()) continue; std::vector<Note> ch, tu; const auto base = p.name; p.match = checkOn (c, x, s, p.notes).match; add (p, c, x);
        if (w.roles (g, p.notes, S, ch, tu) && checkOn (c, x, s, ch).match > p.match - 0.08) { Part q = p; q.name = base + " - chords"; q.weakBars.clear(); q.notes = ch; add (q, c, x); if (! tu.empty()) { q.name = base + " - tune"; q.weakBars.clear(); q.notes = tu; add (q, c, x); } }
    }
    s.ok = true; return s;
}

Check check (const std::vector<Stem>& in, const std::vector<std::string>& names, const Song& s, const std::vector<Note>& notes)
{
    V x; for (auto& m : in) if (std::find (names.begin(), names.end(), m.name) != names.end()) { if (x.size() < m.x.size()) x.resize (m.x.size(), 0.0f); for (size_t i = 0; i < m.x.size(); ++i) x[i] += m.x[i]; }
    if (x.empty()) return {}; const auto y = half (x); return checkOn (cqt (y), y, s, notes);
}

//==============================================================================
namespace { constexpr int F48 = 48000; double en (const V& x) { double s = 0; for (auto v : x) s += (double) v * v; return s; } float pkOf (const V& x, size_t n) { float m = 0; for (size_t i = 0; i < std::min (n, x.size()); ++i) m = std::max (m, std::abs (x[i])); return m; } }

Look look (const V& x)
{
    constexpr int N = 2048, HP = 960, M = 40; Look o; static const auto fb = [] { std::vector<std::vector<std::pair<int, float>>> f (M); auto mel = [] (double q) { return 2595 * std::log10 (1 + q / 700); }; auto hz = [] (double m) { return 700 * (std::pow (10.0, m / 2595) - 1); }; const double a0 = mel (40), z0 = mel (14000); for (int i = 0; i < M; ++i) { const double a = hz (a0 + (z0 - a0) * i / (M + 1)), b = hz (a0 + (z0 - a0) * (i + 1) / (M + 1)), c = hz (a0 + (z0 - a0) * (i + 2) / (M + 1)); for (int k = 0; k <= N / 2; ++k) { const double q = k * (double) F48 / N, w = std::max (0.0, std::min ((q - a) / (b - a), (c - q) / (c - b))); if (w > 0) f[(size_t) i].push_back ({ k, (float) (w * 2 / (c - a)) }); } if (f[(size_t) i].empty()) f[(size_t) i].push_back ({ (int) std::lround (b * N / F48), (float) (2 / (c - a)) }); } return f; }();
    D in (N); std::vector<std::complex<double>> X (N / 2 + 1); std::array<double, M> m {}; float top = 0; int c = 0;
    for (long f = 0; f * HP < (long) x.size(); ++f, ++c)
    {
        for (int i = 0; i < N; ++i) { const long p = f * HP - N / 2 + i; in[(size_t) i] = (p >= 0 && p < (long) x.size() ? x[(size_t) p] : 0.0f) * (0.5 - 0.5 * std::cos (2 * pi * i / N)); } rfft (in.data(), X.data(), N);
        double e = 0; for (int i = 0; i < M; ++i) { double s = 0; for (auto& [k, q] : fb[(size_t) i]) s += q * std::norm (X[(size_t) k]); m[(size_t) i] += s; e += s; } o.env.push_back ((float) std::sqrt (e)); top = std::max (top, o.env.back());
    }
    float mx = -200; for (int i = 0; i < M; ++i) { o.mel[(size_t) i] = (float) (10 * std::log10 (m[(size_t) i] / std::max (1, c) + 1e-9)); mx = std::max (mx, o.mel[(size_t) i]); } for (auto& v : o.mel) v = std::max (v - mx, -45.0f); for (auto& v : o.env) v /= top + 1e-9f; return o;
}
float lookDistance (const Look& a, const Look& r)
{
    double d = 0; for (size_t i = 0; i < 40; ++i) d += std::abs (a.mel[i] - r.mel[i]) / 40; const size_t n = std::min (a.env.size(), r.env.size()); double x = 0, y = 0, xx = 0, yy = 0, xy = 0; for (size_t i = 0; i < n; ++i) { x += a.env[i]; y += r.env[i]; xx += a.env[i] * a.env[i]; yy += r.env[i] * r.env[i]; xy += a.env[i] * r.env[i]; }
    const double N = std::max<double> (1, (double) n), c = (xy - x * y / N) / std::sqrt (std::max (1e-12, (xx - x * x / N) * (yy - y * y / N))); return (float) (d + 7 * (1 - c));
}
Shot shot (const V& in)
{
    Shot s; const float pk = pkOf (in, in.size()); if (pk < 1e-4f) return s; size_t k = 0; while (k < in.size() && std::abs (in[k]) < pk * 0.01f) ++k; k = k > 48 ? k - 48 : 0; s.x.assign (in.begin() + (long) k, in.end()); for (auto& v : s.x) v /= pk; if (s.x.size() < 4800) return s;
    V e; for (size_t i = 0; i + 480 <= s.x.size(); i += 480) { double q = 0; for (size_t j = 0; j < 480; ++j) q += s.x[i + j] * s.x[i + j]; e.push_back ((float) std::sqrt (q / 480)); } const size_t t = (size_t) (std::max_element (e.begin(), e.end()) - e.begin()); s.attack = (double) t * 0.01; size_t z = t; while (z < e.size() && e[z] > e[t] * 0.1f) ++z; s.length = (double) (z - t) * 0.01;
    // the pitch in five places of the sounding part: they must agree
    D p; const auto y0 = band (s.x, 0, 2500, F48); V y; for (size_t i = 0; i < y0.size(); i += 4) y.push_back (y0[i]); constexpr int fs = 12000, W = 1200, hi = fs / 30, lo = fs / 1100; double cl = 0;
    for (int q = 0; q < 5; ++q)
    {
        const long at = (long) ((s.attack + 0.03 + q * std::clamp (s.length * 0.12, 0.012, 0.09)) * fs); if (at + W + hi >= (long) y.size()) break; D d ((size_t) hi + 1); double r = 0; d[0] = 1; for (int u = 1; u <= hi; ++u) { double v = 0; for (int i = 0; i < W; ++i) { const double g = y[(size_t) (at + i)] - y[(size_t) (at + i + u)]; v += g * g; } r += v; d[(size_t) u] = v * u / std::max (1e-12, r); }
        int b = -1; for (int u = lo; u < hi; ++u) if (d[(size_t) u] < 0.15) { while (u + 1 < hi && d[(size_t) u + 1] < d[(size_t) u]) ++u; b = u; break; } if (b < 2) continue; double u = b; const double a = d[(size_t) b - 1], c = d[(size_t) b + 1], den = a + c - 2 * d[(size_t) b]; if (std::abs (den) > 1e-12) u += 0.5 * (a - c) / den; p.push_back (69 + 12 * std::log2 (fs / u / 440)); cl += 1 - d[(size_t) b];
    }
    if (p.size() < 3) return s; s.midi = med (p); s.clear = cl / 5; int same = 0; for (auto v : p) same += std::abs (v - s.midi) < 0.35; s.ok = same >= (int) p.size() - 1 && same >= 3; return s;
}
V retune (const V& x, double st)
{
    const double r = std::pow (2.0, st / 12); V y = r > 1.02 ? band (x, 0, 0.46 * F48 / r, F48) : x; const long n = (long) ((double) x.size() / r) - 2; V o; if (n <= 0) return o; o.reserve ((size_t) n); auto p = [&] (long k) { return y[(size_t) std::clamp (k, 0L, (long) y.size() - 1)]; };
    for (long k = 0; k < n; ++k) { const double q = k * r; const long i = (long) q; const float f = (float) (q - (double) i), a = p (i - 1), b = p (i), c = p (i + 1), e = p (i + 2); o.push_back (b + 0.5f * f * (c - a + f * (2 * a - 5 * b + 4 * c - e + f * (3 * (b - c) + e - a)))); } return o;
}
V playPart (const Shot& z, const std::vector<Note>& notes, double sp, double seconds)
{
    V o ((size_t) (seconds * F48), 0.0f); std::map<int, V> C; for (auto& n : notes)
    {
        if (! C.count (n.pitch)) C[n.pitch] = retune (V (z.x.begin(), z.x.begin() + (long) std::min<size_t> (z.x.size(), F48 * 4)), n.pitch - z.midi); const auto& y = C[n.pitch]; const long at = (long) (n.beat * sp * F48), h = (long) (n.len * sp * F48), e = std::min<long> ((long) y.size(), h + (long) (0.45 * F48)); const float g = (float) std::pow (n.vel / 110.0, 1.7);
        for (long i = 0; i < e && at + i < (long) o.size(); ++i) if (at + i >= 0) o[(size_t) (at + i)] += y[(size_t) i] * g * (i > h ? (float) std::exp (-(i - h) / (double) F48 / 0.09) : 1.0f);
    }
    return o;
}

KickInfo kickInfo (const V& y0)
{
    KickInfo k; V y (y0.begin(), y0.begin() + (long) std::min<size_t> (y0.size(), (size_t) (0.9 * F48))); if (y.size() < 2400) return k; y.resize (std::max<size_t> (y.size(), F48 / 2), 0.0f); const float pk = pkOf (y, y.size()); if (pk < 1e-4f) return k; for (auto& v : y) v /= pk; const double t = en (y) + 1e-9; const auto sub = band (y, 28, 85, F48), pu = band (y, 95, 260, F48), mi = band (y, 260, 1500, F48), ck = band (y, 2000, 9000, F48);
    k.sub = en (sub) / t; k.mid = en (mi) / t; double bv = -1; for (double f = 32; f < 95; f += 0.25) { std::complex<double> c = 0; const size_t a = (size_t) (0.06 * F48), z = std::min (y.size(), (size_t) (0.30 * F48)); for (size_t i = a; i < z; i += 8) c += std::polar ((double) sub[i] * (0.5 - 0.5 * std::cos (2 * pi * (double) (i - a) / (double) (z - a))), -2 * pi * f * (double) i / F48); if (std::abs (c) > bv) { bv = std::abs (c); k.f0 = f; } }
    D e; for (size_t i = 0; i + 960 <= sub.size(); i += 240) { double q = 0; for (size_t j = 0; j < 960; ++j) q += sub[i + j] * sub[i + j]; e.push_back (std::sqrt (q / 960)); } size_t m = (size_t) (std::max_element (e.begin(), e.end()) - e.begin()), z = m; while (z < e.size() && e[z] > e[m] * 0.126) ++z; k.len = (double) (z - m) * 240 / F48;
    const size_t a = (size_t) (0.03 * F48); auto rms = [] (const V& x, double p, double q) { double s = 0; const size_t i0 = (size_t) (p * F48), i1 = std::min (x.size(), (size_t) (q * F48)); for (size_t i = i0; i < i1; ++i) s += x[i] * x[i]; return std::sqrt (s / std::max<double> (1, (double) (i1 - i0))); }; k.punch = pkOf (pu, a); k.crest = k.punch / (rms (pu, 0.08, 0.2) + 1e-4); k.click = pkOf (ck, a); k.clickLen = rms (ck, 0.03, 0.1) / (k.click + 1e-6); k.ok = true; return k;
}
KickPick pickKick (const std::vector<KickInfo>& K, int root, double bpm)
{
    KickPick o; const double L = std::min (0.30, 0.62 * 60 / bpm); double best = 1e9; for (size_t i = 0; i < K.size(); ++i) { const auto& x = K[i]; if (! x.ok || x.sub <= 0.45 || x.len <= 0.09) continue; for (int m = 28; m < 36; ++m) if (const int d = mod (m - root, 12); d == 0 || d == 7) { const double f = 440 * std::pow (2.0, (m - 69) / 12.0), c = std::abs (12 * std::log2 (f / x.f0)) * 0.35 + std::abs (x.len - L) * 9 - 6 * x.sub; if (c < best) { best = c; o.sub = (int) i; o.target = f; } } }
    best = -1e9; for (size_t i = 0; i < K.size(); ++i) if (const auto& x = K[i]; x.ok && (int) i != o.sub) if (const double c = 3.2 * x.punch + 0.05 * std::min (30.0, x.crest) + 1.2 * std::min (0.35, x.mid); c > best) { best = c; o.punch = (int) i; }
    best = -1e9; for (size_t i = 0; i < K.size(); ++i) if (const auto& x = K[i]; x.ok && (int) i != o.sub && (int) i != o.punch) if (const double c = 2.2 * std::min (0.6, x.click) - 6 * x.clickLen; c > best) { best = c; o.click = (int) i; } return o;
}
V layerKick (const V& s0, const V& p0, const V& c0, double f0, double target, double bpm)
{
    const size_t n = (size_t) (0.62 * F48); auto fit = [&] (V x) { const float pk = pkOf (x, x.size()) + 1e-9f; size_t k = 0; while (k < x.size() && std::abs (x[k]) < pk * 0.03f) ++k; k = k > 24 ? k - 24 : 0; x.erase (x.begin(), x.begin() + (long) k); x.resize (n, 0.0f); for (auto& v : x) v /= pk; return x; };
    auto a = band (fit (retune (s0, 12 * std::log2 (target / f0))), 0, 95, F48), b = band (fit (p0), 95, 2200, F48), c = band (fit (c0), 2200, 0, F48); const auto aa = band (a, 60, 170, F48), bb = band (b, 60, 170, F48); const long w = (long) (0.09 * F48); double best = -1e18; long sh = 0; float sg = 1;
    for (long q = -192; q < 192; q += 6) { double v = 0; for (long i = 0; i < w; ++i) if (i - q >= 0) v += aa[(size_t) i] * bb[(size_t) (i - q)]; for (float g : { 1.0f, -1.0f }) if (v * g > best) { best = v * g; sh = q; sg = g; } }
    V bs (n, 0.0f); for (long i = 0; i < (long) n; ++i) if (i - sh >= 0 && i - sh < (long) n) bs[(size_t) i] = b[(size_t) (i - sh)] * sg; const double L = std::min (0.30, 0.62 * 60 / bpm); const float pa = pkOf (a, n) + 1e-9f, pb = pkOf (bs, n) + 1e-9f, pc = pkOf (c, n) + 1e-9f; V y (n);
    for (size_t i = 0; i < n; ++i) { const double t = (double) i / F48; y[i] = (float) std::tanh (1.35 * (a[i] / pa * std::exp (-std::max (0.0, t - L * 0.55) / (L * 0.38)) + bs[i] / pb * std::exp (-t / 0.085) + 0.85 * c[i] / pc * std::exp (-t / 0.018))); } const float py = pkOf (y, n) + 1e-9f; for (size_t i = 0; i < n; ++i) y[i] = y[i] / py * (i + 480 > n ? (float) (n - i) / 480.0f : 1.0f); return y;
}

double kickCents (const V& y, double hz)
{
    const auto s = band (y, 25, 95, F48); const size_t a = (size_t) (0.05 * F48), e = std::min (s.size(), (size_t) (0.28 * F48)); if (e < a + 2400) return 0; double best = -1, at = 0;
    for (double c = -200; c <= 200; c += 1) { const double f = hz * std::pow (2.0, c / 1200); std::complex<double> z = 0; for (size_t i = a; i < e; i += 8) z += std::polar ((double) s[i] * (0.5 - 0.5 * std::cos (2 * pi * (double) (i - a) / (double) (e - a))), -2 * pi * f * (double) i / F48); if (std::abs (z) > best) { best = std::abs (z); at = c; } }
    return at;
}
V tunedKick (const V& s, const V& p, const V& c, double f0, double target, double bpm, double* cents)
{
    // (2026-12-26, ideas-B 5) a sub that slides was up to 46 cents off its note: what comes out is measured and the sub moved by the rest, up to four times
    V best; double off = 1e9, f = f0;
    for (int i = 0; i < 4; ++i) { auto y = layerKick (s, p, c, f, target, bpm); const double d = kickCents (y, target); if (std::abs (d) < std::abs (off)) { off = d; best = std::move (y); } if (std::abs (d) <= 3) break; f *= std::pow (2.0, d / 1200); }
    if (cents != nullptr) *cents = off; return best;
}
}
