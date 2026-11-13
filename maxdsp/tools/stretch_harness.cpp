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

static void writeWav (const char* p, const std::vector<std::vector<float>>& ch, int sr)
{
    FILE* f = std::fopen (p, "wb");
    uint32_t nch = (uint32_t) ch.size(), frames = (uint32_t) ch[0].size(), data = frames * nch * 4, riff = 36 + data;
    uint16_t fmt = 3, c16 = (uint16_t) nch, ba = (uint16_t) (nch * 4), bits = 32; uint32_t r = (uint32_t) sr, br = r * ba, f16 = 16;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f); std::fwrite (&f16, 4, 1, f);
    std::fwrite (&fmt, 2, 1, f); std::fwrite (&c16, 2, 1, f); std::fwrite (&r, 4, 1, f); std::fwrite (&br, 4, 1, f); std::fwrite (&ba, 2, 1, f); std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f); std::fwrite (&data, 4, 1, f);
    for (uint32_t i = 0; i < frames; ++i) for (uint32_t c = 0; c < nch; ++c) std::fwrite (&ch[c][i], 4, 1, f);
    std::fclose (f);
}

// (309) warp markers: "src dst" seconds per line (sorted); the output follows them (as a clip with markers plays)
static std::vector<std::pair<double, double>> readMarkers (const char* p)
{
    std::vector<std::pair<double, double>> m;
    if (FILE* f = std::fopen (p, "r")) { double a, b; while (std::fscanf (f, "%lf %lf", &a, &b) == 2) m.push_back ({ a, b }); std::fclose (f); }
    return m;
}

int main (int argc, char** argv)
{
    if (argc < 5) { std::fprintf (stderr, "usage: %s soloist|signalsmith|cheaper in.wav out.wav speed|markers.txt\n", argv[0]); return 1; }
    std::string mode = argv[1]; float speed = (float) std::atof (argv[4]);
    auto markers = std::string (argv[4]).find (".txt") != std::string::npos ? readMarkers (argv[4]) : std::vector<std::pair<double, double>> {};
    if (! markers.empty()) speed = 1.0f;
    std::vector<std::vector<float>> in; int sr = 0;
    if (! readWav (argv[2], in, sr)) { std::fprintf (stderr, "cannot read %s\n", argv[2]); return 1; }
    const int nch = (int) in.size(), block = 512;
    std::unique_ptr<TimeStretcher::Stretcher> s;
    if (mode == "soloist") s.reset (new SoloistStretcher (sr, block, nch, false));
    else if (mode == "beats") s.reset (new SoundTouchStretcher (sr, block, nch, true));      // the app's "Beats / transients"
    else s.reset (new SignalsmithStretcher (sr, block, nch, mode == "cheaper" ? TimeStretcher::signalsmithCheaper : TimeStretcher::signalsmithDefault, false));
    s->setSpeedAndPitch (speed, 0.0f);
    std::vector<std::vector<float>> out ((size_t) nch);
    std::vector<std::vector<float>> ib ((size_t) nch), ob ((size_t) nch, std::vector<float> (block));
    std::vector<const float*> ip ((size_t) nch); std::vector<float*> op ((size_t) nch);
    size_t pos = 0; const size_t total = in[0].size();
    // the stretch of the marker segment the next block is in (output length / input length there)
    // the output starts this late (measured at 1:1: Soloist lead-in, Signalsmith latency)
    const long long outLat = mode == "soloist" ? s->getLatencySamples() - (long long) std::lround (sr * 0.0125) - 4 : s->getLatencySamples();
    auto ratioAt = [&] (double outSec)
    {
        for (size_t i = 0; i + 1 < markers.size(); ++i)
            if (outSec < markers[i + 1].second)
                return (float) ((markers[i + 1].second - markers[i].second) / std::max (1.0e-6, markers[i + 1].first - markers[i].first));
        return 1.0f;
    };
    while (pos < total + (size_t) (2 * sr))        // all the input, plus a tail
    {
        if (! markers.empty()) s->setSpeedAndPitch (ratioAt ((double) ((long long) out[0].size() + block / 2 - outLat) / sr), 0.0f);
        int need = s->getFramesNeeded();
        for (int c = 0; c < nch; ++c)
        {
            ib[(size_t) c].assign ((size_t) need, 0.0f);
            for (int i = 0; i < need; ++i) if (pos + (size_t) i < total) ib[(size_t) c][(size_t) i] = in[(size_t) c][pos + (size_t) i];
            ip[(size_t) c] = ib[(size_t) c].data(); op[(size_t) c] = ob[(size_t) c].data();
        }
        pos += (size_t) need;
        int got = s->processData (ip.data(), need, op.data());
        for (int c = 0; c < nch; ++c) out[(size_t) c].insert (out[(size_t) c].end(), ob[(size_t) c].begin(), ob[(size_t) c].begin() + got);
    }
    if (! markers.empty())               // line the output up with the markers' time (the latency taken off)
        for (auto& ch : out) ch.erase (ch.begin(), ch.begin() + std::min<long long> ((long long) ch.size(), std::max (0LL, outLat)));
    writeWav (argv[3], out, sr);
    std::printf ("%s: %zu in -> %zu out frames, latency %d\n", mode.c_str(), total, out[0].size(), s->getLatencySamples());
    return 0;
}
