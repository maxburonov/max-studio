#include "maxdsp/Synth.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

namespace maxdsp::synth
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr int N = 2048, F = 16, LV = 11, T = 10, CTL = 16;

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float fastTanh (float x)   // smooth, bounded, no libm call
{
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2) * (std::fabs (x) < 3.0f ? 1.0f : 0.0f) + (x >= 3.0f ? 1.0f : (x <= -3.0f ? -1.0f : 0.0f));
}
inline uint32_t xorshift (uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline float rnd01 (uint32_t& s) { return (xorshift (s) & 0xFFFFFF) / 16777216.0f; }
inline float rndBi (uint32_t& s) { return rnd01 (s) * 2.0f - 1.0f; }
inline double semiToRatio (double st) { return std::exp2 (st / 12.0); }

// ---------------------------------------------------------------------------------------------------------------- tables
const char* kTableNames[T] = { "Warm Saw", "Pulse Morph", "Sine to Saw", "Glass Bell", "Vowel Choir", "Organ Drawbars",
                               "Square to Triangle", "Formant Buzz", "Phase Cloud", "Sync Sweep" };

void fft (std::vector<std::complex<double>>& a)   // in place, positive exponent, no scaling
{
    const int n = (int) a.size();
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * kPi / len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (int i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (int k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl;
            }
        }
    }
}

double hashPhase (int k, int seed) { uint32_t s = (uint32_t) (k * 2654435761u + seed * 97u + 12345u); xorshift (s); xorshift (s); return (s & 0xFFFF) / 65536.0 * 2.0 * kPi; }

// sin-series a and cos-series b of harmonic k for table t at morph m (0..1)
void harmonic (int t, double m, int k, double& a, double& b)
{
    const double kk = (double) k; a = 0.0; b = 0.0;
    switch (t)
    {
        case 0: { const double dark = 0.10 * (1.0 - m) + 0.012; a = (1.0 / kk) * std::exp (-kk * dark) * (0.55 + 0.45 * m); break; }              // warm saw, opens with m
        case 1: { const double w = 0.5 - 0.44 * m; a = std::sin (kk * kPi * w) / (kPi * kk); b = -std::cos (kk * kPi * w) / (kPi * kk) + 1.0 / (kPi * kk); break; }   // pulse of width w (DC removed)
        case 2: a = (1.0 - m) * (k == 1 ? 1.0 : 0.0) + m * (1.0 / kk); break;
        case 3: { const double k0 = 2.0 + 10.0 * m; a = (1.0 / std::pow (kk, 1.15)) * (0.18 + std::exp (-0.5 * (kk - k0) * (kk - k0) / 2.0)); break; }
        case 4:   // vowels a-e-i-o-u morph: three formant bumps over a soft saw, fundamental assumed ~ 140 Hz
        {
            static const double fm[5][3] = { { 700, 1100, 2600 }, { 450, 1900, 2600 }, { 300, 2300, 3000 }, { 450, 800, 2500 }, { 320, 850, 2400 } };
            const double pos = m * 4.0; const int i0 = std::min (3, (int) pos); const double f = pos - i0;
            double g = 0.0;
            for (int q = 0; q < 3; ++q)
            {
                const double fc = fm[i0][q] * (1.0 - f) + fm[i0 + 1][q] * f, hk = kk * 140.0;
                g += (q == 0 ? 1.0 : q == 1 ? 0.55 : 0.28) * std::exp (-0.5 * std::pow ((hk - fc) / (fc * 0.12 + 40.0), 2.0));
            }
            a = (0.06 + g) / std::pow (kk, 0.55) * std::exp (-kk * 0.01); break;
        }
        case 5: { static const int hb[6] = { 1, 2, 3, 4, 6, 8 }; for (int q = 0; q < 6; ++q) if (k == hb[q]) a = (q < 2 ? 1.0 : 0.25 + 0.75 * m) * (q == 0 ? 1.0 : 0.6); break; }
        case 6: { if (k & 1) { const double sgn = ((k / 2) & 1) ? -1.0 : 1.0; a = sgn * ((1.0 - m) / kk + m / (kk * kk)); } break; }
        case 7: { const double ph = 0.5 + 5.0 * m; a = (1.0 / kk) * (1.0 + std::cos (kk * ph)) * 0.6 * std::exp (-kk * 0.01); break; }
        case 8: { const double ph = hashPhase (k, 3) * m; a = std::cos (ph) / std::pow (kk, 0.95); b = std::sin (ph) / std::pow (kk, 0.95); a *= std::exp (-kk * 0.01); b *= std::exp (-kk * 0.01); break; }
        case 9: { a = (1.0 / kk) * (1.0 + 0.7 * std::sin (kk * m * 4.0)) * std::exp (-kk * 0.006); break; }
        default: break;
    }
}

struct Bank
{
    std::vector<float> data;   // [T][F][LV][N + 2]
    static Bank& get() { static Bank b; return b; }
    const float* at (int t, int f, int l) const { return &data[(((size_t) t * F + f) * LV + l) * (N + 2)]; }
private:
    Bank()
    {
        data.assign ((size_t) T * F * LV * (N + 2), 0.0f);
        std::vector<std::complex<double>> spec (N);
        for (int t = 0; t < T; ++t)
            for (int f = 0; f < F; ++f)
            {
                const double m = f / (double) (F - 1);
                double gain = 1.0;
                for (int l = 0; l < LV; ++l)
                {
                    const int hmax = std::max (1, (N / 2 - 1) >> l);
                    std::fill (spec.begin(), spec.end(), std::complex<double> (0, 0));
                    for (int k = 1; k <= hmax; ++k)
                    {
                        double a, b; harmonic (t, m, k, a, b);
                        // very top of each level rolled off so the cut is smooth, never a brick
                        const double roll = k > hmax * 0.8 ? 0.5 * (1.0 + std::cos (kPi * (k - hmax * 0.8) / (hmax * 0.2 + 1e-9))) : 1.0;
                        const std::complex<double> c (b * roll * 0.5, -a * roll * 0.5);
                        spec[k] = c; spec[N - k] = std::conj (c);
                    }
                    fft (spec);
                    float* dst = &data[(((size_t) t * F + f) * LV + l) * (N + 2)];
                    if (l == 0)
                    {
                        double ss = 0; for (int i = 0; i < N; ++i) ss += spec[i].real() * spec[i].real();
                        const double rms = std::sqrt (ss / N); gain = rms > 1e-9 ? 0.25 / rms : 0.0;
                    }
                    for (int i = 0; i < N; ++i) dst[i] = (float) (spec[i].real() * gain);
                    dst[N] = dst[0]; dst[N + 1] = dst[1];
                }
            }
    }
};

// ---------------------------------------------------------------------------------------------------------------- DSP bits
struct Env
{
    enum Stage { idle, attack, decay, sustain, release } st = idle;
    float v = 0.0f;
    void on() { st = attack; }
    void off() { if (st != idle) st = release; }
    float tick (const EnvParams& p, float sr, float timeScale, bool fast)
    {
        switch (st)
        {
            case attack: { const float t = std::max (0.0008f, p.a * timeScale); v += (1.25f - v) * (1.0f - std::exp (-1.0f / (t * sr * 0.45f))); if (v >= 1.0f) { v = 1.0f; st = decay; } break; }
            case decay: { const float t = std::max (0.002f, p.d * timeScale); v += (p.s - v) * (1.0f - std::exp (-4.6f / (t * sr))); if (std::fabs (v - p.s) < 1e-4f) { v = p.s; st = sustain; } break; }
            case sustain: v = p.s; break;
            case release: { const float t = fast ? 0.006f : std::max (0.003f, p.r * timeScale); v -= v * (1.0f - std::exp (-4.6f / (t * sr))); if (v < 1e-5f) { v = 0.0f; st = idle; } break; }
            default: break;
        }
        return v;
    }
};

