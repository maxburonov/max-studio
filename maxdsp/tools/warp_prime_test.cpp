// (308) Offline run of our engine's stretchers (Soloist, Signalsmith) on a WAV, for warp_measure.py.
// The stretcher code is taken unchanged from tracktion_TimeStretch.cpp (lines extracted by stretch_harness.sh);
// only the JUCE / engine names it uses are shimmed here.
// Usage: stretch_harness soloist|signalsmith|cheaper in.wav out.wav speedRatio   (speedRatio 0.8 = 1.25x longer)
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>
#include <memory>
namespace juce {
    using int64 = long long;
    template <typename T> T jmax (T a, T b) { return a > b ? a : b; }
    template <typename T> T jmin (T a, T b) { return a < b ? a : b; }
    template <typename T> T jlimit (T lo, T hi, T v) { return v < lo ? lo : (v > hi ? hi : v); }
    inline int roundToInt (double v) { return (int) std::lround (v); }
    template <typename T> struct MathConstants { static constexpr T twoPi = (T) 6.283185307179586; };
}
#define CRASH_TRACER
#define JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(x)
#define TRANS(x) x
#define jassert(x)
#define jassertfalse
namespace tracktion { inline namespace engine {
struct TimeStretcher {
    enum Mode { disabled, signalsmithDefault, signalsmithCheaper, maxSoloist };
    struct Stretcher {
        virtual ~Stretcher() = default;
        virtual bool isOk() const = 0; virtual void reset() = 0;
        virtual bool setSpeedAndPitch (float, float) = 0;
        virtual int getFramesNeeded() const = 0; virtual int getMaxFramesNeeded() const = 0;
        virtual int processData (const float* const*, int, float* const*) = 0;
        virtual int flush (float* const*) = 0; virtual int getLatencySamples() const { return 0; }
        virtual int getPrimeDiscard (int leadIn) const { return leadIn + getLatencySamples(); }
    };
};
}}
#include "signalsmith-stretch.h"
namespace tracktion { inline namespace engine {
#include "/tmp/sh/stretchers.inc"
}}
#include "SoundTouch.h"
namespace tracktion { inline namespace engine {
struct AudioScratchBuffer
{
    struct B { std::vector<float> v; float* getWritePointer (int) { return v.data(); } } buffer;
    AudioScratchBuffer (int, int n) { buffer.v.resize ((size_t) n); }
};
#include "/tmp/sh/soundtouch.inc"
}}
using namespace tracktion;


// Max Studio (2026-11-13): where warped audio lands after the stretcher is primed, as the engine does it
// (TimeStretchReader::primeStretcher: feed from position - latency, discard getPrimeDiscard (lead-in) output frames).
// A click every 0.25 s; play starts at 3 s; each click must come out at (k x 0.25 s) / speed. The energy centroid
// of each click is measured. "old" = the 1:1 discard (lead-in + latency) used before the fix.
// Build: see warp_prime_test.sh. Prints the mean offset of 9 clicks per speed, and the drift (last click - first).
static bool readWav (const char* p, std::vector<std::vector<float>>& ch, int& sr)
{
    FILE* f = std::fopen (p, "rb"); if (! f) return false;
    std::vector<unsigned char> d; unsigned char b[65536]; size_t n;
    while ((n = std::fread (b, 1, sizeof b, f)) > 0) d.insert (d.end(), b, b + n);
    std::fclose (f);
    size_t pos = 12; int fmt = 0, nch = 0, bits = 0;
    while (pos + 8 <= d.size())
    {
        uint32_t sz; std::memcpy (&sz, &d[pos + 4], 4);
        if (! std::memcmp (&d[pos], "fmt ", 4))
        {
            uint16_t t, c, bb; uint32_t r;
            std::memcpy (&t, &d[pos + 8], 2); std::memcpy (&c, &d[pos + 10], 2); std::memcpy (&r, &d[pos + 12], 4); std::memcpy (&bb, &d[pos + 22], 2);
            fmt = t; nch = c; sr = (int) r; bits = bb;
            if (fmt == 0xFFFE) std::memcpy (&t, &d[pos + 32], 2), fmt = t;
        }
        else if (! std::memcmp (&d[pos], "data", 4))
        {
            size_t frames = sz / (size_t) (nch * bits / 8);
            ch.assign ((size_t) nch, std::vector<float> (frames));
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < nch; ++c)
                {
                    const unsigned char* s = &d[pos + 8 + (i * (size_t) nch + (size_t) c) * (size_t) (bits / 8)];
                    float v = 0;
                    if (fmt == 3 && bits == 32) std::memcpy (&v, s, 4);
                    else if (bits == 24) v = (float) ((int32_t) ((s[0] << 8) | (s[1] << 16) | (s[2] << 24)) >> 8) / 8388608.0f;
                    else if (bits == 16) { int16_t x; std::memcpy (&x, s, 2); v = x / 32768.0f; }
                    ch[(size_t) c][i] = v;
                }
            return true;
        }
        pos += 8 + sz + (sz & 1);
    }
    return false;
}

