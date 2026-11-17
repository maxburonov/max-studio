// Max Voice TUNE (ours): a sung tone 30 cents sharp comes out on the note; a tone between scale notes goes to the nearest one
// in the scale; Amount 0 passes the voice unchanged (delayed by the latency). Method: a harmonic voice-like tone (12
// partials, 1/k), 48 kHz; the output's pitch = the fundamental's peak in a Hann-windowed DFT over the last second, searched
// in 0.05 Hz steps.
#include <catch_amalgamated.hpp>
#include "maxdsp/VoiceTune.h"
#include <cmath>
#include <cstdio>
#include <vector>

using namespace maxdsp;

namespace
{
    std::vector<float> tone (double hz, int n, double vibCents = 0)
    {
        std::vector<float> x ((size_t) n); double ph = 0;
        for (int i = 0; i < n; ++i)
        {
            const double f = hz * std::pow (2.0, vibCents / 1200.0 * std::sin (2 * M_PI * 5.5 * i / 48000.0));
            ph += 2 * M_PI * f / 48000.0;
            double s = 0; for (int k = 1; k <= 12; ++k) s += std::sin (k * ph) / k;
            x[(size_t) i] = (float) (0.2 * s);
        }
        return x;
    }
    double pitchOf (const std::vector<float>& y, double guess)
    {
        const int n = (int) y.size(), a = n - 48000;
        double best = guess, bm = 0;
        for (double f = guess * 0.94; f < guess * 1.06; f += 0.05)
        {
            double re = 0, im = 0;
            for (int i = a; i < n; i += 2) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (i - a) / 48000.0); re += w * y[(size_t) i] * std::cos (2 * M_PI * f * i / 48000.0); im += w * y[(size_t) i] * std::sin (2 * M_PI * f * i / 48000.0); }
            const double m = re * re + im * im; if (m > bm) { bm = m; best = f; }
        }
        return best;
    }
    std::vector<float> run (VoiceTune& t, std::vector<float> x) { for (size_t s = 0; s < x.size(); s += 512) { float* ch[1] = { x.data() + s }; t.process (ch, 1, (int) std::min<size_t> (512, x.size() - s)); } return x; }
    double cents (double a, double b) { return 1200.0 * std::log2 (a / b); }
}

TEST_CASE ("VoiceTune: 30 cents sharp comes out on the note", "[voicetune]")
{
    for (double hz : { 110.0, 220.0, 440.0 })
    {
        VoiceTune t; t.prepare (48000); t.setScale (0xfff); t.setSpeed (0); t.setHumanize (0); t.setAmount (100); t.setVibrato (false);
        const double in = hz * std::pow (2.0, 30.0 / 1200.0);
        auto y = run (t, tone (in, 48000 * 3));
        const double out = pitchOf (y, hz);
        std::printf ("TUNE %.0f Hz +30 cents in: out %.2f Hz (%.1f cents from the note); sung now %.2f\n", hz, out, cents (out, hz), t.sungNow());
        CHECK (std::abs (cents (out, hz)) < 5.0);
    }
}

TEST_CASE ("VoiceTune: the nearest note in the scale; amount 0 = unchanged", "[voicetune]")
{
    // C major, sung at C#4 + 10 cents (between C and D, closer to D) -> D4
    VoiceTune t; t.prepare (48000); t.setScale (VoiceTune::keyMask (0, false)); t.setSpeed (0); t.setHumanize (0); t.setAmount (100); t.setVibrato (false);
    const double cs = 440.0 * std::pow (2.0, (61.1 - 69.0) / 12.0), d4 = 440.0 * std::pow (2.0, (62.0 - 69.0) / 12.0);
    auto y = run (t, tone (cs, 48000 * 3));
    const double out = pitchOf (y, d4);
    std::printf ("TUNE C major, C#4+10 in: out %.2f Hz (%.1f cents from D4)\n", out, cents (out, d4));
    CHECK (std::abs (cents (out, d4)) < 5.0);
    // amount 0: the input, delayed
    VoiceTune u; u.prepare (48000); u.setAmount (0);
    auto x = tone (220.0 * 1.01, 48000 * 2); auto z = run (u, x);
    double e = 0, d = 0; const int L = u.latency();
    for (int i = 48000; i < (int) x.size(); ++i) { e += (double) x[(size_t) (i - L)] * x[(size_t) (i - L)]; d += (double) (z[(size_t) i] - x[(size_t) (i - L)]) * (z[(size_t) i] - x[(size_t) (i - L)]); }
    std::printf ("TUNE amount 0: residual %.1f dB, latency %d samples\n", 10 * std::log10 (d / e + 1e-30), L);
    CHECK (10 * std::log10 (d / e + 1e-30) < -40.0);
}

TEST_CASE ("VoiceTune: vibrato kept with Vibrato on, the centre still tuned", "[voicetune]")
{
    VoiceTune t; t.prepare (48000); t.setScale (0xfff); t.setSpeed (20); t.setHumanize (0); t.setAmount (100); t.setVibrato (true);
    auto y = run (t, tone (220.0 * std::pow (2.0, 25.0 / 1200.0), 48000 * 3, 40.0));
    const double out = pitchOf (y, 220.0);
    std::printf ("TUNE vibrato 40 cents around +25: centre out %.1f cents from the note\n", cents (out, 220.0));
    CHECK (std::abs (cents (out, 220.0)) < 8.0);
}

TEST_CASE ("VoiceTune: clean shifting (little energy off the harmonics)", "[voicetune]")
{
    for (bool form : { true, false })
    {
        VoiceTune t; t.prepare (48000); t.setScale (0xfff); t.setSpeed (0); t.setHumanize (0); t.setAmount (100); t.setVibrato (false); t.setFormant (form);
        auto y = run (t, tone (220.0 * std::pow (2.0, 45.0 / 1200.0), 48000 * 3));
        // the energy at the harmonics of 220 Hz (+-4 Hz) against all of it, over the last second (Hann, DFT at 0.5 Hz steps)
        const int n = (int) y.size(), a = n - 48000; double tot = 0, harm = 0;
        for (int i = a; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (i - a) / 48000.0); tot += w * w * y[(size_t) i] * y[(size_t) i]; }
        for (int k = 1; k <= 40; ++k)
            for (double f = k * 220.0 - 4; f <= k * 220.0 + 4; f += 1.0)
            {
                double re = 0, im = 0;
                for (int i = a; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (i - a) / 48000.0); re += w * y[(size_t) i] * std::cos (2 * M_PI * f * i / 48000.0); im += w * y[(size_t) i] * std::sin (2 * M_PI * f * i / 48000.0); }
                harm += 2.0 * (re * re + im * im) / 48000.0;   // Parseval, one-sided: 2 |X|^2 / N per 1 Hz bin
            }
        const double off = 10 * std::log10 (std::max (1e-30, tot - harm) / tot);
        std::printf ("TUNE 45 cents shift, formant %s: energy off the harmonics %.1f dB\n", form ? "kept" : "moved", off);
        CHECK (off < -38.0);   // the variable-rate read with period splices: -39.9 measured (0.1.54)
    }
}