struct Ladder   // zero-delay-feedback 4 pole, tanh at the input, two sub-steps per sample
{
    float s[4] {};
    float y1 = 0, y2 = 0, y3 = 0, y4 = 0;
    void reset() { std::fill (std::begin (s), std::end (s), 0.0f); y1 = y2 = y3 = y4 = 0; }
    inline float stage (float x, float G, float& st) { const float v = (x - st) * G; const float y = v + st; st = y + v; return y; }
    float run (float in, float G, float k, float drive, int tap)
    {
        const float G2 = G * G, G3 = G2 * G, G4 = G2 * G2;
        const float S = G3 * s[0] + G2 * s[1] + G * s[2] + s[3];
        float u = (in - k * S) / (1.0f + k * G4);
        u = fastTanh (u * (1.0f + 2.0f * drive)) / (1.0f + 2.0f * drive * 0.5f);
        y1 = stage (u, G, s[0]); y2 = stage (y1, G, s[1]); y3 = stage (y2, G, s[2]); y4 = stage (y3, G, s[3]);
        return tap == 2 ? y2 : y4;
    }
};

// saturation curves between the filters; run on two sub-steps (the mid point and the sample) to keep the fold-back down
inline float satShape (float x, int curve, float amt)
{
    const float g = 1.0f + amt * (curve == 4 ? 3.0f : 6.0f), y = x * g, comp = 1.0f / (1.0f + amt * 1.6f);
    switch (curve)
    {
        case 1: return y / (1.0f + std::fabs (y)) * comp * 1.6f;
        case 2: return fastTanh (y) * comp;
        case 3: { const float c = clampf (y, -1.5f, 1.5f); return (c - c * c * c * (4.0f / 27.0f)) * comp; }
        case 4: return std::sin (clampf (y, -6.0f, 6.0f) * 1.5707963f) * comp;
        default: return x;
    }
}
inline float satRun (float x, float& prev, int curve, float amt) { const float y = 0.5f * (satShape (0.5f * (x + prev), curve, amt) + satShape (x, curve, amt)); prev = x; return y; }

struct Svf
{
    float ic1 = 0, ic2 = 0;
    void reset() { ic1 = ic2 = 0; }
    // returns low, band, high
    void run (float x, float g, float k, float& lo, float& bd, float& hi)
    {
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        lo = v2; bd = v1; hi = x - k * v1 - v2;
    }
};

struct Lfo
{
    float ph = 0; float held = 0; float fadeT = 0; uint32_t seed = 1;
    float tick (const LfoParams& p, float rate, float dt)
    {
        const float prev = ph; ph += rate * dt; if (ph >= 1.0f) ph -= std::floor (ph);
        float v = 0;
        switch (p.shape)
        {
            case 0: v = std::sin (2.0f * (float) kPi * ph); break;
            case 1: v = 4.0f * std::fabs (ph - 0.5f) - 1.0f; break;
            case 2: v = 2.0f * ph - 1.0f; break;
            case 3: v = ph < 0.5f ? 1.0f : -1.0f; break;
            default: if (ph < prev) held = rndBi (seed); v = held; break;
        }
        fadeT += dt;
        const float f = p.fade > 0.001f ? clampf (fadeT / p.fade, 0.0f, 1.0f) : 1.0f;
        return v * p.depth * f;
    }
};

// ---------------------------------------------------------------------------------------------------------------- the voice
struct Ctx
{
    float sr = 44100.0f; const Patch* p = nullptr; const Bank* bank = nullptr;
    float bend = 0, modwheel = 0, aftertouch = 0; float macro[kMacros] {}; double bpm = 120.0;
};

struct Voice
{
    bool active = false, held = false, sustained = false, fast = false;
    int note = 60; float vel = 0.8f; uint64_t age = 0;
    double ph[2][kMaxUnison] {}; double subPh = 0, breathPh = 0;
    float driftA[2] {}, driftT[2] {}, driftV = 0;
    float curNote = 60.0f, targetNote = 60.0f;
    float tuneOff = 0, cutOff = 1, timeScale = 1, ampOff = 1; float rndSrc = 0;
    Env amp, env2; Lfo lfo1, lfo2;
    Ladder ladL, ladR; Svf svfL, svfR, f2L, f2R; float satPL = 0, satPR = 0, satDL = 0, satDR = 0, punchV = 0; Svf airA, airB, airC; float airLp = 0;
    uint32_t seed = 1;
    float lfo1v = 0, lfo2v = 0, fallV = 0;

    void start (const Ctx& c, int n, float v, bool legato, uint32_t sd)
    {
        const Patch& p = *c.p;
        seed = sd * 747796405u + 2891336453u; if (!seed) seed = 1;
        note = n; vel = v; age = 0; fast = false; held = true; sustained = false; fallV = 0;
        targetNote = (float) n;
        const bool wasActive = active;
        if (!(legato && wasActive)) { if (p.glide <= 0.0005f || !wasActive) curNote = (float) n; }
        else {}
        tuneOff = rndBi (seed) * p.analog * 3.0f;
        cutOff = 1.0f + rndBi (seed) * p.analog * 0.03f;
        timeScale = 1.0f + rndBi (seed) * p.analog * 0.05f;
        ampOff = 1.0f + rndBi (seed) * p.analog * 0.03f;
        rndSrc = rndBi (seed);
        if (!(legato && wasActive))
        {
            for (auto& o : ph) for (int u = 0; u < kMaxUnison; ++u) o[u] = rnd01 (seed);
            if (p.a.phase >= 0) for (auto& x : ph[0]) x = p.a.phase;
            if (p.b.phase >= 0) for (auto& x : ph[1]) x = p.b.phase;
            subPh = 0; breathPh = rnd01 (seed);
            amp = Env(); env2 = Env(); amp.on(); env2.on();
            lfo1.ph = rnd01 (seed) * (p.lfo1.sync ? 0.0f : 1.0f); lfo1.fadeT = 0; lfo1.seed = seed ^ 0x9e3779b9u;
            lfo2.ph = rnd01 (seed) * (p.lfo2.sync ? 0.0f : 1.0f); lfo2.fadeT = 0; lfo2.seed = seed ^ 0x85ebca6bu;
            ladL.reset(); ladR.reset(); svfL.reset(); svfR.reset(); f2L.reset(); f2R.reset(); satPL = satPR = 0; satDL = satDR = 0; punchV = 1.0f; airA.reset(); airB.reset(); airC.reset();
        }
        else if (amp.st == Env::release) { amp.on(); env2.on(); }
        active = true;
    }
    void release() { held = false; amp.off(); env2.off(); }

    static float divBeats (int d) { switch (d) { case 1: return 1.0f; case 2: return 0.5f; case 3: return 0.25f; case 4: return 2.0f; case 5: return 4.0f; default: return 0.0f; } }