// a real voice: the output's envelope against the source's envelope played at the speed (time scaled); the lag
// with the best match (1 ms steps, parabolic refine) is how far the voice lands from where it belongs
static double voiceLag (const std::vector<float>& srcIn, int sr, const std::string& mode, double v, bool useOld)
{
    const int chunk = 256;
    std::unique_ptr<TimeStretcher::Stretcher> s;
    if (mode == "soloist") s.reset (new SoloistStretcher (sr, chunk, 1, false));
    else s.reset (new SignalsmithStretcher (sr, chunk, 1, TimeStretcher::signalsmithDefault, false));
    s->setSpeedAndPitch ((float) (1.0 / v), 0.0f);
    const int L = s->getLatencySamples();
    const long long rp = sr * 2, backup = std::max (0LL, rp - L);
    long long sp = backup;
    std::vector<float> out, ib, ob ((size_t) chunk);
    const long long discard = useOld ? (rp - backup) + L : s->getPrimeDiscard ((int) (rp - backup));
    const long long len = (long long) ((srcIn.size() - (size_t) rp) / v) - sr;
    while ((long long) out.size() < discard + len)
    {
        int need = s->getFramesNeeded(); ib.assign ((size_t) need, 0.0f);
        for (int i = 0; i < need; ++i) if (sp + i < (long long) srcIn.size()) ib[(size_t) i] = srcIn[(size_t) (sp + i)];
        sp += need; const float* ip = ib.data(); float* op = ob.data();
        int got = s->processData (&ip, need, &op); out.insert (out.end(), ob.begin(), ob.begin() + got);
    }
    out.erase (out.begin(), out.begin() + discard); out.resize ((size_t) len);
    const int hop = sr / 1000;   // 1 ms envelope frames
    auto env = [&] (auto get, long long n) { std::vector<double> e ((size_t) (n / hop)); for (size_t k = 0; k < e.size(); ++k) { double a = 0; for (int i = -hop * 5; i < hop * 5; ++i) { double x = get ((long long) k * hop + i); a += x * x; } e[k] = std::sqrt (a); } return e; };
    auto eo = env ([&] (long long i) { return i >= 0 && i < (long long) out.size() ? (double) out[(size_t) i] : 0.0; }, len);
    auto ei = env ([&] (long long i) { double t = rp + i * v; long long a = (long long) t; return a >= 0 && a + 1 < (long long) srcIn.size() ? (double) srcIn[(size_t) a] : 0.0; }, len);
    auto corr = [&] (int lag) { double c = 0; for (size_t k = 100; k + 100 < eo.size(); ++k) { long long j = (long long) k - lag; if (j >= 0 && j < (long long) ei.size()) c += eo[k] * ei[(size_t) j]; } return c; };
    int best = 0; double bc = -1; for (int lag = -80; lag <= 80; ++lag) { double c = corr (lag); if (c > bc) { bc = c; best = lag; } }
    double cm = corr (best - 1), cp = corr (best + 1), d = cm - 2 * bc + cp;
    return best + (d != 0 ? 0.5 * (cm - cp) / d : 0.0);   // ms, + = late
}

