#include "maxdsp/AutoFx.h"
#include "maxdsp/Adaa.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <cctype>
#include <functional>

namespace maxdsp::autofx
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;
        inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

        struct Stereo
        {
            std::vector<float> l, r;
            explicit Stereo (size_t n = 0) : l (n, 0.0f), r (n, 0.0f) {}
            size_t size() const { return l.size(); }
            void grow (size_t n) { if (n > l.size()) { l.resize (n, 0.0f); r.resize (n, 0.0f); } }
        };

        // a stretch of the vocal with short fades (no clicks)
        std::vector<float> slice (const float* x, size_t n, double sr, double a, double b)
        {
            const size_t i0 = (size_t) std::clamp (a * sr, 0.0, (double) n), i1 = (size_t) std::clamp (b * sr, (double) i0, (double) n);
            std::vector<float> s (x + i0, x + i1);
            const size_t f = std::min (s.size() / 2, (size_t) (0.004 * sr));
            for (size_t i = 0; i < f; ++i) { const float g = (float) i / (float) f; s[i] *= g; s[s.size() - 1 - i] *= g; }
            return s;
        }
        // equal-power pan, -1 left .. 1 right
        void addAt (Stereo& o, const std::vector<float>& s, size_t at, double gain, double pan)
        {
            o.grow (at + s.size());
            const double a = (pan + 1.0) * 0.25 * pi, gl = gain * std::cos (a) * std::sqrt (2.0), gr = gain * std::sin (a) * std::sqrt (2.0);
            for (size_t i = 0; i < s.size(); ++i) { o.l[at + i] += (float) (s[i] * gl); o.r[at + i] += (float) (s[i] * gr); }
        }
        // a resampled copy (tape-style pitch: an octave up is half as long)
        std::vector<float> repitch (const std::vector<float>& s, double semitones)
        {
            const double r = std::pow (2.0, semitones / 12.0);
            std::vector<float> o ((size_t) ((double) s.size() / r));
            for (size_t i = 0; i < o.size(); ++i)
            {
                const double x = (double) i * r; const size_t j = (size_t) x; const double f = x - (double) j;
                const float a = s[std::min (j, s.size() - 1)], b = s[std::min (j + 1, s.size() - 1)];
                o[i] = (float) (a + (b - a) * f);
            }
            return o;
        }
        // a pitch shift that keeps the length, for doubles and harmonies that must stay on the words: the line is
        // stretched by the pitch ratio (WSOLA - Hann grains, 50 % overlap, each grain's place searched +-tolerance for
        // the best match with the natural continuation of the previous one, so the phase runs on) and then resampled
        // back to its length (which moves the pitch)
        std::vector<float> repitch (const std::vector<float>& s, double semitones);
        std::vector<float> shiftKeep (const std::vector<float>& s, double semitones, double sr)
        {
            if (s.size() < 16 || std::abs (semitones) < 1e-6) return s;
            const double r = std::pow (2.0, semitones / 12.0);
            const size_t N = (size_t) (0.03 * sr) & ~(size_t) 1, Hs = N / 2, tol = N / 4;
            const double Ha = (double) Hs / r;
            const size_t outLen = (size_t) ((double) s.size() * r) + N;
            std::vector<float> st (outLen + N, 0.0f), win (N);
            for (size_t i = 0; i < N; ++i) win[i] = (float) (0.5 - 0.5 * std::cos (2 * pi * (double) i / (double) N));
            auto in = [&] (long i) { return i >= 0 && (size_t) i < s.size() ? s[(size_t) i] : 0.0f; };
            long prev = 0;
            for (size_t k = 0; k * Hs < outLen; ++k)
            {
                const long ideal = (long) std::llround ((double) k * Ha);
                long best = ideal;
                if (k > 0)
                {
                    const long nat = prev + (long) Hs;            // where the previous grain would naturally go on
                    double bestC = -1e30;
                    for (long d = -(long) tol; d <= (long) tol; d += 2)
                    {
                        const long c0 = ideal + d; double c = 0;
                        for (size_t i = 0; i < Hs; i += 4) c += (double) in (c0 + (long) i) * in (nat + (long) i);
                        if (c > bestC) { bestC = c; best = c0; }
                    }
                }
                for (size_t i = 0; i < N; ++i) st[k * Hs + i] += in (best + (long) i) * win[i];
                prev = best;
            }
            st.resize ((size_t) ((double) s.size() * r));
            auto o = repitch (st, semitones);
            o.resize (s.size(), 0.0f);
            // the grains leave it a little late or early (octave down: 15-30 ms): moved back onto the original by the
            // best match of the two 5 ms envelopes (+-40 ms)
            {
                const size_t hop = std::max<size_t> (1, (size_t) (0.005 * sr)), nf = s.size() / hop;
                std::vector<double> ea (nf), eb (nf);
                for (size_t f = 0; f < nf; ++f) for (size_t i = 0; i < hop; ++i) { ea[f] += std::abs (s[f * hop + i]); eb[f] += std::abs (o[f * hop + i]); }
                const long maxL = 8;
                long best = 0; double bestC = -1;
                for (long L = -maxL; L <= maxL; ++L)
                {
                    double c = 0, na = 0, nb = 0;
                    for (long f = 0; f < (long) nf; ++f) { const long g = f + L; if (g < 0 || g >= (long) nf) continue; c += ea[(size_t) f] * eb[(size_t) g]; na += ea[(size_t) f] * ea[(size_t) f]; nb += eb[(size_t) g] * eb[(size_t) g]; }
                    const double cn = c / std::sqrt (na * nb + 1e-20);
                    if (cn > bestC) { bestC = cn; best = L; }
                }
                const long sh = best * (long) hop;          // > 0: the output is late
                if (sh != 0)
                {
                    std::vector<float> m (o.size(), 0.0f);
                    for (long i = 0; i < (long) o.size(); ++i) { const long j = i + sh; if (j >= 0 && j < (long) o.size()) m[(size_t) i] = o[(size_t) j]; }
                    o.swap (m);
                }
            }
            // no cut at either end
            const size_t f = std::min (o.size() / 2, (size_t) (0.008 * sr));
            for (size_t i = 0; i < f; ++i) { const float g = (float) i / (float) f; o[i] *= g; o[o.size() - 1 - i] *= g; }
            return o;
        }
        // RBJ biquads
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
            static Biquad make (int type, double f, double q, double sr)
            {
                Biquad b; const double w = 2 * pi * std::clamp (f, 10.0, sr * 0.45) / sr, c = std::cos (w), al = std::sin (w) / (2 * q);
                double B0, B1, B2, A0 = 1 + al, A1 = -2 * c, A2 = 1 - al;
                if (type == 0) { B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; }        // high-pass
                else if (type == 1) { B0 = al; B1 = 0; B2 = -al; }                            // band-pass (0 dB peak)
                else { B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; }                      // low-pass
                b.b0 = B0 / A0; b.b1 = B1 / A0; b.b2 = B2 / A0; b.a1 = A1 / A0; b.a2 = A2 / A0; return b;
            }
            float run (float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
        };
        std::vector<float> filtered (std::vector<float> s, std::initializer_list<Biquad> chain, double drive = 0.0)
        {
            std::vector<Biquad> f (chain);
            TanhResidualAdaa sat;                      // (2026-11-14, review AE7) band-limited drive
            for (auto& v : s)
            {
                float y = v; for (auto& b : f) y = b.run (y);
                if (drive > 0) y = (float) (sat (y * (1.0 + drive)) / std::tanh (1.0 + drive));
                v = y;
            }
            return s;
        }
        // a small stereo reverb (4-line feedback delay network, Householder mix, damped): ~decay seconds of RT60
        Stereo reverb (const std::vector<float>& in, double sr, double decay, double preDelay, double length)
        {
            const std::array<double, 4> ms { 35.3, 36.7, 33.8, 32.2 };
            std::array<std::vector<float>, 4> line; std::array<size_t, 4> pos {}, len {}; std::array<double, 4> g {}, lp {};
            for (int k = 0; k < 4; ++k)
            {
                len[k] = (size_t) (ms[k] * 1.0e-3 * sr * 1.9);
                line[k].assign (len[k], 0.0f);
                g[k] = std::pow (10.0, -3.0 * (double) len[k] / (decay * sr));
            }
            const size_t pd = (size_t) (preDelay * sr), total = (size_t) (length * sr);
            Stereo o (total);
            // input diffusion: two all-passes
            std::array<std::vector<float>, 2> ap { std::vector<float> ((size_t) (0.0047 * sr) + 1), std::vector<float> ((size_t) (0.0113 * sr) + 1) };
            std::array<size_t, 2> app {};
            for (size_t i = 0; i < total; ++i)
            {
                double x = (i >= pd && i - pd < in.size()) ? in[i - pd] : 0.0;
                for (int a = 0; a < 2; ++a)
                {
                    auto& b = ap[a]; const double d = b[app[a]], y = -0.6 * x + d;
                    b[app[a]] = (float) (x + 0.6 * y); app[a] = (app[a] + 1) % b.size(); x = y;
                }
                std::array<double, 4> out {};
                double sum = 0;
                for (int k = 0; k < 4; ++k) { out[k] = line[k][pos[k]]; sum += out[k]; }
                for (int k = 0; k < 4; ++k)
                {
                    double v = out[k] - 0.5 * sum;                                   // Householder
                    lp[k] += 0.35 * (v - lp[k]);                                     // damping (~6 kHz at 44.1)
                    line[k][pos[k]] = (float) (x * 0.5 + lp[k] * g[k]);
                    pos[k] = (pos[k] + 1) % len[k];
                }
                o.l[i] = (float) (out[0] + out[2]) * 0.6f; o.r[i] = (float) (out[1] + out[3]) * 0.6f;
            }
            return o;
        }
        // from `end` samples on (the next phrase starts there) the throw steps back under the voice: -10 dB, a 20 ms ramp
        // (as a ducked FX return does) - the measured echoes fill the gap and go on, quieter, under the next line
        void duckAt (Stereo& o, size_t end, double sr)
        {
            if (end >= o.size()) return;
            const size_t f = (size_t) (0.02 * sr);
            const float low = 0.316f;
            for (size_t i = end; i < o.size(); ++i)
            {
                const float t = std::min (1.0f, (float) (i - end) / (float) f), g = 1.0f + (low - 1.0f) * t;
                o.l[i] *= g; o.r[i] *= g;
            }
        }
        double peakDb (const std::vector<float>& s) { float p = 0; for (auto v : s) p = std::max (p, std::abs (v)); return 20 * std::log10 (p + 1e-9); }
    }

    const char* styleName (Style s)
    {
        switch (s)
        {
            case Style::autoByTempo: return "Auto";   case Style::energetic: return "Energetic"; case Style::classic: return "Classic";
            case Style::pop: return "Pop";            case Style::trap: return "Trap";           case Style::rnb: return "R&B";
            case Style::dance: return "Dance";        case Style::reference: return "Reference";  default: return "Manual";
        }
    }
    Style resolveStyle (Style s, const TempoMap& tm, double length)
    {
        if (s != Style::autoByTempo) return s;
        if (! tm.toBeats || ! tm.toSeconds) return Style::energetic;
        const double mid = length * 0.5, beat = tm.toSeconds (tm.toBeats (mid) + 1.0) - mid;
        return beat > 0 ? styleForTempo (60.0 / beat) : Style::energetic;
    }
    Style styleForTempo (double bpm)
    {
        return bpm < 85.0 ? Style::classic : bpm < 105.0 ? Style::rnb : bpm < 128.0 ? Style::pop : Style::energetic;
    }

    namespace
    {
        // a style's weight of each kind (0: never) and of each of its tempo choices (in choices() order)
        // ... and how its FX sound: the delay's repeats, its return filter, the reverb's decay and pre-delay, the slap of
        // a double, and how many throws a minute it aims at (the 24 measured works: median 8.8, 1 - 13.6)
        struct StyleTable
        {
            double kind[numKinds]; std::vector<double> choice[numKinds]; std::vector<double> filter;
            int delayTaps = 4; double echoHp = 0, echoLp = 9000, reverbDecay = 1.8, reverbPre = 0.0, slapMs = 12, perMinute = 8.8;
            std::vector<double> tapsShare;          // the share of throws with 1, 2, 3 ... echoes (else always delayTaps)
            bool holdRate = false;                  // keep to perMinute (the measured rate) whatever the density
        };
        const StyleTable& table (Style st)
        {
            static const StyleTable energetic {
                { 3, 2, 1.5, 2, 2, 0.6, 1.5,   2, 1, 1, 0.5, 2, 0.5,   0.7, 1.2,   0.8, 1.5 },
                { { 2, 0, 1, 2, 0, 0, 0 }, { 2, 0, 1 }, { 2, 1, 0 }, { 2, 1, 0 }, { 1, 2, 1 }, { 0, 1, 0 }, { 2, 1, 0 },
                  { 2, 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 1, 0 }, { 2, 0, 1 }, { 1, 0, 0, 1 },   { 2, 1, 0 }, { 1, 0, 2 },   { 1, 2, 1 }, { 3, 1, 1 } },
                { 2, 1, 2 },  3, 300, 8500, 1.4, 0.020, 12, 11.0, {}, false };
            static const StyleTable classic {
                { 3, 0.8, 0.5, 1, 0, 2.5, 0.7,   1, 1, 1, 2, 0, 1.5,   1.5, 0.8,   1.5, 0 },
                { { 2, 2, 0, 0, 1, 0.5, 0.5 }, { 0, 1, 0 }, { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 0 }, { 2, 0, 1 }, { 0, 1, 1 },
                  { 0, 1, 0 }, { 1, 0 }, { 1, 0 }, { 1, 0, 1 }, { 0, 0, 0 }, { 1, 1, 1, 0 },   { 0, 1, 1 }, { 1, 1, 0 },   { 1, 2, 1 }, { 1, 1, 0 } },
                { 1, 2, 0 },  4, 150, 7000, 2.4, 0.050, 15, 6.0, {}, false };
            // (choices: delay 1/4 1/2 1/8. 1/8 | ping 1/8 1/4 1/8T | pitch +12 -12 -24 | word 1/4 1/2 bar | stutter 1/8 1/16 1/8T
            //  | reverb bar 2b 4b | pan 1/4 1/2 bar | echo 1/8 1/4 1/8. | octave -12 +12 | whisper wide centre | bed 1/4 1/8 1/2
            //  | gate 1/16 1/8 1/8T | harmony 5th 3rd 6th 8ve | swell beat 2b bar | fill 1/4 1/2 1/8)
            static const StyleTable pop {
                { 3, 1.5, 0.5, 1.5, 0.7, 1.5, 1,   1.5, 0.7, 1, 1, 0.5, 1.5,   1, 1,   1, 1.2 },
                { { 2, 1, 3, 0, 0, 0, 0.3 }, { 1, 1, 0 }, { 1, 0, 0 }, { 2, 1, 0 }, { 1, 1, 0 }, { 1, 2, 0 }, { 0, 2, 1 },
                  { 1, 1, 2 }, { 1, 1 }, { 1, 0 }, { 1, 0, 1 }, { 1, 1, 0 }, { 1, 2, 1, 0 },   { 0, 1, 1 }, { 1, 1, 0 },   { 1, 2, 1 }, { 3, 1, 1 } },
                { 1, 1, 0 },  2, 250, 9000, 1.8, 0.030, 12, 9.0, {}, false };
            static const StyleTable trap {
                { 3, 2, 2, 1.5, 1.5, 0.5, 1.5,   2, 2, 1, 0.3, 1.5, 0.3,   0.3, 1.5,   0.6, 1.5 },
                { { 2, 0, 2, 2, 0, 0, 0 }, { 2, 1, 1 }, { 0, 2, 1 }, { 2, 1, 0 }, { 1, 2, 2 }, { 0, 1, 0 }, { 2, 1, 0 },
                  { 2, 1, 1 }, { 3, 0 }, { 1, 0 }, { 0, 1, 0 }, { 2, 1, 1 }, { 0, 1, 0, 0 },   { 1, 0, 0 }, { 1, 0, 2 },   { 1, 2, 1 }, { 1, 2, 0 } },
                { 1, 0, 2 },  3, 400, 8000, 1.0, 0.020, 12, 11.0, {}, false };
            static const StyleTable rnb {
                { 3, 1, 0.3, 1, 0.3, 2, 0.7,   1, 0.7, 1.5, 1.5, 0.3, 2,   1.2, 1,   1.5, 0.5 },
                { { 2, 1, 3, 0, 0, 0, 0.5 }, { 0, 1, 0 }, { 0, 1, 0 }, { 0, 1, 1 }, { 0, 0, 1 }, { 2, 0, 1 }, { 0, 1, 1 },
                  { 0, 1, 1 }, { 1, 0 }, { 1, 1 }, { 1, 0, 1 }, { 0, 1, 1 }, { 1, 2, 1, 0 },   { 0, 1, 1 }, { 1, 1, 0 },   { 1, 2, 1 }, { 3, 1, 1 } },
                { 0, 2, 0 },  3, 200, 7500, 2.0, 0.040, 40, 8.0, {}, false };
            static const StyleTable dance {
                { 3, 2, 1, 2, 2, 1.5, 1.5,   1, 1, 0.7, 1, 2, 0.5,   1.5, 1,   1.2, 2.5 },
                { { 1, 1, 3, 1, 0.5, 0, 0 }, { 1, 1, 0 }, { 2, 0, 0 }, { 1, 1, 1 }, { 1, 2, 0 }, { 1, 1, 0 }, { 1, 1, 1 },
                  { 1, 1, 1 }, { 1, 1 }, { 1, 0 }, { 1, 1, 0 }, { 2, 1, 0 }, { 1, 0, 0, 1 },   { 1, 1, 1 }, { 1, 1, 1 },   { 1, 2, 1 }, { 3, 1, 1 } },
                { 2, 1, 0 },  3, 300, 9000, 1.6, 0.025, 12, 10.0, {}, false };
            // the 24 measured works (docs/fxideas/voice_fx_findings.json)
            static const StyleTable reference = []
            {
                StyleTable t {
                    // a minute of the works: 8.8 delay throws, ~1.8 stutters (43 in 24 one-minute works), ~0.7 reverb tails (17);
                    // the ducking FX were not in the works - added on the user's word (2026-11-10 15:16: "Reference too")
                    { 8.8, 0, 0.3, 0.3, 1.8, 0.7, 0,   0.3, 0.7, 1, 0.3, 0, 0.2,   0.1, 0.5,   0.5, 0.35 },
                    { { 68, 48, 6, 24, 23, 14, 7 }, { 1, 1, 1 }, { 1, 1, 1 }, { 2, 1, 0 }, { 1, 1, 0.5 }, { 1, 1, 0.5 }, { 1, 1, 1 },
                      { 1, 1, 0 }, { 1, 1 }, { 1, 1 }, { 1, 0, 1 }, { 1, 1, 0 }, { 1, 1, 1, 1 },   { 1, 1, 0 }, { 1, 1, 0 } ,   { 1, 2, 1 }, { 3, 1, 1 } },
                    { 1, 1, 0 },  1, 190, 5600, 1.8, 0.0, 12, 11.3, {}, false };   // (HP 190 / LP 5.6 kHz: -1.5 dB at 250 Hz, -1.0 at 4k, -7.1 at 8k; measured -1.2, -2.7, -6.5)
                t.tapsShare = { 215, 42, 12, 4, 2 };
                t.holdRate = true;
                return t;
            }();
            static const StyleTable manual {
                { 3, 1.5, 1, 1.5, 1, 1, 1,   1, 1, 1, 1, 1, 1,   1, 1,   1, 1 }, {}, {}, 4, 0, 9000, 1.8, 0.0, 12, 8.8, {}, false };
            switch (st)
            {
                case Style::classic: return classic; case Style::energetic: return energetic; case Style::pop: return pop;
                case Style::trap: return trap;       case Style::rnb: return rnb;             case Style::dance: return dance;
                case Style::reference: return reference;
                default: return manual;
            }
        }
        template <class Rng> int pick (const std::vector<double>& w, Rng& rng)
        {
            double tot = 0; for (auto v : w) tot += std::max (0.0, v);
            if (tot <= 0) return -1;
            double r = std::uniform_real_distribution<double> (0.0, tot) (rng);
            for (size_t i = 0; i < w.size(); ++i) { r -= std::max (0.0, w[i]); if (r <= 0 && w[i] > 0) return (int) i; }
            for (size_t i = w.size(); i-- > 0;) if (w[i] > 0) return (int) i;
            return -1;
        }
    }

    std::vector<float> shiftKeepLength (const std::vector<float>& x, double st, double sr) { return shiftKeep (x, st, sr); }

    namespace
    {
        // the pitch of a 40 ms frame at 11025 Hz (normalised autocorrelation, 80-900 Hz); 0 when it is not clear
        double frameHz (const std::vector<float>& d, size_t at, double dsr)
        {
            const size_t W = (size_t) (0.04 * dsr), lo = (size_t) (dsr / 900.0), hi = (size_t) (dsr / 80.0);
            if (at + W + hi >= d.size()) return 0.0;
            double e0 = 0; for (size_t i = 0; i < W; ++i) e0 += (double) d[at + i] * d[at + i];
            if (e0 < 1e-7) return 0.0;
            double best = 0; size_t bl = 0;
            std::vector<double> r (hi + 1, 0.0);
            for (size_t l = lo; l <= hi; ++l)
            {
                double c = 0, e1 = 0;
                for (size_t i = 0; i < W; ++i) { c += (double) d[at + i] * d[at + i + l]; e1 += (double) d[at + i + l] * d[at + i + l]; }
                r[l] = c / std::sqrt (e0 * e1 + 1e-20);
            }
            // the first lag that comes within 90 % of the best (avoids octave-low picks)
            for (size_t l = lo; l <= hi; ++l) best = std::max (best, r[l]);
            if (best < 0.6) return 0.0;
            for (size_t l = lo + 1; l < hi; ++l) if (r[l] >= 0.9 * best && r[l] >= r[l - 1] && r[l] >= r[l + 1]) { bl = l; break; }
            if (bl == 0) return 0.0;
            const double a = r[bl - 1], b = r[bl], c = r[bl + 1], den = a - 2 * b + c;
            const double off = std::abs (den) > 1e-12 ? 0.5 * (a - c) / den : 0.0;
            return dsr / ((double) bl + off);
        }
        std::vector<float> down4 (const float* x, size_t n)
        {
            std::vector<float> d (n / 4);
            for (size_t i = 0; i < d.size(); ++i) d[i] = 0.25f * (x[4 * i] + x[4 * i + 1] + x[4 * i + 2] + x[4 * i + 3]);
            return d;
        }
        std::vector<double> pitches (const float* x, size_t n, double sr, std::vector<double>* weights = nullptr)
        {
            // to about 11 kHz (a 4-sample mean is enough for an 80-900 Hz pitch), 20 ms hops
            const int f = sr > 60000 ? 8 : 4;
            std::vector<float> d;
            if (f == 4) d = down4 (x, n);
            else { d.resize (n / 8); for (size_t i = 0; i < d.size(); ++i) { float a = 0; for (int k = 0; k < 8; ++k) a += x[8 * i + (size_t) k]; d[i] = a / 8.0f; } }
            const double dsr = sr / f;
            std::vector<double> out;
            const size_t hop = (size_t) (0.02 * dsr);
            for (size_t at = 0; hop > 0 && at + (size_t) (0.04 * dsr) + (size_t) (dsr / 80.0) < d.size(); at += hop)
            {
                const double hz = frameHz (d, at, dsr);
                if (hz <= 0) continue;
                out.push_back (hz);
                if (weights) { double e = 0; for (size_t i = 0; i < (size_t) (0.04 * dsr); ++i) e += (double) d[at + i] * d[at + i]; weights->push_back (std::sqrt (e)); }
            }
            return out;
        }
        int pcOf (double hz) { const int m = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0)); return ((m % 12) + 12) % 12; }
    }

    Key estimateKey (const float* x, size_t n, double sr)
    {
        std::vector<double> w;
        auto hz = pitches (x, n, sr, &w);
        Key k;
        if (hz.size() < 10) return k;
        double hist[12] = {};
        for (size_t i = 0; i < hz.size(); ++i) hist[pcOf (hz[i])] += w[i];
        static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        auto corr = [&] (const double* prof, int t)
        {
            double mx = 0, my = 0; for (int i = 0; i < 12; ++i) { mx += hist[i]; my += prof[i]; } mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i) { const double a = hist[(i + t) % 12] - mx, b = prof[i] - my; sxy += a * b; sxx += a * a; syy += b * b; }
            return sxy / std::sqrt (sxx * syy + 1e-20);
        };
        double best = -2;
        for (int t = 0; t < 12; ++t)
        {
            if (const double c = corr (maj, t); c > best) { best = c; k.tonic = t; k.minor = false; }
            if (const double c = corr (mnr, t); c > best) { best = c; k.tonic = t; k.minor = true; }
        }
        return k;
    }

    double noteHz (const float* x, size_t n, double sr)
    {
        auto hz = pitches (x, n, sr);
        if (hz.empty()) return 0.0;
        std::nth_element (hz.begin(), hz.begin() + (long) (hz.size() / 2), hz.end());
        return hz[hz.size() / 2];
    }

    int diatonicShift (double hz, int steps, Key key)
    {
        static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[7] = { 0, 2, 3, 5, 7, 8, 10 };
        if (key.tonic < 0 || hz <= 0)
        {
            static const int plain[8] = { 0, 2, 4, 5, 7, 9, 11, 12 };      // no key: a major scale from the note
            return steps >= 0 && steps < 8 ? plain[steps] : 12 * (steps / 7);
        }
        const int* sc = key.minor ? mnr : maj;
        const int rel = ((pcOf (hz) - key.tonic) % 12 + 12) % 12;
        int deg = 0, bestD = 99;
        for (int d = 0; d < 7; ++d) { const int dd = std::abs (sc[d] - rel); const int dist = std::min (dd, 12 - dd); if (dist < bestD) { bestD = dist; deg = d; } }
        if (steps == 7) return 12;                                  // an octave is an octave
        int off = rel - sc[deg]; if (off > 6) off -= 12; if (off < -6) off += 12;   // how far the note is off the scale
        const int t = deg + steps;
        int semis = sc[t % 7] + 12 * (t / 7) - sc[deg] - off;
        // only consonant sizes: a third 3-4, a fifth 7 (the scale's own diminished fifth too), a sixth 8-9
        auto fit = [&] (int lo, int hi) { if (semis < lo) semis = lo; if (semis > hi) semis = hi; };
        if (steps == 2) fit (3, 4);
        else if (steps == 4) fit (7, 7);
        else if (steps == 5) fit (8, 9);
        return semis;
    }

    std::vector<Event> mergeLocked (const std::vector<Event>& locked, std::vector<Event> fresh)
    {
        std::vector<Event> out (locked);
        for (auto& e : fresh)
            if (std::none_of (locked.begin(), locked.end(), [&] (const Event& l) { return l.phrase == e.phrase && l.slot() == e.slot(); }))
                out.push_back (std::move (e));
        std::sort (out.begin(), out.end(), [] (const Event& a, const Event& b) { return a.start < b.start; });
        return out;
    }

    double sectionWeight (const std::string& name)
    {
        std::string s; for (char c : name) s += (char) std::tolower ((unsigned char) c);
        for (const char* w : { "chorus", "hook", "naqarot", "pripev", "drop", "refrain", "nakarot" }) if (s.find (w) != std::string::npos) return 1.4;
        for (const char* w : { "verse", "kuplet", "couplet", "intro", "outro" }) if (s.find (w) != std::string::npos) return 0.7;
        return 1.0;
    }

    const char* kindName (Kind k)
    {
        static const char* n[] = { "DELAY", "PING-PONG", "PITCH", "WORD REPEAT", "STUTTER", "REVERB", "AUTO-PAN",
                                   "WORD ECHO", "OCTAVE", "WHISPER", "BED", "GATE", "HARMONY", "REVERSE SWELL", "FILL",
                                   "DUCKED WASH", "PUMP" };
        return k >= 0 && k < numKinds ? n[k] : "FX";
    }

    std::vector<std::pair<std::string, double>> choices (Kind k, int bpb)
    {
        switch (k)
        {
            case delayThrow:  return { { "1/4", 1.0 }, { "1/2", 2.0 }, { "1/8.", 0.75 }, { "1/8", 0.5 },       // (1/8. = a dotted eighth)
                                       { "1 bar", (double) bpb }, { "1/2.", 3.0 }, { "1/4.", 1.5 } };
            case pingPong:    return { { "1/8", 0.5 }, { "1/4", 1.0 }, { "1/8T", 1.0 / 3.0 } };
            case pitchEcho:   return { { "+12", 12.0 }, { "-12", -12.0 }, { "-24", -24.0 } };    // semitones (echoes 1/4 apart)
            case wordRepeat:  return { { "1/4", 1.0 }, { "1/2", 2.0 }, { "1 bar", (double) bpb } };
            case stutter:     return { { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/8T", 1.0 / 3.0 } };
            case reverbThrow: return { { "1 bar", (double) bpb }, { "2 beat", 2.0 }, { "4 beat", 4.0 } };  // how long the tail rings
            case autoPan:     return { { "1/4", 1.0 }, { "1/2", 2.0 }, { "1 bar", (double) bpb } };       // one sweep L -> R
            case wordEcho:    return { { "1/8", 0.5 }, { "1/4", 1.0 }, { "1/8.", 0.75 } };
            case octaveDouble:return { { "-12", -12.0 }, { "+12", 12.0 } };                            // semitones, last two words
            case whisperDouble:return { { "wide", 0.6 }, { "centre", 0.0 } };                           // pan
            case bed:         return { { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/2", 2.0 } };               // its delay
            case gateChop:    return { { "1/16", 0.25 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 } };
            case harmony:     return { { "5th", 4.0 }, { "3rd", 2.0 }, { "6th", 5.0 }, { "8ve", 7.0 } };  // scale steps up, in the key
            case reverseSwell:return { { "1 beat", 1.0 }, { "2 beat", 2.0 }, { "1 bar", (double) bpb } };  // how long it swells
            case gapFill:     return { { "1/4", 1.0 }, { "1/2", 2.0 }, { "1/8", 0.5 } };
            case duckedWash:  return { { "-12 dB", -12.0 }, { "-18 dB", -18.0 }, { "-24 dB", -24.0 } };   // how far it ducks under the next line
            case beatPump:    return { { "1/4", 1.0 }, { "1/2", 2.0 }, { "1/8", 0.5 } };                  // the pump's step
            default: return {};
        }
    }

    TempoMap TempoMap::constant (double bpm, double first, int bpb)
    {
        TempoMap m; m.beatsPerBar = std::max (1, bpb);
        bpm = std::isfinite (bpm) ? std::clamp (bpm, 20.0, 400.0) : 120.0;
        m.toBeats = [bpm, first] (double t) { return (t - first) * bpm / 60.0; };
        m.toSeconds = [bpm, first] (double b) { return first + b * 60.0 / bpm; };
        return m;
    }

    std::vector<Phrase> findPhrases (const float* x, size_t n, double sr)
    {
        std::vector<Phrase> out;
        if (! (sr > 0)) return out;
        const size_t hop = (size_t) std::lround (0.01 * sr);
        if (hop == 0 || n < hop * 10) return out;
        const double fs = (double) hop / sr;              // a frame's length in seconds (exact at any rate)
        const size_t frames = n / hop;
        std::vector<double> env (frames);
        for (size_t f = 0; f < frames; ++f)
        {
            double p = 0; for (size_t i = 0; i < hop; ++i) { const double v = x[f * hop + i]; if (std::isfinite (v)) p += v * v; }
            env[f] = 10.0 * std::log10 (p / (double) hop + 1e-12);
        }
        std::vector<double> sorted (env); std::sort (sorted.begin(), sorted.end());
        const double p95 = sorted[(size_t) (0.95 * (double) (frames - 1))], p10 = sorted[(size_t) (0.10 * (double) (frames - 1))];
        // nothing sung: under -60 dBFS (silence, bleed), or no level changes at all (a steady noise - a voice has gaps)
        if (p95 < -60.0 || p95 - p10 < 10.0) return out;
        std::vector<double> loud; for (auto v : env) if (v > p95 - 30.0) loud.push_back (v);
        std::sort (loud.begin(), loud.end());
        const double voice = loud.empty() ? p95 : loud[loud.size() / 2];
        const double on = std::max (voice - 18.0, -60.0);
        // runs of sung frames, short gaps bridged
        std::vector<std::pair<size_t, size_t>> runs;
        for (size_t f = 0; f < frames;)
        {
            if (! (env[f] > on)) { ++f; continue; }
            size_t g = f; while (g < frames && env[g] > on) ++g;
            if (! runs.empty() && (double) (f - runs.back().second) * fs < 0.12) runs.back().second = g;
            else runs.push_back ({ f, g });
            f = g;
        }
        // a long run is several lines sung with only a breath between them: split where it stays 12 dB under the voice
        // for 0.15 s or more (a word's own dips are shorter; the measured echoes land in dips of 16 dB, median)
        {
            std::vector<std::pair<size_t, size_t>> split;
            const double low = voice - 12.0;
            const size_t minLen = (size_t) std::ceil (0.15 / fs);
            for (auto [a, b] : runs)
            {
                size_t from = a, f = a;
                while (f < b)
                {
                    if (env[f] < low)
                    {
                        size_t g = f; while (g < b && env[g] < low) ++g;
                        if (g - f >= minLen && f > from && g < b) { split.push_back ({ from, f }); from = g; }
                        f = g;
                    }
                    else ++f;
                }
                split.push_back ({ from, b });
            }
            runs.swap (split);
        }
        auto dipBefore = [&] (double from, double to, double depth)
        {
            // the last frame in [from, to] that sits `depth` dB under the loudest frame after it (within 80 ms)
            const size_t a = (size_t) std::max (0.0, from / fs), b = (size_t) std::max (0.0, to / fs);
            for (size_t f = std::min (b, frames - 1); f > a; --f)
            {
                double after = -200; for (size_t k = f + 1; k < std::min (frames, f + 9); ++k) after = std::max (after, env[k]);
                double before = -200; for (size_t k = f > 8 ? f - 8 : 0; k < f; ++k) before = std::max (before, env[k]);
                if (after - env[f] >= depth && before - env[f] >= depth * 0.5) return (double) f * fs;
            }
            return -1.0;
        };
        for (auto [a, b] : runs)
        {
            Phrase p; p.start = (double) a * fs; p.end = (double) b * fs;
            if (p.end - p.start < 0.2) continue;
            // the last syllable: a 4 dB dip, else a 2.5 dB one (a sung legato), else 0.35 s before the end
            double syl = dipBefore (std::max (p.start, p.end - 0.7), p.end - 0.08, 4.0);
            if (syl < 0) syl = dipBefore (std::max (p.start, p.end - 0.7), p.end - 0.08, 2.5);
            p.lastSyllable = syl >= 0 ? syl : std::max (p.start, p.end - 0.35);
            const double word = dipBefore (std::max (p.start, p.end - 1.3), p.lastSyllable - 0.05, 8.0);
            p.lastWord = word >= 0 ? word : std::max (p.start, std::min (p.lastSyllable, p.end - 0.6));
            // word starts: a local dip 6 dB under what follows (within 80 ms) and 3 dB under what came before, 0.15 s apart
            p.words.push_back (p.start);
            for (size_t f = a + 5; f + 5 < b; ++f)
            {
                if (env[f] > env[f - 1] || env[f] > env[f + 1]) continue;
                double after = -200, before = -200;
                for (size_t k = f + 1; k < std::min (frames, f + 9); ++k) after = std::max (after, env[k]);
                for (size_t k = f > 8 ? f - 8 : 0; k < f; ++k) before = std::max (before, env[k]);
                const double t = (double) f * fs;
                if (after - env[f] >= 6.0 && before - env[f] >= 3.0 && t - p.words.back() >= 0.15 && p.end - t >= 0.1) p.words.push_back (t);
            }
            out.push_back (p);
        }
        return out;
    }

    std::vector<Event> generate (const float* x, size_t n, double sr, const std::vector<Phrase>& ph, const TempoMap& tm,
                                 const Settings& s, const std::function<bool (double)>& sectionEnd,
                                 const std::function<double (double)>& sectionDensity)
    {
        auto partWeight = [&] (double t) { return sectionDensity ? std::clamp (sectionDensity (t), 0.0, 3.0) : 1.0; };
        std::vector<Event> events;
        std::mt19937 rng (s.seed);
        std::uniform_real_distribution<double> uni (0.0, 1.0);
        // the kinds in play: the enabled ones, a seeded `variety` of them
        // the style: Auto decides it at each phrase by the tempo there (a song that slows down gets the classic FX there)
        auto beatLen = [&] (double t) { const double b = tm.toSeconds (tm.toBeats (t) + 1.0) - t; return std::isfinite (b) && b > 1e-3 ? std::min (b, 4.0) : 0.5; };
        auto styleAt = [&] (double t)
        {
            if (s.style != Style::autoByTempo) return s.style;
            return styleForTempo (60.0 / beatLen (t));
        };
        Style style = resolveStyle (s.style, tm, (double) n / sr);
        auto weight = [&] (Kind k) { return table (style).kind[k]; };
        // a kind can be in play when the style (either of them, in Auto) uses it
        auto poolWeight = [&] (Kind k)
        {
            if (s.style != Style::autoByTempo) return weight (k);
            double w = 0; for (auto st : { Style::energetic, Style::classic, Style::pop, Style::rnb }) w = std::max (w, table (st).kind[k]);
            return w;
        };
        // a seeded draw of `count` kinds among the enabled ones of [from, to), by the style's weights
        auto drawPool = [&] (int from, int to, int count)
        {
            std::vector<Kind> all, out; std::vector<double> w;
            for (int k = from; k < to; ++k) if (s.on[k] && poolWeight ((Kind) k) > 0) { all.push_back ((Kind) k); w.push_back (poolWeight ((Kind) k)); }
            for (int c = 0; c < std::max (1, count) && ! all.empty(); ++c)
            {
                const int i = pick (w, rng); if (i < 0) break;
                out.push_back (all[(size_t) i]); all.erase (all.begin() + i); w.erase (w.begin() + i);
            }
            return out;
        };
        // the FX's tempo choice: the style picks it (weighted), manual takes the one set
        auto choiceOf = [&] (Kind k, size_t nChoices)
        {
            const auto& tab = table (style);
            if (style != Style::manual && k < numKinds && tab.choice[k].size() == nChoices)
                if (const int i = pick (tab.choice[k], rng); i >= 0) return (size_t) i;
            return (size_t) std::clamp (s.choice[k], 0, (int) nChoices - 1);
        };
        auto filterOf = [&]
        {
            const auto& tab = table (style);
            if (style != Style::manual && tab.filter.size() == 3) if (const int i = pick (tab.filter, rng); i >= 0) return i;
            return std::clamp (s.wordFilter, 0, 2);
        };
        Key key { s.keyTonic, s.keyMinor };
        if (key.tonic < 0 && s.on[harmony]) key = estimateKey (x, n, sr);
        std::vector<Kind> pool = drawPool (0, firstUnderVoice, s.variety);
        // the measured recipe: the delay throw is by far the most common
        // (it takes the last place when the pool is full, so Variety stays the number of kinds)
        if (s.on[delayThrow] && std::find (pool.begin(), pool.end(), delayThrow) == pool.end())
        {
            if ((int) pool.size() >= std::max (1, s.variety) && ! pool.empty()) pool.back() = delayThrow;
            else pool.push_back (delayThrow);
        }
        // a time `beats` beats after `t`, through the tempo map (right across tempo changes)
        auto after = [&] (double t, double beats) { return tm.toSeconds (tm.toBeats (t) + beats); };
        auto nextGrid = [&] (double t, double div)            // the first grid line of `div` beats at or after t
        {
            const double b = tm.toBeats (t); return tm.toSeconds (std::ceil (b / div - 1e-6) * div);
        };

        int motif[4] = { -1, -1, -1, -1 }, lastKind = -1;
        double tokens = 1.0, lastT = 0.0;
        for (size_t i = 0; i < ph.size() && ! pool.empty(); ++i)
        {
            if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
            const auto& p = ph[i];
            style = styleAt (p.end);
            const double beat = beatLen (p.end);
            const double gapEnd = i + 1 < ph.size() ? ph[i + 1].start : p.end + 4.0 * beat;
            // (Reference: an echo also goes into a breath - the works' echoes land in any dip, and go on under the next line)
            if ((gapEnd - p.end) / beat < (table (styleAt (p.end)).holdRate ? std::min (s.minGapBeats, 0.25) : s.minGapBeats)) continue;
            const bool big = sectionEnd && sectionEnd (p.end);
            // a longer gap more likely gets one (it is there to be filled; "less is more" in the short ones)
            const double gapB = (gapEnd - p.end) / beat, gapFactor = std::clamp (0.6 + 0.2 * gapB, 0.6, 1.4);
            // the 4th line of a block of four is a block's end: a bigger FX, and more likely
            const int line = (int) (i % 4);
            const bool blockEnd = line == 3;
            const double dens = table (style).holdRate ? 1.0 : s.density;     // (Reference: the rate below decides how many)
            if (! big && uni (rng) > std::min (1.0, dens * partWeight (p.end) * gapFactor * (blockEnd ? 1.3 : 1.0))) continue;
            // the measured rate (Reference): a throw is spent from a bucket that fills at perMinute (the density
            // scales it: 100 % = the works' 8.8 a minute)
            if (table (style).holdRate)
            {
                const double rate = table (style).perMinute / 60.0 * std::max (0.0, s.density / 0.7);
                tokens = std::min (2.0, tokens + (p.end - lastT) * rate);
                lastT = p.end;
                if (tokens < 1.0 && ! big) continue;
                tokens -= 1.0;
            }
            const size_t made = events.size();
            // the kind: the same as the same line of the last block, mostly (a mix repeats its throws - the chorus's
            // lines get theirs each time), else weighted among the pool (a section's / block's end: the bigger ones);
            // a colour (not the delay) is not used on two lines in a row
            Kind k = pool[0];
            {
                std::vector<Kind> cands;
                for (auto c : pool) if (weight (c) > 0) cands.push_back (c);
                if (cands.empty()) continue;                          // nothing of the pool fits this phrase's style
                const bool canRepeat = motif[line] >= 0 && std::find (cands.begin(), cands.end(), (Kind) motif[line]) != cands.end();
                if (canRepeat && ! big && uni (rng) < 0.6) k = (Kind) motif[line];
                else
                {
                    if (big || blockEnd)
                    {
                        std::vector<Kind> bigOnes;
                        for (auto c : cands) if (c == reverbThrow || c == stutter || c == wordRepeat || c == pingPong) bigOnes.push_back (c);
                        if (! bigOnes.empty() && (big || uni (rng) < 0.6)) cands = bigOnes;
                    }
                    if (cands.size() > 1 && lastKind >= 0 && lastKind != delayThrow)
                        cands.erase (std::remove (cands.begin(), cands.end(), (Kind) lastKind), cands.end());
                    std::vector<double> cw; for (auto c : cands) cw.push_back (weight (c));
                    const int ci = pick (cw, rng);
                    if (ci < 0) continue;
                    k = cands[(size_t) ci];
                }
                motif[line] = (int) k;
                lastKind = (int) k;
            }
            const auto ch = choices (k, tm.beatsPerBar);
            const auto& cv = ch[choiceOf (k, ch.size())];
            const int wordFilter = filterOf();
            const double lvl = s.levelDb + (big ? 2.0 : 0.0);
            auto syl = slice (x, n, sr, p.lastSyllable, p.end + 0.03);
            auto word = slice (x, n, sr, p.lastWord, p.end + 0.03);
            Event e; e.kind = k; e.phrase = (int) i; e.label = std::string (kindName (k)) + " " + cv.first;
            Stereo o;
            auto finish = [&] (double start, bool cut)
            {
                e.start = start;
                if (cut && s.duck)
                {
                    if (gapEnd > start) duckAt (o, (size_t) std::lround ((gapEnd - start) * sr), sr);
                    else for (size_t j = 0; j < o.size(); ++j) { o.l[j] *= 0.316f; o.r[j] *= 0.316f; }   // it starts in the next phrase: under it
                }
                e.left = std::move (o.l); e.right = std::move (o.r);
                if (! e.left.empty()) events.push_back (std::move (e));
            };
            switch (k)
            {
                case delayThrow:
                {
                    // a long delay that would first echo inside the next phrase: the 1/4 instead (the echo belongs in the gap)
                    // a note value whose first echo would land inside the next phrase: another one the style uses that
                    // lands in the gap (by the same weights - so the shares stay as measured where the gaps allow),
                    // else the 1/4
                    double div = cv.second;
                    if (div > 0.5 && after (p.lastSyllable, div) >= gapEnd - 0.05)
                    {
                        const auto& w0 = table (style).choice[delayThrow];
                        std::vector<double> w (ch.size(), 0.0);
                        for (size_t c = 0; c < ch.size(); ++c)
                            if (after (p.lastSyllable, ch[c].second) < gapEnd - 0.05) w[c] = style != Style::manual && w0.size() == ch.size() ? w0[c] : 1.0;
                        const int c = pick (w, rng);
                        const auto& alt = c >= 0 ? ch[(size_t) c] : ch[0];
                        div = alt.second; e.label = std::string (kindName (k)) + " " + alt.first;
                    }
                    const double t0 = after (p.lastSyllable, div);
                    // the style's repeats and return filter (the measured echoes: about flat, -6 dB at 8 kHz; the guides:
                    // a high-pass on the return); each later tap a little darker
                    const auto& tb = table (style);
                    int taps = std::clamp (tb.delayTaps, 1, 6);
                    if (! tb.tapsShare.empty()) taps = 1 + std::max (0, pick (tb.tapsShare, rng));
                    const double hp = tb.echoHp > 20 ? tb.echoHp : 0.0;
                    for (int tap = 0; tap < taps; ++tap)
                    {
                        const double t = after (p.lastSyllable, div * (tap + 1));
                        if (t >= p.end + 2.0 * tm.beatsPerBar * beat || t - t0 > 8.0) break;
                        auto src = hp > 0 ? filtered (syl, { Biquad::make (0, hp, 0.707, sr), Biquad::make (2, tb.echoLp - 1200.0 * tap, 0.707, sr) })
                                          : filtered (syl, { Biquad::make (2, tb.echoLp - 1200.0 * tap, 0.707, sr) });
                        addAt (o, src, (size_t) std::lround ((t - t0) * sr), dbToGain (lvl - 2.5 * tap), 0.0);
                    }
                    finish (t0, true);
                    break;
                }
                case pingPong:
                {
                    const double div = cv.second, sylB = tm.toBeats (p.end) - tm.toBeats (p.lastSyllable);
                    const double m = std::max (1.0, std::ceil (sylB / div - 1e-9));
                    const double t0 = after (p.lastSyllable, m * div);
                    for (int tap = 0; tap < 6; ++tap)
                    {
                        const double t = after (p.lastSyllable, (m + tap) * div);
                        if (t >= gapEnd - 0.05 || t - t0 > 8.0) break;
                        addAt (o, syl, (size_t) std::lround ((t - t0) * sr), dbToGain (lvl - 2.0 * tap), tap % 2 == 0 ? -0.85 : 0.85);
                    }
                    finish (t0, true);
                    break;
                }
                case pitchEcho:
                {
                    const double t0 = after (p.lastSyllable, 1.0);
                    auto up = repitch (syl, cv.second);
                    for (int tap = 0; tap < 3; ++tap)
                    {
                        const double t = after (p.lastSyllable, 1.0 + tap);
                        if (t >= gapEnd - 0.05) break;
                        addAt (o, up, (size_t) std::lround ((t - t0) * sr), dbToGain (lvl - 3.0 * tap), 0.0);
                    }
                    finish (t0, true);
                    break;
                }
                case wordRepeat:
                {
                    const double unit = cv.second, wlB = tm.toBeats (p.end) - tm.toBeats (p.lastWord);
                    const double lagB = std::max (unit, std::ceil (wlB / unit - 1e-6) * unit), t0 = after (p.lastWord, lagB);
                    for (int tap = 0; tap < 3; ++tap)
                    {
                        const double t = after (p.lastWord, lagB * (tap + 1));
                        if (t >= gapEnd - 0.05) break;
                        std::vector<float> src;
                        if (wordFilter == 0) src = filtered (word, { Biquad::make (0, 300.0 * std::pow (2.4, tap), 0.8, sr), Biquad::make (0, 300.0 * std::pow (2.4, tap), 0.8, sr) });
                        else if (wordFilter == 1) src = filtered (word, { Biquad::make (1, 1400.0, 0.9 + 1.2 * tap, sr) });
                        else src = filtered (word, { Biquad::make (0, 450.0, 0.7, sr), Biquad::make (2, 3000.0, 0.7, sr) }, 2.0);
                        // keep the loudness of the filtered copy where the dry one was (a filter takes level away)
                        const double comp = std::min (12.0, peakDb (word) - peakDb (src));
                        addAt (o, src, (size_t) std::lround ((t - t0) * sr), dbToGain (lvl + 3.0 + comp * 0.7 - 2.5 * tap), 0.0);
                    }
                    finish (t0, true);
                    break;
                }
                case stutter:
                {
                    const double divB = cv.second, div = divB * beat;
                    const double t0 = nextGrid (p.end, divB);
                    const double limit = std::min (gapEnd - 0.03, after (t0, 2.0));
                    int reps = 0; while (reps < 64 && after (t0, (reps + 1) * divB) <= limit + 1e-9) ++reps;
                    if (reps < 2) break;
                    auto chunk = slice (x, n, sr, p.lastSyllable, p.lastSyllable + std::min (div * 0.9, p.end - p.lastSyllable));
                    // rising into the next phrase, 12 dB, up to the syllable's own level (the measured stutters: 0 dB)
                    for (int r = 0; r < reps; ++r)
                        addAt (o, chunk, (size_t) std::lround ((after (t0, r * divB) - t0) * sr),
                               dbToGain (std::min (0.0, lvl + 7.0 - 12.0 * (1.0 - (double) r / std::max (1, reps - 1)))), 0.0);
                    finish (t0, true);
                    break;
                }
                case reverbThrow:
                {
                    const double pre = table (style).reverbPre > 0 ? table (style).reverbPre : beat / 8.0;   // the style's, else a 1/32 note
                    const double ring = std::min (8.0, std::max (cv.second * beat, 1.0));
                    o = reverb (syl, sr, table (style).reverbDecay, pre, (p.end - p.lastSyllable) + ring);
                    // the tail at the level asked (the reverb's own gain is about -6 dB)
                    for (auto& v : o.l) v *= (float) dbToGain (lvl + 9.0);
                    for (auto& v : o.r) v *= (float) dbToGain (lvl + 9.0);
                    const size_t fade = (size_t) (0.3 * sr);
                    for (size_t j = o.size() > fade ? o.size() - fade : 0; j < o.size(); ++j) { const float g = (float) (o.size() - j) / (float) fade; o.l[j] *= g; o.r[j] *= g; }
                    finish (p.lastSyllable, false);              // a tail rings over the next phrase (as a reverb does)
                    break;
                }
                case autoPan:
                {
                    const double sweep = std::max (0.05, cv.second * beat), t0 = nextGrid (p.end, 0.5);
                    // the word, once, sweeping left -> right over `sweep` (and back, if it is longer)
                    o.grow (word.size());
                    for (size_t j = 0; j < word.size(); ++j)
                    {
                        const double ph01 = std::fmod ((double) j / sr / sweep, 2.0), pan = ph01 < 1.0 ? -0.9 + 1.8 * ph01 : 0.9 - 1.8 * (ph01 - 1.0);
                        const double a = (pan + 1.0) * 0.25 * pi, g = dbToGain (lvl + 2.0) * std::sqrt (2.0);
                        o.l[j] = (float) (word[j] * g * std::cos (a)); o.r[j] = (float) (word[j] * g * std::sin (a));
                    }
                    finish (t0, true);
                    break;
                }
                default: break;
            }
            if (events.size() == made && table (style).holdRate) tokens += 1.0;     // nothing fitted: the throw is not spent
        }
        // ---- under the voice: at most one per phrase, while it sings (a seeded `underVariety` of the enabled kinds)
        // (one colour holds a block of four lines mostly - a double or a bed that comes and goes every line sounds random)
        std::vector<Kind> upool = drawPool (firstUnderVoice, harmony + 1, s.underVariety);
        int blockKind = -1;
        for (size_t i = 0; i < ph.size() && ! upool.empty(); ++i)
        {
            if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
            const auto& p = ph[i];
            style = styleAt (p.start);
            if (i % 4 == 0) blockKind = -1;
            if (uni (rng) > s.underDensity * partWeight (p.start)) continue;
            Kind k;
            if (blockKind >= 0 && weight ((Kind) blockKind) > 0 && uni (rng) < 0.7) k = (Kind) blockKind;
            else
            {
                std::vector<double> uw; for (auto c : upool) uw.push_back (weight (c));
                const int ui = pick (uw, rng);
                if (ui < 0) continue;
                k = upool[(size_t) ui];
            }
            blockKind = (int) k;
            const double beat = beatLen (p.start), lvl = s.underLevelDb;
            const auto ch = choices (k, tm.beatsPerBar);
            const auto& cv = ch[choiceOf (k, ch.size())];
            std::vector<double> w = p.words; if (w.empty()) w.push_back (p.start);
            auto wordEnd = [&] (size_t j) { return j + 1 < w.size() ? w[j + 1] : p.end; };
            // the longest word / note of the phrase
            size_t longest = 0; for (size_t j = 1; j < w.size(); ++j) if (wordEnd (j) - w[j] > wordEnd (longest) - w[longest]) longest = j;
            Event e; e.kind = k; e.phrase = (int) i; e.label = std::string (kindName (k)) + " " + cv.first;
            Stereo o;
            double start = p.start;
            switch (k)
            {
                case wordEcho:
                {
                    // a word in the middle (not the last one - that is the end's job): echoed twice, left then right
                    if (w.size() < 3) break;
                    const size_t j = 1 + (size_t) (uni (rng) * (double) (w.size() - 2)) % (w.size() - 2);
                    auto src = filtered (slice (x, n, sr, w[j], wordEnd (j) + 0.02), { Biquad::make (0, 250.0, 0.707, sr) });
                    start = after (w[j], cv.second);
                    for (int tap = 0; tap < 2; ++tap)
                        addAt (o, src, (size_t) std::lround ((after (w[j], cv.second * (tap + 1)) - start) * sr), dbToGain (lvl + 4.0 - 3.0 * tap), tap == 0 ? -0.5 : 0.5);
                    e.label += " \"" + std::to_string (j + 1) + "\"";
                    break;
                }
                case octaveDouble:
                {
                    const double a = w.size() >= 2 ? w[w.size() - 2] : p.start;
                    auto src = shiftKeep (slice (x, n, sr, a, p.end + 0.03), cv.second, sr);
                    if (cv.second < 0) src = filtered (src, { Biquad::make (2, 5000.0, 0.707, sr) });
                    addAt (o, src, 0, dbToGain (lvl + 1.0), 0.0);
                    start = a;
                    break;
                }
                case whisperDouble:
                {
                    auto src = filtered (slice (x, n, sr, p.start, p.end + 0.03), { Biquad::make (0, 1800.0, 0.707, sr), Biquad::make (0, 1800.0, 0.707, sr), Biquad::make (2, 9000.0, 0.707, sr) }, 1.0);
                    // made up to the line's own loudness (RMS: a thin copy has its energy in a few peaks), then at the level
                    auto line = slice (x, n, sr, p.start, p.end);
                    auto rmsOf = [] (const std::vector<float>& v) { double a = 0; for (auto q : v) a += (double) q * q; return 10 * std::log10 (a / std::max<size_t> (1, v.size()) + 1e-20); };
                    const double comp = std::min (18.0, rmsOf (line) - rmsOf (src));
                    addAt (o, src, 0, dbToGain (lvl + comp), (i % 2 == 0 ? -1.0 : 1.0) * cv.second);
                    start = p.start + table (style).slapMs / 1000.0;           // the style's slap (12 ms; R&B 40): a double, not a flam
                    break;
                }
                case bed:
                {
                    // the whole line into a quiet tempo delay (left/right) and a short reverb, under the voice
                    auto dry = slice (x, n, sr, p.start, p.end + 0.03);
                    for (int tap = 0; tap < 3; ++tap) addAt (o, filtered (dry, { Biquad::make (0, 200.0, 0.707, sr), Biquad::make (2, 7000.0 - 1500.0 * tap, 0.707, sr) }),
                                                            (size_t) std::lround ((after (p.start, cv.second * (tap + 1)) - p.start) * sr), dbToGain (lvl - 2.0 - 4.0 * tap), tap % 2 == 0 ? -0.6 : 0.6);
                    auto rv = reverb (dry, sr, 1.4, beat / 8.0, (p.end - p.start) + 1.5);
                    o.grow (rv.size());
                    const float g = (float) dbToGain (lvl + 2.0);
                    for (size_t j = 0; j < rv.size(); ++j) { o.l[j] += rv.l[j] * g; o.r[j] += rv.r[j] * g; }
                    const size_t fade = (size_t) (0.3 * sr);
                    for (size_t j = o.size() > fade ? o.size() - fade : 0; j < o.size(); ++j) { const float f = (float) (o.size() - j) / (float) fade; o.l[j] *= f; o.r[j] *= f; }
                    start = p.start;
                    break;
                }
                case gateChop:
                {
                    // the longest note gated on the grid (on for half of each step), each piece one step late, thinned
                    // (high-pass) and wide left / right - a rhythm of its own, not a louder copy of the voice
                    const double a = w[longest], b = wordEnd (longest);
                    if ((b - a) / beat < 0.75) break;
                    const double divB = cv.second;
                    auto src = filtered (slice (x, n, sr, a, b), { Biquad::make (0, 500.0, 0.707, sr) });
                    const size_t fade = (size_t) (0.003 * sr);
                    const double g0 = nextGrid (a, divB);
                    start = after (g0, divB);
                    for (int step = 0; step < 256; ++step)
                    {
                        const double t = after (g0, step * divB), tn = after (g0, (step + 1) * divB);
                        if (t + (tn - t) * 0.5 > b) break;
                        const size_t i0 = (size_t) std::lround ((t - a) * sr), len = (size_t) ((tn - t) * 0.5 * sr);
                        if (i0 + len > src.size()) break;
                        std::vector<float> piece (src.begin() + (long) i0, src.begin() + (long) (i0 + len));
                        for (size_t q = 0; q < std::min (fade, piece.size() / 2); ++q) { const float g = (float) q / (float) fade; piece[q] *= g; piece[piece.size() - 1 - q] *= g; }
                        addAt (o, piece, (size_t) std::lround ((after (tn, 0.0) - start) * sr), dbToGain (lvl + 6.0), step % 2 == 0 ? -0.75 : 0.75);
                    }
                    break;
                }
                case harmony:
                {
                    const double a = w[longest], b = wordEnd (longest);
                    if ((b - a) / beat < 0.75) break;
                    auto seg = slice (x, n, sr, a, b + 0.03);
                    const int semis = diatonicShift (noteHz (seg.data(), seg.size(), sr), (int) cv.second, key);
                    if (semis == 0) break;
                    addAt (o, shiftKeep (seg, semis, sr), 0, dbToGain (lvl + 1.0), 0.3);
                    e.label += " (" + std::string (semis > 0 ? "+" : "") + std::to_string (semis) + ")";
                    start = a;
                    break;
                }
                default: break;
            }
            if (o.size() == 0) continue;
            e.start = start; e.left = std::move (o.l); e.right = std::move (o.r);
            events.push_back (std::move (e));
        }
        // ---- into a phrase's start: a reverse swell (the first word's reverb, backwards, ending as the word begins)
        if (s.on[reverseSwell] && poolWeight (reverseSwell) > 0)
            for (size_t i = 0; i < ph.size(); ++i)
            {
                if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
                const auto& p = ph[i];
                style = styleAt (p.start);
                if (weight (reverseSwell) <= 0) continue;
                const double beat = beatLen (p.start), before = p.start - (i > 0 ? ph[i - 1].end : 0.0);
                if (before < s.minBeforeBeats * beat) continue;
                if (uni (rng) > std::min (1.0, s.startDensity * weight (reverseSwell)) * partWeight (p.start)) continue;
                const auto ch = choices (reverseSwell, tm.beatsPerBar);
                const auto& cv = ch[choiceOf (reverseSwell, ch.size())];
                const double len = std::min (cv.second * beat, before - 0.05);
                if (len < 0.25) continue;
                const double wEnd = p.words.size() > 1 ? std::min (p.words[1], p.start + 0.6) : std::min (p.end, p.start + 0.6);
                auto word = slice (x, n, sr, p.start, wEnd);
                auto rv = reverb (word, sr, 2.2, 0.0, len + 0.05);
                std::reverse (rv.l.begin(), rv.l.end()); std::reverse (rv.r.begin(), rv.r.end());
                // a crescendo, then a short fade at the voice's onset (no click under it)
                const size_t N = rv.size(), fin = std::min (N, (size_t) (0.012 * sr));
                for (size_t j = 0; j < N; ++j)
                {
                    float g = (float) dbToGain (s.levelDb + 8.0) * (float) std::pow ((double) j / (double) N, 1.5);
                    if (j >= N - fin) g *= (float) (N - j) / (float) fin;
                    rv.l[j] *= g; rv.r[j] *= g;
                }
                Event e; e.kind = reverseSwell; e.phrase = (int) i; e.label = std::string (kindName (reverseSwell)) + " " + cv.first;
                e.start = p.start - (double) N / sr + 0.01;
                e.left = std::move (rv.l); e.right = std::move (rv.r);
                if (e.start >= 0) events.push_back (std::move (e));
            }
        // ---- a long gap (2 bars and more): a word of the phrase before, echoed in the middle of it, filtered
        if (s.on[gapFill] && poolWeight (gapFill) > 0)
            for (size_t i = 0; i < ph.size(); ++i)
            {
                if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
                const auto& p = ph[i];
                if (i + 1 >= ph.size()) continue;                     // after the last phrase: the song may be over
                style = styleAt (p.end);
                if (weight (gapFill) <= 0) continue;
                const double beat = beatLen (p.end), gapEnd = ph[i + 1].start;
                const int bpb = std::max (1, tm.beatsPerBar);
                if ((gapEnd - p.end) / beat < 2.0 * bpb) continue;
                if (uni (rng) > std::min (1.0, s.fillDensity * weight (gapFill)) * partWeight (p.end)) continue;
                const double t0 = nextGrid (p.end + 2.0 * beat, (double) bpb);
                if (t0 > gapEnd - 2.0 * beat) continue;
                const auto ch = choices (gapFill, bpb);
                const auto& cv = ch[choiceOf (gapFill, ch.size())];
                std::vector<double> w = p.words; if (w.empty()) w.push_back (p.start);
                const size_t j = w.size() > 1 ? (size_t) (uni (rng) * (double) (w.size() - 1)) % (w.size() - 1) : 0;
                const double wEnd = j + 1 < w.size() ? w[j + 1] : p.end;
                auto src = filtered (slice (x, n, sr, w[j], wEnd + 0.02), { Biquad::make (1, 1300.0, 1.0, sr) });
                const double comp = std::min (10.0, peakDb (slice (x, n, sr, w[j], wEnd)) - peakDb (src));
                Stereo o;
                for (int tap = 0; tap < 3; ++tap)
                {
                    const double t = after (t0, cv.second * tap);
                    if (t + (wEnd - w[j]) < gapEnd - 0.1)
                        addAt (o, src, (size_t) std::lround ((t - t0) * sr), dbToGain (s.levelDb - 3.0 + comp * 0.7 - 3.0 * tap), tap % 2 == 0 ? -0.6 : 0.6);
                }
                if (o.size() == 0) continue;
                Event e; e.kind = gapFill; e.phrase = (int) i; e.label = std::string (kindName (gapFill)) + " " + cv.first;
                e.start = t0; e.left = std::move (o.l); e.right = std::move (o.r);
                events.push_back (std::move (e));
            }
        // ---- the ducking FX (2026-11-10, the user: "beat pumping, a ducked swell / wash"; "work as a professional sound
        // designer"). Both are made the way a mixer builds them on a send: the FX return keyed by the voice (the wash) or
        // by the beat (the pump), so they breathe with the song instead of sitting on it.
        auto hasAt = [&] (int phrase, Kind k) { return std::any_of (events.begin(), events.end(), [&] (const Event& e) { return e.phrase == phrase && e.kind == k; }); };
        // a gain curve in dB at each sample of `o` (o.l / o.r scaled)
        auto shape = [&] (Stereo& o, const std::function<double (double)>& dbAt)
        {
            for (size_t j = 0; j < o.size(); ++j) { const float g = (float) dbToGain (dbAt ((double) j / sr)); o.l[j] *= g; o.r[j] *= g; }
        };
        // ducked wash: the last word into a big reverb and a dotted-1/8 ping-pong, ducked while the voice sings, opening
        // (120 ms) the moment the line ends so the gap fills with it, and pushed down (30 ms) by the next line to the
        // depth chosen - the tail goes on under that line and dies away (1.5 s). A section's end always gets one.
        int washBlock = -1, washPick = 0;
        if (s.on[duckedWash] && poolWeight (duckedWash) > 0)
            for (size_t i = 0; i < ph.size(); ++i)
            {
                if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
                const auto& p = ph[i];
                style = styleAt (p.end);
                if (weight (duckedWash) <= 0) continue;
                const double beat = beatLen (p.end), gapEnd = i + 1 < ph.size() ? ph[i + 1].start : p.end + 2.0 * tm.beatsPerBar * beat;
                const bool big = sectionEnd && sectionEnd (p.end);
                if ((gapEnd - p.end) / beat < (big ? 1.0 : 1.5)) continue;                     // it needs a beat and a half to bloom
                if (hasAt ((int) i, reverbThrow)) continue;                    // one reverb at a time on a phrase's end
                if (! big && uni (rng) > std::min (1.0, s.washDensity * weight (duckedWash) * partWeight (p.end))) continue;
                // the depth held for a block of four lines (a mix keeps its send settings through a section)
                const auto ch = choices (duckedWash, tm.beatsPerBar);
                if (washBlock != (int) (i / 4)) { washBlock = (int) (i / 4); washPick = (int) choiceOf (duckedWash, ch.size()); }
                const auto& cv = ch[(size_t) washPick];
                const double depth = cv.second;
                auto src = filtered (slice (x, n, sr, p.lastWord, p.end + 0.03), { Biquad::make (0, 250.0, 0.707, sr), Biquad::make (2, 9000.0, 0.707, sr) });
                const double t0 = p.lastWord, open = p.end - t0, close = gapEnd - t0, len = close + 1.6;
                Stereo o = reverb (src, sr, 3.2, beat / 16.0, len);
                for (auto& v : o.l) v *= (float) dbToGain (6.0);
                for (auto& v : o.r) v *= (float) dbToGain (6.0);
                for (int tap = 0; tap < 4; ++tap)
                {
                    const double t = after (p.lastWord, 0.75 * (tap + 1)) - t0;
                    if (t >= len) break;
                    addAt (o, filtered (src, { Biquad::make (2, 6500.0 - 900.0 * tap, 0.707, sr) }), (size_t) std::lround (t * sr), dbToGain (-5.0 - 3.5 * tap), tap % 2 == 0 ? -0.7 : 0.7);
                }
                const double lvl = s.levelDb + 3.0 + (big ? 2.0 : 0.0);
                shape (o, [=] (double t)
                {
                    double db;
                    if (t < open) db = -14.0;                                           // under the word itself
                    else if (t < open + 0.12) db = -14.0 + 14.0 * (t - open) / 0.12;      // the release: it blooms
                    else if (t < close) db = 0.0;
                    else if (t < close + 0.03) db = depth * (t - close) / 0.03;          // the next line pushes it down
                    else db = depth - 24.0 * std::min (1.0, (t - close - 0.03) / 1.5);   // and it dies away under it
                    return lvl + db;
                });
                o.l.resize (std::min (o.l.size(), (size_t) (len * sr))); o.r.resize (o.l.size());
                Event e; e.kind = duckedWash; e.phrase = (int) i; e.label = std::string (kindName (duckedWash)) + " " + cv.first;
                e.start = t0; e.left = std::move (o.l); e.right = std::move (o.r);
                if (! e.left.empty()) events.push_back (std::move (e));
            }
        // beat pump: the line into a wide room and a 1/4 delay, its level pumped on the grid like a return side-chained
        // to the kick - down to the depth on each step (4 ms), back up over the step (a quick, then slow recovery) -
        // and it runs on a bar into the gap, where the pumping is heard best. A line that has a bed already is left.
        int pumpPick = -1;
        if (s.on[beatPump] && poolWeight (beatPump) > 0)
            for (size_t i = 0; i < ph.size(); ++i)
            {
                if (s.onlyPhrase >= 0 && (int) i != s.onlyPhrase) continue;
                const auto& p = ph[i];
                style = styleAt (p.start);
                if (weight (beatPump) <= 0) continue;
                if (hasAt ((int) i, bed)) continue;
                if (uni (rng) > std::min (1.0, s.pumpDensity * weight (beatPump) * partWeight (p.start))) continue;
                const double beat = beatLen (p.start);
                // one pump rate for the song (it is the kick's rate; a pump that changes its step line to line sounds
                // random), drawn once
                const auto ch = choices (beatPump, tm.beatsPerBar);
                if (pumpPick < 0) pumpPick = (int) choiceOf (beatPump, ch.size());
                const auto& cv = ch[(size_t) pumpPick];
                const double stepB = cv.second, nextStart = i + 1 < ph.size() ? ph[i + 1].start : 1e9;
                const double tEnd = std::min (p.end + tm.beatsPerBar * beat, nextStart + 0.05), len = tEnd - p.start;   // (the next line's own pump takes over)
                if (len < 2.0 * stepB * beat) continue;
                auto dry = filtered (slice (x, n, sr, p.start, p.end + 0.03), { Biquad::make (0, 300.0, 0.707, sr), Biquad::make (2, 8000.0, 0.707, sr) });
                Stereo o = reverb (dry, sr, 2.0, beat / 16.0, len);
                for (auto& v : o.l) v *= (float) dbToGain (6.0);
                for (auto& v : o.r) v *= (float) dbToGain (6.0);
                for (int tap = 0; tap < 3; ++tap)
                {
                    const double t = after (p.start, (double) (tap + 1)) - p.start;
                    if (t < len) addAt (o, dry, (size_t) std::lround (t * sr), dbToGain (-6.0 - 4.0 * tap), tap % 2 == 0 ? -0.8 : 0.8);
                }
                o.l.resize ((size_t) (len * sr), 0.0f); o.r.resize (o.l.size(), 0.0f);
                const double depth = s.pumpDepthDb, lvl = s.underLevelDb + 7.0, t00 = p.start;
                shape (o, [&, depth, lvl, stepB, t00] (double t)
                {
                    const double b = tm.toBeats (t00 + t), u = b / stepB - std::floor (b / stepB);     // where in the step (0 = the hit)
                    const double stepS = stepB * beat, att = std::min (0.5, 0.004 / stepS);
                    double db;
                    if (u < att) db = depth * (u / att);                                        // the 4 ms dip (no click)
                    else db = depth * (0.65 * std::exp (-(u - att) / 0.12) + 0.35 * std::exp (-(u - att) / 0.45));
                    // the last 0.3 s fade out
                    const double fade = std::min (1.0, (len - t) / 0.3);
                    return lvl + db + 20.0 * std::log10 (std::max (1e-4, fade));
                });
                Event e; e.kind = beatPump; e.phrase = (int) i; e.label = std::string (kindName (beatPump)) + " " + cv.first;
                e.start = p.start; e.left = std::move (o.l); e.right = std::move (o.r);
                events.push_back (std::move (e));
            }
        std::sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.start < b.start; });
        return events;
    }
    // ---- marks and recipes: each item made by generate() itself, alone, for the one phrase and for sure
    RecipeResult applyRecipe (const float* x, size_t n, double sr, const std::vector<Phrase>& ph, const TempoMap& tm,
                              int phrase, const Recipe& recipe, const Settings& base, bool atEnd)
    {
        RecipeResult r;
        if (phrase < 0 || phrase >= (int) ph.size()) { r.notes.push_back ("no phrase there"); return r; }
        for (size_t it = 0; it < recipe.items.size(); ++it)
        {
            const auto& item = recipe.items[it];
            if (item.kind < 0 || item.kind >= numKinds) continue;
            const Kind k = item.kind;
            // the phrase this item works on (a swell after an end mark: into the next phrase)
            const int at = placeOf (k) == Place::before && atEnd ? phrase + 1 : phrase;
            if (at >= (int) ph.size()) { r.notes.push_back (std::string (kindName (k)) + ": no phrase after the mark to lead into"); continue; }
            Settings s = base;
            s.style = Style::manual;
            for (int j = 0; j < numKinds; ++j) s.on[j] = false;
            s.on[k] = true;
            const auto ch = choices (k, tm.beatsPerBar);
            s.choice[k] = std::clamp (item.choice, 0, (int) ch.size() - 1);
            s.onlyPhrase = at;
            s.density = s.underDensity = s.startDensity = s.fillDensity = s.washDensity = s.pumpDensity = 100.0;
            s.variety = s.underVariety = 1;
            s.levelDb = s.underLevelDb = item.levelDb;
            s.minGapBeats = 0.25;
            s.minBeforeBeats = 0.0;
            s.seed = base.seed + (uint32_t) it * 7919u;
            auto ev = generate (x, n, sr, ph, tm, s);
            bool made = false;
            for (auto& e : ev)
                if (e.kind == k && e.phrase == at) { r.events.push_back (std::move (e)); made = true; break; }
            const std::string name = kindName (k);
            if (! made)
            {
                const auto& p = ph[(size_t) at];
                const double after = at + 1 < (int) ph.size() ? ph[(size_t) at + 1].start - p.end : 1e9;
                if (placeOf (k) == Place::before) r.notes.push_back (name + ": too little silence before the phrase");
                else if (k == gapFill) r.notes.push_back (name + ": needs a gap of 2 bars after the phrase");
                else if (placeOf (k) == Place::after && after < 0.5) r.notes.push_back (name + ": too little silence after the phrase");
                else r.notes.push_back (name + ": does not fit this phrase");
            }
            else if (k == reverseSwell)
            {
                const auto& p = ph[(size_t) at];
                const double beat = tm.toSeconds (tm.toBeats (p.start) + 1.0) - p.start;
                const auto& e = r.events.back();
                if ((double) e.left.size() / sr < ch[(size_t) s.choice[k]].second * beat - 0.1)
                    r.notes.push_back (name + ": cut to the silence before the phrase");
            }
        }
        std::sort (r.events.begin(), r.events.end(), [] (const Event& a, const Event& b) { return a.start < b.start; });
        return r;
    }

    std::vector<Recipe> defaultRecipes()
    {
        return {
            { "Chorus end",     { { reverseSwell, 0, -9.0 }, { octaveDouble, 0, -14.0 }, { delayThrow, 0, -7.0 } } },
            { "Into the verse", { { reverseSwell, 0, -9.0 }, { reverbThrow, 0, -8.0 } } },
            { "Last word echo", { { wordRepeat, 0, -7.0 }, { delayThrow, 2, -9.0 } } },
            { "Long note",      { { gateChop, 0, -12.0 }, { harmony, 1, -12.0 } } },
        };
    }
}