    // adds into L / R, returns false when the voice has finished
    void render (const Ctx& c, float* L, float* R, int n)
    {
        const Patch& p = *c.p; const float sr = c.sr, dt = 1.0f / sr;
        float* outL = L; float* outR = R;
        int done = 0;
        while (done < n)
        {
            const int blk = std::min (CTL, n - done);
            // ---------------------------------------------------------------- control block
            const float cdt = blk * dt;
            if (p.glide > 0.0005f) curNote += (targetNote - curNote) * (1.0f - std::exp (-cdt / std::max (0.001f, p.glide * 0.35f))); else curNote = targetNote;
            // analog drift: smoothed random walks, a few cents, never still
            for (int i = 0; i < 2; ++i)
            {
                driftT[i] -= cdt; if (driftT[i] <= 0) { driftV = rndBi (seed); driftA[i] = driftV; driftT[i] = 0.4f + rnd01 (seed) * 1.6f; }
            }
            float lr1 = p.lfo1.rate, lr2 = p.lfo2.rate;
            if (const float b = divBeats (p.lfo1.sync); b > 0) lr1 = (float) (c.bpm / 60.0) / b;
            if (const float b = divBeats (p.lfo2.sync); b > 0) lr2 = (float) (c.bpm / 60.0) / b;
            if (!held) fallV += (1.0f - fallV) * (1.0f - std::exp (-cdt / 0.2f));     // Src::Fall: 0 while the key is down, then 0 -> 1 (the end-of-note drop of a flute)
            const float e2 = env2.v;
            // sources
            float src[(int) Src::Count] {};
            src[(int) Src::Env2] = e2; src[(int) Src::Velocity] = vel; src[(int) Src::ModWheel] = c.modwheel; src[(int) Src::Aftertouch] = c.aftertouch;
            src[(int) Src::Key] = (note - 60) / 36.0f; for (int i = 0; i < kMacros; ++i) src[(int) Src::Macro1 + i] = c.macro[i]; src[(int) Src::Random] = rndSrc; src[(int) Src::Fall] = fallV;
            // the lfo rates may themselves be modulated: first pass without lfo sources
            float mod[(int) Dst::Count] {};
            auto sum = [&] { std::fill (std::begin (mod), std::end (mod), 0.0f); for (const auto& s : p.matrix) if (s.src != Src::None && s.dst != Dst::None) mod[(int) s.dst] += src[(int) s.src] * s.amount; };
            sum();
            lfo1v = lfo1.tick (p.lfo1, lr1 * std::exp2 (mod[(int) Dst::Lfo1Rate] * 2.0f), cdt);
            lfo2v = lfo2.tick (p.lfo2, lr2 * std::exp2 (mod[(int) Dst::Lfo2Rate] * 2.0f), cdt);
            src[(int) Src::Lfo1] = lfo1v; src[(int) Src::Lfo2] = lfo2v;
            sum();

            const float bendSt = c.bend * p.bend;
            const float baseSt = curNote + bendSt + tuneOff / 100.0f;
            const float driftCents = p.analog * 6.0f;
            // oscillator increments
            float incs[2][kMaxUnison]; float lvl[2][kMaxUnison]; float panL[2][kMaxUnison], panR[2][kMaxUnison]; int nu[2]; int mip[2]; float posv[2]; float oscLvl[2]; bool oscOn[2];
            const OscParams* op[2] = { &p.a, &p.b };
            for (int o = 0; o < 2; ++o)
            {
                const OscParams& q = *op[o]; oscOn[o] = q.on && q.level > 0.0001f;
                nu[o] = std::clamp (q.unison, 1, kMaxUnison);
                const float pm = mod[(int) (o == 0 ? Dst::PitchA : Dst::PitchB)] * 24.0f;
                const float dm = mod[(int) (o == 0 ? Dst::DetuneA : Dst::DetuneB)] * 50.0f;
                const float det = std::max (0.0f, q.detune + dm);
                posv[o] = clampf (q.pos + mod[(int) (o == 0 ? Dst::PosA : Dst::PosB)], 0.0f, 1.0f);
                oscLvl[o] = q.level * (o == 0 ? 1.0f : 1.0f);
                float maxF = 20.0f;
                for (int u = 0; u < nu[o]; ++u)
                {
                    const float x = nu[o] > 1 ? (u / (float) (nu[o] - 1)) * 2.0f - 1.0f : 0.0f;
                    const float dr = driftA[o] * driftCents * (0.6f + 0.4f * std::fabs (x)) * 0.01f;
                    const double st = baseSt + q.oct * 12 + (q.fine + x * det) / 100.0 + pm + dr + (u * 0.37f - 0.5f) * p.analog * 0.02f;
                    const double f = 440.0 * semiToRatio (st - 69.0);
                    incs[o][u] = (float) (f / sr); maxF = std::max (maxF, (float) f);
                    const float pan = nu[o] > 1 ? x * q.spread : 0.0f;
                    panL[o][u] = std::sqrt (0.5f * (1.0f - pan)); panR[o][u] = std::sqrt (0.5f * (1.0f + pan));
                    lvl[o][u] = 1.0f / std::sqrt ((float) nu[o]);
                }
                mip[o] = std::clamp ((int) std::ceil (std::log2 (std::max (1.0f, maxF * 1.08f * (N / 2) / (sr * 0.5f)))), 0, LV - 1);
            }
            // filter
            const FilterParams& fp = p.filter;
            float cut = fp.cutoff * std::exp2 (fp.env * 7.0f * e2 + mod[(int) Dst::Cutoff] * 5.0f + fp.key * (note - 60) / 12.0f) * cutOff;
            cut = clampf (cut, 18.0f, sr * 0.45f);
            const float reso = clampf (fp.reso + mod[(int) Dst::Reso] * 0.5f, 0.0f, 1.0f);
            const float drv = clampf (fp.drive + mod[(int) Dst::Drive], 0.0f, 1.0f);
            const float g = std::tan ((float) kPi * cut / (sr * 2.0f));      // two sub-steps: the filter runs at twice the rate
            const float G = g / (1.0f + g), kk = reso * 3.85f;
            const float svfk = 2.0f - 1.95f * reso;
            const float sg = std::tan ((float) kPi * cut / sr);
            const Filter2Params& f2 = p.filter2; const bool split = f2.on && f2.routing == 2;
            const float g2 = std::tan ((float) kPi * clampf (cut * std::exp2 (f2.offset), 18.0f, sr * 0.45f) / sr), k2 = 2.0f - 1.95f * clampf (f2.reso, 0.0f, 1.0f);
            const float w1 = std::min (1.0f, 1.0f - f2.balance), w2 = std::min (1.0f, 1.0f + f2.balance);
            const float punchC = std::exp (-1.0f / (0.012f * sr));
            // amp / pan / sub / noise / air
            const float ampMod = 1.0f + mod[(int) Dst::Amp];
            const float panMod = clampf (mod[(int) Dst::Pan], -1.0f, 1.0f);
            const float subLv = clampf (p.sub + mod[(int) Dst::Sub], 0.0f, 1.5f), noiseLv = clampf (p.noise + mod[(int) Dst::Noise], 0.0f, 4.0f);
            const float airMod = mod[(int) Dst::Air];
            const double fBreath = 440.0 * semiToRatio (baseSt + p.breath.oct * 12 - 69.0 + driftA[0] * driftCents * 0.01f + mod[(int) Dst::PitchA] * 24.0f);
            const float bInc = (float) (fBreath / sr), subInc = (float) (440.0 * semiToRatio (baseSt - 12 - 69.0) / sr);
            const float aG1 = std::tan ((float) kPi * std::min ((float) fBreath, sr * 0.45f) / sr);
            const float aG2 = std::tan ((float) kPi * std::min ((float) fBreath * 2.0f, sr * 0.45f) / sr);
            const float aG3 = std::tan ((float) kPi * std::min ((float) fBreath * 3.0f, sr * 0.45f) / sr);
            const float aK = 2.0f / (4.0f + p.breath.focus * 90.0f);   // k of the state-variable filter (1/Q)
            const float aBw = (float) fBreath * aK;                                      // band width in Hz
            const float aN1 = std::sqrt (sr * 0.5f / std::max (20.0f, aBw * 1.57f)), aN2 = std::sqrt (sr * 0.5f / std::max (20.0f, aBw * 2.0f * 1.57f)), aN3 = std::sqrt (sr * 0.5f / std::max (20.0f, aBw * 3.0f * 1.57f));
            // harmonic profile measured on a real shakuhachi sample (mean over its sustained parts, dB re the fundamental); tone 0.4 = as measured,
            // lower = purer, higher = brighter (the whole curve scaled), tone 0 = a pure sine
            float bh[8]; float tonalRms = 0; { static const float prof[8] = { 0.0f, -15.0f, -25.0f, -38.0f, -40.0f, -45.0f, -46.0f, -48.0f }; const float sc = p.breath.tone < 0.02f ? 1000.0f : 0.4f / p.breath.tone; float ss = 0; for (int k = 0; k < 8; ++k) { bh[k] = std::pow (10.0f, prof[k] * sc / 20.0f); ss += bh[k] * bh[k]; } tonalRms = 0.55f * std::sqrt (0.5f * ss); }

            for (int i = 0; i < blk; ++i)
            {
                const float ae = amp.tick (p.amp, sr, timeScale, fast); env2.tick (p.env2, sr, timeScale, fast);
                if (amp.st == Env::idle) { active = false; return; }
                float sl = 0, sr_ = 0, xl = 0, xr = 0;   // x: the second bus (split routing)
                for (int o = 0; o < 2; ++o)
                {
                    if (!oscOn[o]) continue;
                    const float fpos = posv[o] * (F - 1); const int f0 = std::min (F - 2, (int) fpos); const float ff = fpos - f0;
                    const float* t0 = c.bank->at (p.a.table * (o == 0) + p.b.table * (o == 1), f0, mip[o]);
                    const float* t1 = c.bank->at (p.a.table * (o == 0) + p.b.table * (o == 1), f0 + 1, mip[o]);
                    for (int u = 0; u < nu[o]; ++u)
                    {
                        double& ph_ = ph[o][u]; ph_ += incs[o][u]; if (ph_ >= 1.0) ph_ -= 1.0;
                        const float pos = (float) ph_ * N; const int ix = (int) pos; const float fr = pos - ix;
                        const float a0 = t0[ix] + (t0[ix + 1] - t0[ix]) * fr, a1 = t1[ix] + (t1[ix + 1] - t1[ix]) * fr;
                        const float s = (a0 + (a1 - a0) * ff) * lvl[o][u] * oscLvl[o];
                        if (split && o == 1) { xl += s * panL[o][u]; xr += s * panR[o][u]; } else { sl += s * panL[o][u]; sr_ += s * panR[o][u]; }
                    }
                }
                if (p.breath.on && p.breath.level > 0.0001f)
                {
                    // a flute is a tone first: harmonics falling away, the breath noise a few steps under it, gathered round the partials
                    breathPh += bInc; if (breathPh >= 1.0) breathPh -= 1.0;
                    const float th = (float) (breathPh * 2.0 * kPi), c1 = std::cos (th), s1 = std::sin (th);
                    float sk1 = 0, sk = s1, tonal = 0;
                    for (int k = 1; k <= 8; ++k) { tonal += bh[k - 1] * sk; const float nx = 2.0f * c1 * sk - sk1; sk1 = sk; sk = nx; }
                    const float nz = rndBi (seed);
                    float lo, bd, hi;
                    airA.run (nz, aG1, aK, lo, bd, hi); float acc = bd * aK * aN1;
                    airB.run (nz, aG2, aK, lo, bd, hi); acc += bd * aK * aN2 * 0.55f;
                    airC.run (nz, aG3, aK, lo, bd, hi); acc += bd * aK * aN3 * 0.3f;
                    airLp += 0.30f * (nz - airLp);                                       // broad hiss, soft
                    const float air = clampf (p.breath.air + airMod, 0.0f, 4.0f);
                    const float unit = tonalRms * air * 0.12f / 0.577f;
                    const float b = (tonal * 0.55f + unit * (acc * (0.35f + 0.65f * p.breath.focus) + airLp * (1.0f - p.breath.focus) * 1.3f)) * p.breath.level;
                    sl += b; sr_ += b;
                }
                if (subLv > 0.0001f)
                {
                    subPh += subInc; if (subPh >= 1.0) subPh -= 1.0;
                    const float sp = (float) subPh;
                    const float s = (p.subWave == 0 ? std::sin (2.0f * (float) kPi * sp) : 4.0f * std::fabs (sp - 0.5f) - 1.0f) * subLv * 0.5f;
                    sl += s; sr_ += s;
                }
                if (noiseLv > 0.0001f) { const float nz = rndBi (seed) * noiseLv * 0.25f; airLp += 0.0f; const float nz2 = rndBi (seed) * noiseLv * 0.25f; if (split) { xl += nz; xr += nz2; } else { sl += nz; sr_ += nz2; } }
                // soft saturation before the filter: the analog part, bounded, mostly even-order at low levels
                const float sat = 0.4f + drv * 1.2f + p.analog * 0.25f;
                sl = fastTanh (sl * sat) / sat * (1.0f - 0.0f); sr_ = fastTanh (sr_ * sat) / sat;
                if (split) { xl = fastTanh (xl * sat) / sat; xr = fastTanh (xr * sat) / sat; }
                const float preL = sl, preR = sr_;
                if (fp.on)
                {
                    if (fp.type <= 1)
                    {
                        const int tap = fp.type == 0 ? 4 : 2;
                        // two sub-steps with linear interpolation of the input
                        const float pl = ladL.y4 * 0, pr = ladR.y4 * 0; (void) pl; (void) pr;
                        float a1 = ladL.run (sl, G, kk, drv, tap), a2 = ladL.run (sl, G, kk, drv, tap);
                        float b1 = ladR.run (sr_, G, kk, drv, tap), b2 = ladR.run (sr_, G, kk, drv, tap);
                        sl = 0.5f * (a1 + a2) * (1.0f + 0.35f * reso); sr_ = 0.5f * (b1 + b2) * (1.0f + 0.35f * reso);
                    }
                    else
                    {
                        float lo, bd, hi, lo2, bd2, hi2;
                        svfL.run (sl, sg, svfk, lo, bd, hi); svfR.run (sr_, sg, svfk, lo2, bd2, hi2);
                        if (fp.type == 2) { sl = hi; sr_ = hi2; } else { sl = bd * svfk; sr_ = bd2 * svfk; }
                    }
                }
                if (fp.satCurve > 0) { sl = satRun (sl, satPL, fp.satCurve, fp.satAmt); sr_ = satRun (sr_, satPR, fp.satCurve, fp.satAmt); satDL += 0.0007f * (sl - satDL); satDR += 0.0007f * (sr_ - satDR); sl -= satDL; sr_ -= satDR; }   // a curve on a lopsided wave leaves DC: taken out (about 5 Hz)
                if (f2.on)
                {
                    float lo, bd, hi;
                    const float inL = f2.routing == 0 ? sl : (split ? xl : preL), inR = f2.routing == 0 ? sr_ : (split ? xr : preR);
                    f2L.run (inL, g2, k2, lo, bd, hi); const float yl = f2.type == 0 ? lo : f2.type == 1 ? hi : f2.type == 2 ? bd * k2 : lo + hi;
                    f2R.run (inR, g2, k2, lo, bd, hi); const float yr = f2.type == 0 ? lo : f2.type == 1 ? hi : f2.type == 2 ? bd * k2 : lo + hi;
                    if (f2.routing == 0) { const float m = clampf (1.0f + f2.balance, 0.0f, 1.0f); sl += (yl - sl) * m; sr_ += (yr - sr_) * m; }   // serial: balance < 0 fades filter 2 out
                    else { sl = sl * w1 + yl * w2; sr_ = sr_ * w1 + yr * w2; }
                }
                punchV *= punchC;
                const float vg = (0.25f + 0.75f * vel * vel + 0.0f) * ae * ampOff * std::max (0.0f, ampMod) * (1.0f + p.punch * 1.5f * punchV);
                sl *= vg; sr_ *= vg;
                if (panMod != 0.0f) { const float pl = std::sqrt (0.5f * (1.0f - panMod)) * 1.414f, pr = std::sqrt (0.5f * (1.0f + panMod)) * 1.414f; sl *= pl; sr_ *= pr; }
                outL[done + i] += sl; outR[done + i] += sr_;
            }
            done += blk; age += blk;
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------- effects
struct Delay1 { std::vector<float> buf; int w = 0; void init (int n) { buf.assign ((size_t) n, 0.0f); w = 0; }
    inline void push (float x) { buf[(size_t) w] = x; if (++w >= (int) buf.size()) w = 0; }
    inline float tap (float d) const { float r = (float) w - d; const int n = (int) buf.size(); while (r < 0) r += n; const int i = (int) r; const float f = r - i; const float a = buf[(size_t) i % n], b = buf[(size_t) (i + 1) % n]; return a + (b - a) * f; } };

struct Fx
{
    float sr = 44100;
    // drive
    float dcL = 0, dcR = 0;
    // chorus
    Delay1 chL, chR; float chPh = 0;
    // delay
    Delay1 dl, dr; float dlp[2] {};
    // reverb
    static constexpr int NL = 8;
    Delay1 rv[NL]; int rvLen[NL] {}; float rvLp[NL] {}; Delay1 apA[2], apB[2]; Delay1 pre; float tiltL = 0, tiltR = 0, outLp[2] {}, bstA[2] {}, bstB[2] {}; Svf lcL, lcR;
    void prepare (float s)
    {
        sr = s; chL.init ((int) (0.05f * s)); chR.init ((int) (0.05f * s)); dl.init ((int) (2.6f * s)); dr.init ((int) (2.6f * s)); pre.init ((int) (0.12f * s));
        static const int base[NL] = { 1087, 1283, 1511, 1699, 1949, 2203, 2459, 2707 };
        for (int i = 0; i < NL; ++i) { rvLen[i] = (int) (base[i] * s / 44100.0f * 1.6f); rv[i].init (rvLen[i] * 2 + 8); rvLp[i] = 0; }
        for (int i = 0; i < 2; ++i) { apA[i].init ((int) (0.0057f * s) + 8 + i * 17); apB[i].init ((int) (0.0043f * s) + 8 + i * 23); }
        reset();
    }
    void reset() { chPh = 0; dcL = dcR = 0; dlp[0] = dlp[1] = 0; tiltL = tiltR = 0; outLp[0] = outLp[1] = 0; bstA[0] = bstA[1] = bstB[0] = bstB[1] = 0; lcL.reset(); lcR.reset();
        for (auto* d : { &chL, &chR, &dl, &dr, &pre }) std::fill (d->buf.begin(), d->buf.end(), 0.0f);
        for (auto& d : rv) std::fill (d.buf.begin(), d.buf.end(), 0.0f); for (auto& d : apA) std::fill (d.buf.begin(), d.buf.end(), 0.0f); for (auto& d : apB) std::fill (d.buf.begin(), d.buf.end(), 0.0f);
        for (auto& x : rvLp) x = 0; }

    void process (const FxParams& p, double bpm, float* L, float* R, int n)
    {
        const float dryW = 1.0f;
        // drive: tube-like, asymmetric, level-compensated
        if (p.drive > 0.001f)
        {
            const float g = 1.0f + p.drive * 5.0f, comp = 1.0f / std::sqrt (g);
            for (int i = 0; i < n; ++i)
            {
                float l = fastTanh (L[i] * g + 0.12f * p.drive * L[i] * L[i] * g) * comp, r = fastTanh (R[i] * g + 0.12f * p.drive * R[i] * R[i] * g) * comp;
                dcL += 0.0009f * (l - dcL); dcR += 0.0009f * (r - dcR);
                L[i] = l - dcL; R[i] = r - dcR;
            }
        }
        // ensemble chorus
        if (p.chorus > 0.001f)
        {
            const float rate = 0.15f + p.chorusRate * 1.6f, depth = (0.8f + p.chorusDepth * 4.0f) * 0.001f * sr, base = 0.012f * sr;
            for (int i = 0; i < n; ++i)
            {
                chL.push (L[i] * 0.7f + R[i] * 0.3f); chR.push (R[i] * 0.7f + L[i] * 0.3f);
                chPh += rate / sr; if (chPh >= 1.0f) chPh -= 1.0f;
                float wl = 0, wr = 0;
                for (int v = 0; v < 3; ++v)
                {
                    const float ph = chPh + v / 3.0f; const float m = std::sin (2.0f * (float) kPi * ph) + 0.35f * std::sin (4.0f * (float) kPi * ph + v);
                    const float d = base * (0.85f + 0.15f * v) + depth * m;
                    const float a = chL.tap (d), b = chR.tap (d * 1.07f + 3.0f);
                    wl += a * (v == 0 ? 1.0f : v == 1 ? 0.5f : 0.15f) + b * (v == 2 ? 0.8f : v == 1 ? 0.3f : 0.1f);
                    wr += b * (v == 0 ? 1.0f : v == 1 ? 0.5f : 0.15f) + a * (v == 2 ? 0.8f : v == 1 ? 0.3f : 0.1f);
                }
                const float w = p.chorus * 0.55f;
                L[i] = L[i] * (1.0f - w * 0.35f) + wl * w * 0.55f; R[i] = R[i] * (1.0f - w * 0.35f) + wr * w * 0.55f;
            }
        }
        // ping-pong delay
        if (p.delay > 0.001f)
        {
            float ms = p.delayMs;
            if (p.delaySync > 0) { const double beat = 60000.0 / std::max (30.0, bpm); ms = (float) (p.delaySync == 1 ? beat : p.delaySync == 2 ? beat * 0.5 : p.delaySync == 3 ? beat * 0.75 : beat * 0.25); }
            const float d = clampf (ms * 0.001f * sr, 8.0f, 2.5f * sr);
            const float lpc = 0.08f + p.delayTone * 0.75f, fb = clampf (p.delayFb, 0.0f, 0.92f);
            for (int i = 0; i < n; ++i)
            {
                const float a = dl.tap (d), b = dr.tap (d);
                dlp[0] += lpc * (a - dlp[0]); dlp[1] += lpc * (b - dlp[1]);
                dl.push ((L[i] + R[i]) * 0.5f + dlp[1] * fb); dr.push (dlp[0] * fb);
                L[i] += a * p.delay * 0.8f; R[i] += b * p.delay * 0.8f;
            }
        }
        // FDN reverb (8 lines, Householder), damped, with input diffusion and a soft top
        if (p.reverb > 0.001f)
        {
            const float size = 0.35f + p.reverbSize * 1.4f;
            const float t60 = 0.3f + p.reverbSize * p.reverbSize * 9.0f;
            const float damp = 0.12f + (1.0f - p.reverbDamp) * 0.7f;
            const float preS = p.reverbPre * 0.1f * sr;
            float fbG[NL]; for (int k = 0; k < NL; ++k) fbG[k] = std::pow (10.0f, -3.0f * (rvLen[k] * size) / (sr * t60));
            for (int i = 0; i < n; ++i)
            {
                pre.push ((L[i] + R[i]) * 0.5f);
                float x = preS > 1.0f ? pre.tap (preS) : (L[i] + R[i]) * 0.5f;
                float y = x;
                for (int s2 = 0; s2 < 2; ++s2) { const float d = apA[s2].tap ((float) apA[s2].buf.size() - 2.0f); const float v = y - 0.6f * d; apA[s2].push (v); y = d + 0.6f * v; }
                float t[NL]; float s = 0;
                for (int k = 0; k < NL; ++k) { t[k] = rv[k].tap (std::max (2.0f, rvLen[k] * size)); rvLp[k] += damp * (t[k] - rvLp[k]); t[k] = rvLp[k]; s += t[k]; }
                const float hh = s * (2.0f / NL);
                float oL = 0, oR = 0;
                for (int k = 0; k < NL; ++k) { rv[k].push ((t[k] - hh) * fbG[k] + y * 0.35f); (k & 1 ? oR : oL) += t[k]; }
                const float w = p.reverb * 0.45f;
                L[i] += oL * w * 0.5f; R[i] += oR * w * 0.5f;
            }
        }
        if (p.lowCut > 1.0f)
        {
            const float g = std::tan ((float) kPi * std::min (p.lowCut, 2000.0f) / sr); float lo, bd, hi;
            for (int i = 0; i < n; ++i) { lcL.run (L[i], g, 1.414f, lo, bd, hi); L[i] = hi; lcR.run (R[i], g, 1.414f, lo, bd, hi); R[i] = hi; }
        }
        // analog boost: the low band (two poles under 50..160 Hz) pushed through a soft stage and added back - weight without boom
        if (p.boost > 0.001f)
        {
            const float a = 1.0f - std::exp (-2.0f * (float) kPi * (50.0f + 110.0f * p.boostTune) / sr);
            for (int i = 0; i < n; ++i)
            {
                bstA[0] += a * (L[i] - bstA[0]); bstB[0] += a * (bstA[0] - bstB[0]); bstA[1] += a * (R[i] - bstA[1]); bstB[1] += a * (bstA[1] - bstB[1]);
                L[i] += p.boost * 1.4f * fastTanh (bstB[0] * 1.8f); R[i] += p.boost * 1.4f * fastTanh (bstB[1] * 1.8f);
            }
        }
        // width and a gentle tilt (never a brittle top)
        const float topA = 1.0f - std::exp (-2.0f * (float) kPi * 16000.0f / sr);   // was a fixed 0.62 = 7 kHz at 48 k: measured 10-17 dB short of air against commercial previews (docs/synth/mixfit.md)
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]), s = 0.5f * (L[i] - R[i]) * p.width;
            float l = m + s, r = m - s;
            const float a = 0.12f + 0.0f;  // low-shelf pivot ~ 1 kHz-ish one pole
            tiltL += a * (l - tiltL); tiltR += a * (r - tiltR);
            l += (l - tiltL) * p.tilt * 0.6f; r += (r - tiltR) * p.tilt * 0.6f;
            // the very top rolls off softly: a one-pole at 16 kHz keeps the digital edge away
            outLp[0] += topA * (l - outLp[0]); outLp[1] += topA * (r - outLp[1]);
            L[i] = outLp[0] * dryW; R[i] = outLp[1] * dryW;
        }
    }
};
}   // namespace

