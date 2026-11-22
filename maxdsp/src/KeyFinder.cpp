#include "maxdsp/KeyFinder.h"
#include <algorithm>
#include <cmath>

namespace maxdsp::key
{
    namespace
    {
        constexpr double pi = 3.141592653589793;

        void fft (std::vector<std::complex<float>>& a)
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
                const double ang = -2.0 * pi / (double) len;
                const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
                for (size_t i = 0; i < n; i += len)
                {
                    std::complex<float> w (1.0f, 0.0f);
                    for (size_t k = 0; k < len / 2; ++k)
                    {
                        const auto u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v; a[i + k + len / 2] = u - v;
                        w *= wl;
                    }
                }
            }
        }

        // Krumhansl-Kessler key profiles (published 1982 listening data), the tonic first
        const double bareMajor[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        const double bareMinor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

        double fit (const std::array<double, 12>& pcs, const double* profile, int root)
        {
            double mx = 0, my = 0;
            for (int i = 0; i < 12; ++i) { mx += pcs[(size_t) ((i + root) % 12)]; my += profile[i]; }
            mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                const double x = pcs[(size_t) ((i + root) % 12)] - mx, y = profile[i] - my;
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            return sxy / std::sqrt (sxx * syy + 1e-18);
        }
    }

    std::string keyName (int root, bool minor)
    {
        static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return std::string (names[(size_t) (((root % 12) + 12) % 12)]) + (minor ? " minor" : " major");
    }
    std::string Result::name() const { return keyName (root, minor); }
    std::string Result::secondName() const { return keyName (secondRoot, secondMinor); }

    Finder::Finder (double sampleRate) : sr (sampleRate)
    {
        N = 8192;
        while ((double) N < 0.17 * sr) N *= 2;       // about 0.19 s: 8192 at 44.1 / 48 kHz, 16384 at 88.2 / 96
        ring.assign (N, 0.0f); window.resize (N); buf.resize (N); mag.resize (N / 2 + 1);
        for (size_t i = 0; i < N; ++i) window[i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) N));
        reset();
    }

    void Finder::reset() { fill = 0; hist.fill (0.0); heard = 0.0; std::fill (ring.begin(), ring.end(), 0.0f); }

    void Finder::push (const float* mono, size_t n)
    {
        for (size_t i = 0; i < n; ++i)
        {
            ring[fill++] = mono[i];
            if (fill == N)
            {
                frame();
                std::copy (ring.begin() + (long) (N / 2), ring.end(), ring.begin());       // half overlap
                fill = N / 2;
            }
        }
    }

    void Finder::frame()
    {
        double e = 0;
        for (size_t i = 0; i < N; ++i) { e += (double) ring[i] * ring[i]; buf[i] = { ring[i] * window[i], 0.0f }; }
        if (e / (double) N < 1e-7) return;                   // under -70 dBFS: nothing to hear
        fft (buf);
        const size_t lo = std::max ((size_t) 2, (size_t) std::floor (65.0 * (double) N / sr)), hi = std::min (N / 2 - 2, (size_t) std::ceil (2100.0 * (double) N / sr));
        float top = 0;
        for (size_t b = lo - 1; b <= hi + 1; ++b) { mag[b] = std::abs (buf[b]); top = std::max (top, mag[b]); }
        if (top <= 0) return;
        const float floorMag = top * 0.01f;                   // peaks within 40 dB of the frame's strongest
        struct Peak { double cents, w; };
        Peak peaks[96]; int count = 0; double sum = 0;
        for (size_t b = lo; b <= hi && count < 96; ++b)
        {
            if (mag[b] < floorMag || mag[b] <= mag[b - 1] || mag[b] < mag[b + 1]) continue;
            // a parabola through the log magnitudes of the three bins: where the peak really is
            const double a = std::log ((double) mag[b - 1] + 1e-20), c = std::log ((double) mag[b] + 1e-20), d = std::log ((double) mag[b + 1] + 1e-20);
            const double den = a - 2 * c + d;
            const double off = den < 0 ? std::clamp (0.5 * (a - d) / den, -0.5, 0.5) : 0.0;
            const double hz = ((double) b + off) * sr / (double) N;
            // (the square root: one loud bass note does not outvote a chord)
            const double w = std::sqrt ((double) mag[b]);
            peaks[count++] = { 1200.0 * std::log2 (hz / 440.0) + 6900.0, w };
            sum += w;
        }
        if (count < 3 || sum <= 0) return;
        // (Tried first and dropped: leaving the harmonics in and spreading the key profiles the way harmonics spread a
        // note - Gomez 2006. Voices still came out a fifth high in two of four recordings; and together with the rule
        // below it overcorrects - chords a fifth LOW.)
        // a peak that is the 3rd, 5th or 6th harmonic of a lower peak of this frame (within 20 c, the lower one at
        // least as strong) is that note sounding, not a note of its own: its weight goes to the lower peak's pitch.
        // Without this a voice's C showed as much G as C (its third harmonic), and a song that never has a G seemed
        // to have one - the scale read off the profile was wrong by a note (the user's recordings, 2026-11-23).
        // How much: a third or sixth harmonic lies 2 c from a played fifth and cannot be told from one, so HALF of such a
        // peak's weight moves (all of it erased the fifths of chords over a bass, and a minor progression came out a
        // fifth low in the unit test); a fifth harmonic is 14 c under a played major third, so within 8 c all of it moves.
        static const double harmonicCents[3] = { 1901.955, 2786.314, 3101.955 };      // x3, x5, x6
        static const double tolerance[3] = { 20.0, 8.0, 20.0 }, share[3] = { 0.5, 1.0, 0.5 };
        auto add = [&] (double cents, double w)
        {
            const double c = std::fmod (std::fmod (cents, 1200.0) + 1200.0, 1200.0);
            hist[(size_t) std::min (1199, (int) std::floor (c))] += w / sum;
        };
        // (A rule for one voice alone - a frame whose peaks are nearly all multiples of one low peak counted as that
        // note only - was tried for solo vocals: three of the user's four came out right, but the chord cases broke.
        // This finder is for the backing track; a solo voice's key is read from its pitch track in VocalMatch.)
        for (int i = count - 1; i >= 0; --i)
        {
            double moved = 0.0, to = 0.0;
            for (int j = 0; j < i && moved == 0.0; ++j)
            {
                if (peaks[j].w < peaks[i].w) continue;
                const double up = peaks[i].cents - peaks[j].cents;
                for (int h = 0; h < 3; ++h) if (std::abs (up - harmonicCents[h]) <= tolerance[h]) { moved = share[h]; to = peaks[j].cents; break; }
            }
            if (moved > 0.0) add (to, moved * peaks[i].w);
            add (peaks[i].cents, (1.0 - moved) * peaks[i].w);
        }
        heard += 0.5 * (double) N / sr;
    }

    void Finder::add (const Finder& o)
    {
        for (size_t i = 0; i < hist.size(); ++i) hist[i] += o.hist[i];
        heard += o.heard;
    }

    Result Finder::result() const
    {
        Result r;
        r.seconds = heard;
        double total = 0; for (double h : hist) total += h;
        if (total <= 0) return r;
        // the tuning: where the peaks sit against the semitone grid (a circular mean over the 100 c), twice - the
        // second time only what is within 30 c of the first answer, so the sidelobes and noise do not pull it
        auto mean = [&] (double centre, bool near)
        {
            double x = 0, y = 0;
            for (int c = 0; c < 1200; ++c)
            {
                const double off = std::remainder ((double) c + 0.5 - centre, 100.0);
                if (near && std::abs (off) > 30.0) continue;
                const double ph = 2.0 * pi * ((double) c + 0.5) / 100.0;
                x += hist[(size_t) c] * std::cos (ph); y += hist[(size_t) c] * std::sin (ph);
            }
            return (x == 0 && y == 0) ? centre : std::atan2 (y, x) / (2.0 * pi) * 100.0;
        };
        double tuning = mean (0.0, false);
        tuning = mean (tuning, true);
        r.tuningCents = std::remainder (tuning, 100.0);
        // the pitch classes on that tuning: each takes what lies within 50 c of it, the middle counting most
        for (int c = 0; c < 1200; ++c)
        {
            const double rel = ((double) c + 0.5 - r.tuningCents) / 100.0;
            const double k = std::round (rel), off = rel - k;
            const double w = std::cos (pi * off) * std::cos (pi * off);
            r.chroma[(size_t) ((((int) k) % 12 + 12) % 12)] += hist[(size_t) c] * w;
        }
        double cs = 0; for (double v : r.chroma) cs += v;
        if (cs > 0) for (double& v : r.chroma) v /= cs;
        double best = -2, second = -2;
        for (int root = 0; root < 12; ++root)
            for (int mn = 0; mn < 2; ++mn)
            {
                const double f = fit (r.chroma, mn ? bareMinor : bareMajor, root);
                if (f > best) { second = best; r.secondRoot = r.root; r.secondMinor = r.minor; best = f; r.root = root; r.minor = mn != 0; }
                else if (f > second) { second = f; r.secondRoot = root; r.secondMinor = mn != 0; }
            }
        r.confidence = std::clamp (best - second, 0.0, 1.0);
        r.valid = r.seconds >= 2.0;
        return r;
    }

    Result find (const float* mono, size_t n, double sampleRate)
    {
        Finder f (sampleRate);
        f.push (mono, n);
        return f.result();
    }
}
