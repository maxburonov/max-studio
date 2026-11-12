#pragma once
// (309) "Find similar sounds" in the media browser: the character of a sound in a few numbers, and how far two
// sounds are apart. The timbre is the shape of the spectrum in 24 bands (log, level taken out), with its noisiness;
// the shape in time is the level in 8 slots; plus length, loudness and attack. Standard C++, header-only.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

namespace maxdsp
{
struct SoundFeatures
{
    static constexpr int numBands = 24, numSlots = 8;
    float seconds = 0, rmsDb = -100, attack = 0, flatness = 0;
    std::array<float, numBands> timbre {};   // dB per band, mean taken out
    std::array<float, numSlots> shape {};    // dB per time slot, relative to the loudest slot (floor -60)
    bool ok = false;
};

namespace detail
{
    inline void fft (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const float ang = -6.283185307f / (float) len;
            const std::complex<float> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }
}

// mono samples (the first few seconds are enough), their sample rate, and the file's full length in seconds
inline SoundFeatures soundFeatures (const float* x, int n, double sampleRate, double totalSeconds)
{
    SoundFeatures f;
    if (x == nullptr || n <= 0 || sampleRate <= 0) return f;
    f.seconds = (float) totalSeconds;
    const int N = 2048;
    double sq = 0;
    for (int i = 0; i < n; ++i) sq += (double) x[i] * x[i];
    f.rmsDb = (float) (10.0 * std::log10 (sq / n + 1e-12));

    // level in time: 8 slots over the analysed part; attack = time to 90 % of the loudest 10 ms
    const int hop10 = std::max (1, (int) (sampleRate * 0.01));
    std::vector<float> env;
    for (int i = 0; i + hop10 <= n; i += hop10)
    {
        double e = 0;
        for (int k = 0; k < hop10; ++k) e += (double) x[i + k] * x[i + k];
        env.push_back ((float) std::sqrt (e / hop10));
    }
    if (env.empty()) env.push_back (0.0f);
    const float pk = *std::max_element (env.begin(), env.end());
    for (size_t i = 0; i < env.size(); ++i) if (env[i] >= 0.9f * pk) { f.attack = (float) i * 0.01f; break; }
    for (int s = 0; s < SoundFeatures::numSlots; ++s)
    {
        const size_t a = env.size() * (size_t) s / SoundFeatures::numSlots, b = std::max (a + 1, env.size() * (size_t) (s + 1) / SoundFeatures::numSlots);
        double e = 0; for (size_t i = a; i < b && i < env.size(); ++i) e += (double) env[i] * env[i];
        const double r = std::sqrt (e / (double) (b - a));
        f.shape[(size_t) s] = (float) std::max (-60.0, 20.0 * std::log10 (r / (pk + 1e-9) + 1e-9));
    }

    // spectrum: band energies over every frame (Hann, 2048, hop 1024), weighted by the frame's level
    std::array<double, SoundFeatures::numBands> bands {};
    std::array<double, SoundFeatures::numBands + 1> edge {};
    for (int b = 0; b <= SoundFeatures::numBands; ++b) edge[(size_t) b] = 40.0 * std::pow (16000.0 / 40.0, (double) b / SoundFeatures::numBands);
    std::vector<std::complex<float>> buf ((size_t) N);
    double flatSum = 0, flatW = 0;
    for (int start = 0; start < std::max (1, n - N + 1); start += N / 2)
    {
        for (int i = 0; i < N; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (6.283185307f * (float) i / (float) (N - 1));
            buf[(size_t) i] = { start + i < n ? x[start + i] * w : 0.0f, 0.0f };
        }
        detail::fft (buf);
        double frameE = 0, logSum = 0; int cnt = 0;
        for (int k = 1; k < N / 2; ++k)
        {
            const double p = (double) std::norm (buf[(size_t) k]);
            frameE += p; logSum += std::log (p + 1e-20); ++cnt;
            const double hz = k * sampleRate / N;
            for (int b = 0; b < SoundFeatures::numBands; ++b)
                if (hz >= edge[(size_t) b] && hz < edge[(size_t) b + 1]) { bands[(size_t) b] += p; break; }
        }
        const double fl = frameE > 0 ? std::exp (logSum / cnt) / (frameE / cnt) : 0.0;   // 0 tonal .. 1 noise
        flatSum += fl * frameE; flatW += frameE;
        if (start + N >= n) break;
    }
    f.flatness = flatW > 0 ? (float) (flatSum / flatW) : 0.0f;
    double mean = 0;
    const double floorE = *std::max_element (bands.begin(), bands.end()) * 1.0e-6 + 1.0e-30;     // -60 dB under the loudest band
    for (int b = 0; b < SoundFeatures::numBands; ++b) { f.timbre[(size_t) b] = (float) (10.0 * std::log10 (bands[(size_t) b] + floorE)); mean += f.timbre[(size_t) b]; }
    mean /= SoundFeatures::numBands;
    for (auto& v : f.timbre) v = (float) std::max (-60.0, (double) v - mean);
    f.ok = true;
    return f;
}

// how far apart two sounds are (0 = the same character)
inline float soundDistance (const SoundFeatures& a, const SoundFeatures& b)
{
    auto lg = [] (float v) { return std::log2 (std::max (1.0e-3f, v)); };
    double t = 0, s = 0;
    for (int i = 0; i < SoundFeatures::numBands; ++i) { const double d = a.timbre[(size_t) i] - b.timbre[(size_t) i]; t += d * d; }
    for (int i = 0; i < SoundFeatures::numSlots; ++i) { const double d = a.shape[(size_t) i] - b.shape[(size_t) i]; s += d * d; }
    return (float) (std::sqrt (t / SoundFeatures::numBands) / 6.0                // timbre: 6 dB rms = 1
                  + std::sqrt (s / SoundFeatures::numSlots) / 12.0               // shape in time: 12 dB rms = 1
                  + 0.8 * std::abs (lg (a.seconds) - lg (b.seconds))
                  + 0.03 * std::abs (a.rmsDb - b.rmsDb)
                  + 3.0 * std::abs (a.flatness - b.flatness)
                  + 0.4 * std::abs (lg (a.attack + 0.005f) - lg (b.attack + 0.005f)));
}
}