const char* tableName (int t) { return t >= 0 && t < T ? kTableNames[t] : ""; }
int tableCount() { return T; }

// ---------------------------------------------------------------------------------------------------------------- engine
struct Engine::Impl
{
    Patch patch; Ctx ctx; std::array<Voice, kPool> voices; Fx fx; double sr = 44100; int maxBlock = 512;
    std::vector<float> bufL, bufR; uint64_t clock = 0; uint32_t seed = 12345;
    std::vector<int> stack;                 // mono note stack / held keys in order played
    bool pedal = false; std::vector<int> pedalNotes;
    // arpeggiator
    std::vector<int> heldKeys; std::vector<int> latched; bool latchedActive = false;
    double arpBeat = 0; int arpStep = 0; bool arpRunning = false; int arpNoteOn = -1; double arpOffBeat = -1; bool hostPlaying = false;
    bool phraseActive() const { return patch.phrase.on && patch.phrase.count > 0; }
    double phBeat = 0; int phIdx = 0, phTrans = 0, nOffs = 0; struct Off { int note; double beat; }; std::array<Off, 16> offs {};
    int arpIdx = 0, arpDir = 1; double nextStepBeat = 0; int stepCounter = 0; uint32_t arpSeed = 777;

    bool arpActive() const { return patch.arp.on; }