int main (int argc, char** argv)
{
    if (argc > 1)
    {
        std::vector<std::vector<float>> ch; int sr = 0;
        if (! readWav (argv[1], ch, sr)) { std::printf ("cannot read %s\n", argv[1]); return 1; }
        std::vector<float> m (ch[0].size(), 0.0f);
        for (auto& c : ch) for (size_t i = 0; i < m.size(); ++i) m[i] += c[i] / (float) ch.size();
        std::printf ("voice: %s, %d Hz, %.1f s\n", argv[1], sr, m.size() / (double) sr);
        for (int useOld = 1; useOld >= 0; --useOld)
            for (std::string mode : { "signalsmith", "soloist" })
                for (double v : { 0.8, 0.9, 1.0, 1.1, 1.25 })
                    std::printf ("%-4s %-11s x%.2f  voice lands %+6.1f ms\n", useOld ? "old" : "new", mode.c_str(), v, voiceLag (m, sr, mode, v, useOld));
        return 0;
    }

    const int sr = 48000, chunk = 256;
    for (int useOld = 1; useOld >= 0; --useOld)
    for (std::string mode : { "signalsmith", "soloist" })
    for (double v : { 0.8, 0.9, 1.0, 1.1, 1.25 })
    {
        std::unique_ptr<TimeStretcher::Stretcher> s;
        if (mode == "soloist") s.reset (new SoloistStretcher (sr, chunk, 1, false));
        else s.reset (new SignalsmithStretcher (sr, chunk, 1, TimeStretcher::signalsmithDefault, false));
        s->setSpeedAndPitch ((float) (1.0 / v), 0.0f);            // as TimeStretchReader::setSpeedAndPitch
        const int L = s->getLatencySamples();
        std::vector<float> src ((size_t) sr * 30, 0.0f); const int T = sr / 4;
        for (int i = 0; i < (int) src.size(); i += T) src[(size_t) i] = 1.0f;
        const long long rp = sr * 3, backup = std::max (0LL, rp - L);
        long long sp = backup;
        std::vector<float> out, ib, ob ((size_t) chunk);
        const long long discard = useOld ? (rp - backup) + L : s->getPrimeDiscard ((int) (rp - backup));
        const int K = 80;   // 20 s of clicks
        while ((long long) out.size() < discard + (long long) (K * T / v) + sr)
        {
            int need = s->getFramesNeeded(); ib.assign ((size_t) need, 0.0f);
            for (int i = 0; i < need; ++i) if (sp + i < (long long) src.size()) ib[(size_t) i] = src[(size_t) (sp + i)];
            sp += need; const float* ip = ib.data(); float* op = ob.data();
            int got = s->processData (&ip, need, &op); out.insert (out.end(), ob.begin(), ob.begin() + got);
        }
        out.erase (out.begin(), out.begin() + discard);
        auto at = [&] (int k) {
            const double want = k * T / v; long long best = -1; float bv = 0;
            for (long long i = (long long) want - 3000; i < (long long) want + 3000; ++i) if (i >= 0 && i < (long long) out.size() && std::abs (out[(size_t) i]) > bv) { bv = std::abs (out[(size_t) i]); best = i; }
            double e = 0, ec = 0; for (long long i = best - 1500; i < best + 1500; ++i) if (i >= 0 && i < (long long) out.size()) { double p = (double) out[(size_t) i] * out[(size_t) i]; e += p; ec += p * (double) i; }
            return (e > 0 ? ec / e : (double) best) - want; };
        double sum = 0; for (int k = 1; k <= 9; ++k) sum += at (k);
        std::printf ("%-4s %-11s x%.2f  first 2 s: %+7.1f ms   after 20 s: %+7.1f ms\n", useOld ? "old" : "new", mode.c_str(), v, sum / 9 / sr * 1000, at (K) / sr * 1000);
    }
}