    static double rateBeats (int r) { static const double v[6] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; return v[std::clamp (r, 0, 5)]; }

    void voiceOn (int note, float vel)
    {
        const bool mono = patch.mode != 0;
        if (mono)
        {
            Voice* v = nullptr; for (auto& x : voices) if (x.active && !x.fast) { v = &x; break; }
            stack.erase (std::remove (stack.begin(), stack.end(), note), stack.end()); stack.push_back (note);
            if (v) { v->start (ctx, note, vel, patch.mode == 1, ++seed); return; }
            for (auto& x : voices) if (!x.active) { x.start (ctx, note, vel, false, ++seed); return; }
            voices[0].start (ctx, note, vel, false, ++seed); return;
        }
        int live = 0; Voice* oldest = nullptr;
        for (auto& x : voices) if (x.active && !x.fast) { ++live; if (!oldest || x.age > oldest->age) oldest = &x; }
        if (live >= std::clamp (patch.voices, 1, kMaxVoices) && oldest) { oldest->fast = true; oldest->amp.off(); oldest->env2.off(); }
        for (auto& x : voices) if (!x.active) { x.start (ctx, note, vel, false, ++seed); return; }
        Voice* v = &voices[0]; for (auto& x : voices) if (x.age > v->age) v = &x;
        v->start (ctx, note, vel, false, ++seed);
    }
    void voiceOff (int note)
    {
        if (patch.mode != 0)
        {
            stack.erase (std::remove (stack.begin(), stack.end(), note), stack.end());
            for (auto& x : voices) if (x.active && x.held && !x.fast)
            {
                if (!stack.empty()) { x.targetNote = (float) stack.back(); x.note = stack.back(); if (patch.glide <= 0.0005f) x.curNote = x.targetNote; }
                else x.release();
            }
            return;
        }
        for (auto& x : voices) if (x.active && x.held && x.note == note) { if (pedal) x.sustained = true; else x.release(); }
    }
    void allOff() { for (auto& x : voices) if (x.active) { x.held = false; x.amp.off(); x.env2.off(); } stack.clear(); }

    // arp helpers: the ordered note list
    std::vector<int> arpNotes() const
    {
        std::vector<int> k = (patch.arp.latch && latchedActive) ? latched : heldKeys;
        if (k.empty()) return k;
        const int mode = patch.arp.mode;
        if (mode == 4) {}                                   // as played
        else std::sort (k.begin(), k.end());
        if (mode == 5) { k.resize (1); return k; }
        std::vector<int> out;
        for (int o = 0; o < std::clamp (patch.arp.octaves, 1, 4); ++o) for (int n : k) out.push_back (n + 12 * o);
        return out;
    }

    void arpStepOn (double beatNow)
    {
        const auto& a = patch.arp;
        if (arpNoteOn >= 0) { voiceOff (arpNoteOn); arpNoteOn = -1; }
        auto notes = arpNotes();
        if (notes.empty()) { ++stepCounter; return; }
        int note = -1; float vel = 0.85f; const double sb = rateBeats (a.rate);
        bool tie = false;
        if (a.mode == 5)
        {
            const int i = stepCounter % std::clamp (a.seqLen, 1, kSteps);
            const float v = a.seqVel[(size_t) i];
            if (v > 0.001f) { note = notes[0] + a.seqNote[(size_t) i]; vel = v; tie = a.seqTie[(size_t) i]; }
        }
        else
        {
            const int n = (int) notes.size(); int idx = 0;
            switch (a.mode)
            {
                case 0: case 4: idx = stepCounter % n; break;
                case 1: idx = n - 1 - (stepCounter % n); break;
                case 2: { const int cyc = std::max (1, 2 * n - 2); const int s = stepCounter % cyc; idx = s < n ? s : cyc - s; break; }
                case 3: idx = (int) (rnd01 (arpSeed) * n) % n; break;
                default: break;
            }
            note = notes[(size_t) idx]; vel = (stepCounter % 4 == 0) ? 0.95f : 0.8f;
        }
        if (note >= 0) { note = std::clamp (note, 0, 127); voiceOn (note, vel); arpNoteOn = note; arpOffBeat = beatNow + sb * (tie ? 1.02 : std::clamp ((double) a.gate, 0.05, 1.0)); }
        ++stepCounter;
    }

    void phraseStop() { for (int i = 0; i < nOffs; ++i) voiceOff (offs[(size_t) i].note); nOffs = 0; phBeat = 0; phIdx = 0; }
    // fires the notes that start / end in the next `beats`; returns nothing, the clock moves
    void phraseAdvance (double beats)
    {
        const auto& ph = patch.phrase; double target = phBeat + beats;
        while (true)
        {
            double ev = phIdx < ph.count ? (double) ph.notes[(size_t) phIdx].beat : (double) ph.loopBeats; int offAt = -1;
            for (int i = 0; i < nOffs; ++i) if (offs[(size_t) i].beat < ev) { ev = offs[(size_t) i].beat; offAt = i; }
            if (ev > target) break;
            if (offAt >= 0) { voiceOff (offs[(size_t) offAt].note); offs[(size_t) offAt] = offs[(size_t) --nOffs]; continue; }
            if (phIdx >= ph.count) { phBeat -= ph.loopBeats; target -= ph.loopBeats; for (int i = 0; i < nOffs; ++i) offs[(size_t) i].beat -= ph.loopBeats; phIdx = 0; continue; }
            const auto& n = ph.notes[(size_t) phIdx++]; const int note = std::clamp ((int) n.semi + ph.root + phTrans, 0, 127);
            voiceOn (note, n.vel);
            if (nOffs < (int) offs.size()) offs[(size_t) nOffs++] = { note, (double) n.beat + std::max (0.05, (double) n.len * ph.gate) };
        }
        phBeat = target;
    }

    void arpAdvance (double beats)   // advance the clock by `beats`, firing steps and gates in order
    {
        const double sb = rateBeats (patch.arp.rate);
        const double target = arpBeat + beats;
        while (true)
        {
            // swing delays every odd step
            const double swing = ((stepCounter & 1) ? patch.arp.swing * sb * 0.5 : 0.0);
            const double stepAt = nextStepBeat + swing;
            double ev = stepAt; bool isOff = false;
            if (arpNoteOn >= 0 && arpOffBeat >= 0 && arpOffBeat < ev) { ev = arpOffBeat; isOff = true; }
            if (ev > target) break;
            if (isOff) { voiceOff (arpNoteOn); arpNoteOn = -1; arpOffBeat = -1; continue; }
            arpStepOn (ev); nextStepBeat += sb;
        }
        arpBeat = target;
    }
};

Engine::Engine() : impl (new Impl) { impl->ctx.bank = &Bank::get(); impl->ctx.p = &impl->patch; }
Engine::~Engine() = default;

void Engine::prepare (double sr, int maxBlock)
{
    impl->sr = sr; impl->maxBlock = maxBlock; impl->ctx.sr = (float) sr; impl->bufL.assign ((size_t) maxBlock, 0.0f); impl->bufR.assign ((size_t) maxBlock, 0.0f);
    impl->fx.prepare ((float) sr); reset();
}
void Engine::reset()
{
    for (auto& v : impl->voices) { v = Voice(); }
    impl->stack.clear(); impl->heldKeys.clear(); impl->latched.clear(); impl->latchedActive = false; impl->pedal = false; impl->pedalNotes.clear();
    impl->arpBeat = 0; impl->nextStepBeat = 0; impl->stepCounter = 0; impl->arpNoteOn = -1; impl->arpOffBeat = -1; impl->arpRunning = false;
    impl->fx.reset();
}
void Engine::setPatch (const Patch& p) { impl->patch = p; for (int i = 0; i < kMacros; ++i) impl->ctx.macro[i] = p.macro[(size_t) i]; }
const Patch& Engine::patch() const { return impl->patch; }

void Engine::noteOn (int note, float vel)
{
    auto& I = *impl;
    if (I.phraseActive())
    {
        const bool first = I.heldKeys.empty();
        I.heldKeys.erase (std::remove (I.heldKeys.begin(), I.heldKeys.end(), note), I.heldKeys.end()); I.heldKeys.push_back (note);
        const int low = *std::min_element (I.heldKeys.begin(), I.heldKeys.end()); I.phTrans = low - I.patch.phrase.root;
        if (first) { I.phBeat = 0; I.phIdx = 0; I.nOffs = 0; }
        return;
    }
    if (I.arpActive())
    {
        if (I.patch.arp.latch && I.heldKeys.empty()) { I.latched.clear(); I.latchedActive = true; }
        if (I.heldKeys.empty() && !(I.patch.arp.latch && !I.latched.empty() && false)) { if (!I.hostPlaying) { I.arpBeat = 0; I.nextStepBeat = 0; } I.stepCounter = 0; }
        I.heldKeys.erase (std::remove (I.heldKeys.begin(), I.heldKeys.end(), note), I.heldKeys.end()); I.heldKeys.push_back (note);
        if (I.patch.arp.latch) { I.latched = I.heldKeys; I.latchedActive = true; }
        return;
    }
    I.voiceOn (note, vel);
}
void Engine::noteOff (int note)
{
    auto& I = *impl;
    if (I.phraseActive())
    {
        I.heldKeys.erase (std::remove (I.heldKeys.begin(), I.heldKeys.end(), note), I.heldKeys.end());
        if (I.heldKeys.empty()) I.phraseStop(); else I.phTrans = *std::min_element (I.heldKeys.begin(), I.heldKeys.end()) - I.patch.phrase.root;
        return;
    }
    if (I.arpActive())
    {
        I.heldKeys.erase (std::remove (I.heldKeys.begin(), I.heldKeys.end(), note), I.heldKeys.end());
        if (I.heldKeys.empty() && !I.patch.arp.latch && I.arpNoteOn >= 0) { I.voiceOff (I.arpNoteOn); I.arpNoteOn = -1; }
        return;
    }
    if (I.pedal) { for (auto& x : I.voices) if (x.active && x.held && x.note == note) x.sustained = true; return; }
    I.voiceOff (note);
}
void Engine::allNotesOff() { impl->nOffs = 0; impl->phBeat = 0; impl->phIdx = 0; impl->heldKeys.clear(); impl->latched.clear(); impl->arpNoteOn = -1; impl->allOff(); }
void Engine::pitchBend (float v) { impl->ctx.bend = clampf (v, -1.0f, 1.0f); }
void Engine::modWheel (float v) { impl->ctx.modwheel = clampf (v, 0.0f, 1.0f); }
void Engine::aftertouch (float v) { impl->ctx.aftertouch = clampf (v, 0.0f, 1.0f); }
void Engine::sustain (bool down)
{
    impl->pedal = down;
    if (!down) for (auto& x : impl->voices) if (x.active && x.sustained) { x.sustained = false; x.release(); }
}
void Engine::setMacro (int i, float v) { if (i >= 0 && i < kMacros) impl->ctx.macro[i] = clampf (v, 0.0f, 1.0f); }
void Engine::setTempo (double bpm) { impl->ctx.bpm = std::clamp (bpm, 20.0, 300.0); }
void Engine::setHost (bool playing, double ppq)
{
    auto& I = *impl;
    if (playing && ppq >= 0.0)
    {
        const double sb = Impl::rateBeats (I.patch.arp.rate);
        if (!I.hostPlaying || std::fabs (I.arpBeat - ppq) > 0.05) { I.arpBeat = ppq; I.nextStepBeat = std::ceil (ppq / sb - 1e-6) * sb; I.stepCounter = (int) std::llround (I.nextStepBeat / sb); }
    }
    I.hostPlaying = playing;
}

int Engine::activeVoices() const { int c = 0; for (auto& v : impl->voices) if (v.active) ++c; return c; }

void Engine::process (float* left, float* right, int n)
{
    auto& I = *impl;
    int done = 0;
    while (done < n)
    {
        const int blk = std::min (n - done, I.maxBlock);
        float* L = left + done; float* R = right + done;
        std::memset (L, 0, sizeof (float) * (size_t) blk); std::memset (R, 0, sizeof (float) * (size_t) blk);
        if (I.phraseActive())
        {
            const double bps = I.ctx.bpm / 60.0; int pos = 0;
            while (pos < blk)
            {
                int seg = blk - pos;
                if (!I.heldKeys.empty())
                {
                    const auto& ph = I.patch.phrase; double ev = I.phIdx < ph.count ? (double) ph.notes[(size_t) I.phIdx].beat : (double) ph.loopBeats;
                    for (int i = 0; i < I.nOffs; ++i) ev = std::min (ev, I.offs[(size_t) i].beat);
                    const double evS = (ev - I.phBeat) / bps * I.sr; if (evS < seg) seg = std::max (0, (int) std::ceil (evS));
                }
                if (seg > 0) { I.ctx.p = &I.patch; for (auto& v : I.voices) if (v.active) v.render (I.ctx, L + pos, R + pos, seg); pos += seg; if (!I.heldKeys.empty()) I.phraseAdvance (seg / I.sr * bps); }
                else I.phraseAdvance (1e-9);
            }
        }
        // arp: split the block at the events
        else if (I.arpActive())
        {
            const double bps = I.ctx.bpm / 60.0; const double beats = blk / I.sr * bps;
            // fire the events that fall in this block; the steps start at the block edge (one block of latency at most, 16 samples resolution is kept by splitting)
            int pos = 0;
            while (pos < blk)
            {
                const double sb = Impl::rateBeats (I.patch.arp.rate);
                const double swing = ((I.stepCounter & 1) ? I.patch.arp.swing * sb * 0.5 : 0.0);
                double ev = I.nextStepBeat + swing; if (I.arpNoteOn >= 0 && I.arpOffBeat >= 0) ev = std::min (ev, I.arpOffBeat);
                const double evSamples = (ev - I.arpBeat) / bps * I.sr;
                int seg = blk - pos;
                if (!I.heldKeys.empty() || I.arpNoteOn >= 0 || (I.patch.arp.latch && I.latchedActive)) { if (evSamples < seg) seg = std::max (0, (int) std::ceil (evSamples)); }
                if (seg > 0)
                {
                    I.ctx.p = &I.patch;
                    for (auto& v : I.voices) if (v.active) v.render (I.ctx, L + pos, R + pos, seg);
                    pos += seg;
                    if (!(I.heldKeys.empty() && I.arpNoteOn < 0 && !(I.patch.arp.latch && I.latchedActive))) I.arpAdvance (seg / I.sr * bps);
                    else { I.arpBeat += seg / I.sr * bps; I.nextStepBeat = std::max (I.nextStepBeat, I.arpBeat); }
                }
                else
                {
                    I.arpAdvance (1e-9 + std::max (0.0, ev - I.arpBeat));
                    if (!(!I.heldKeys.empty() || I.arpNoteOn >= 0 || (I.patch.arp.latch && I.latchedActive))) break;
                }
            }
            (void) beats;
        }
        else for (auto& v : I.voices) if (v.active) v.render (I.ctx, L, R, blk);
        I.fx.process (I.patch.fx, I.ctx.bpm, L, R, blk);
        const float m = I.patch.master;
        for (int i = 0; i < blk; ++i)
        {
            auto soft = [] (float x) { const float a = std::fabs (x); return a < 0.8f ? x : std::copysign (0.8f + 0.2f * fastTanh ((a - 0.8f) / 0.2f), x); };
            L[i] = soft (L[i] * m); R[i] = soft (R[i] * m);
        }
        done += blk; I.clock += (uint64_t) blk;
    }
}
}
