// the "better" chain, offline: mvb in.f32 out.f32 pitchP10 [tame% deess% match% compOn]
#include "maxdsp/VoiceLearn.h"
#include "maxdsp/VoiceTame.h"
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cmath>
#include <complex>
#include <algorithm>
using namespace maxdsp;
int main (int argc, char** argv)
{
    const double sr = 48000;
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double p10 = atof (argv[3]);
    const double tame = argc > 4 ? atof (argv[4]) : 100, de = argc > 5 ? atof (argv[5]) : 100, ma = argc > 6 ? atof (argv[6]) : 70;
    const bool compOn = argc > 7 ? atoi (argv[7]) != 0 : true;
    const double airDb = argc > 8 ? atof (argv[8]) : 0.0, airHz = argc > 9 ? atof (argv[9]) : 6000.0;
    const int n = (int) x.size();
    // learn (the whole take)
    const double lufs = voicelearn::loudnessFirst (x.data(), n, sr, 1e9);
    const double trim = voicelearn::inputGainDb (lufs);
    const float g = (float) std::pow (10.0, trim / 20.0);
    std::vector<float> t (x); for (auto& s : t) s *= g;
    VoiceEq eq; eq.prepare (sr); eq.set (voicelearn::lowCutHz (p10), 1000.0, 3.0, 0.0);
    { std::vector<float> a (t); float* ch[1] = { a.data() }; eq.reset(); eq.process (ch, 1, n); t = a; }   // learn after the low cut
    VoiceResonances res; res.prepare (sr);
    VoiceMatchEq m; m.prepare (sr); m.learnStart(); m.learnFeed (t.data(), n); m.learnStop(); m.setAmount (ma);
    // tone match (prototype): 9 octave bells 63 Hz..16 kHz, gains = smoothed (target - voice), iterated for the bank's overlap
    const double toneAmt = argc > 10 ? atof (argv[10]) : 0.0;
    struct B2 { double b0,b1,b2,a1,a2,z1=0,z2=0; double run (double x) { const double y = b0*x+z1; z1 = b1*x-a1*y+z2; z2 = b2*x-a2*y; return y; } };
    std::vector<B2> tb;
    {
        const auto vd = m.voiceDb(); const auto td = m.targetDb();
        auto diffAt = [&] (double hz) { double s = 0; int c = 0; for (int i = 0; i < VoiceMatchEq::kGridN; ++i) { const double f = VoiceMatchEq::gridHz (i); if (std::abs (std::log2 (f / hz)) <= 0.5) { s += (td[(size_t) i] - td[60]) - (vd[(size_t) i] - vd[60]); ++c; } } return c ? s / c : 0.0; };
        const double cs[9] = { 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };
        double want[9], g[9];
        for (int k = 0; k < 9; ++k) { want[k] = std::clamp (diffAt (cs[k]), -9.0, 9.0) * toneAmt / 100.0; g[k] = want[k]; }
        auto design = [&] (double f0, double gd) { B2 b{}; const double A = std::pow (10.0, gd / 40.0), w = 2 * M_PI * std::min (f0, 0.45 * sr) / sr, al = std::sin (w) / (2 * 1.41), a0 = 1 + al / A;
            b.b0 = (1 + al * A) / a0; b.b1 = -2 * std::cos (w) / a0; b.b2 = (1 - al * A) / a0; b.a1 = -2 * std::cos (w) / a0; b.a2 = (1 - al / A) / a0; return b; };
        auto magAt = [&] (const B2& b, double f) { const std::complex<double> z = std::exp (std::complex<double> (0, -2 * M_PI * f / sr));
            return 20 * std::log10 (std::abs ((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z))); };
        for (int it = 0; it < 6; ++it)
        {
            std::vector<B2> t2; for (int k = 0; k < 9; ++k) t2.push_back (design (cs[k], g[k]));
            for (int k = 0; k < 9; ++k) { double r = 0; for (auto& b : t2) r += magAt (b, cs[k]); g[k] += 0.7 * (want[k] - r); g[k] = std::clamp (g[k], -12.0, 12.0); }
        }
        for (int k = 0; k < 9; ++k) tb.push_back (design (cs[k], g[k]));
    }
    {   // resonances learnt on the voice after the low cut and the tone match
        std::vector<float> a (t); for (auto& b : tb) b.z1 = b.z2 = 0;
        if (toneAmt > 0) for (auto& s : a) { double v2 = s; for (auto& b : tb) v2 = b.run (v2); s = (float) v2; }
        res.learn (a.data(), n, sr); res.setAmount (tame);
    }
    CompModel comp; comp.prepare (sr); comp.set (voicelearn::compress (0.0));
    VoiceDeEsser des; des.prepare (sr); des.setAmount (de);
    // air: a high shelf (RBJ, S = 0.7) before the de-esser
    double ab0=1,ab1=0,ab2=0,aa1=0,aa2=0, az1=0, az2=0;
    { const double A = std::pow (10.0, airDb / 40.0), w = 2 * M_PI * airHz / sr, cs = std::cos (w), al = std::sin (w) / 2 * std::sqrt ((A + 1 / A) * (1 / 0.7 - 1) + 2), sa = 2 * std::sqrt (A) * al;
      const double a0 = (A + 1) - (A - 1) * cs + sa;
      ab0 = A * ((A + 1) + (A - 1) * cs + sa) / a0; ab1 = -2 * A * ((A - 1) + (A + 1) * cs) / a0; ab2 = A * ((A + 1) + (A - 1) * cs - sa) / a0;
      aa1 = 2 * ((A - 1) - (A + 1) * cs) / a0; aa2 = ((A + 1) - (A - 1) * cs - sa) / a0; }
    auto run = [&] (std::vector<float>& y)
    {
        eq.reset(); res.reset(); m.reset(); comp.reset(); des.reset(); az1 = az2 = 0; for (auto& b : tb) b.z1 = b.z2 = 0;
        for (int i = 0; i < n; i += 512)
        {
            const int k = std::min (512, n - i); float* ch[1] = { y.data() + i };
            for (int j = 0; j < k; ++j) ch[0][j] *= g;
            eq.process (ch, 1, k); if (toneAmt > 0) { for (int j = 0; j < k; ++j) { double v2 = ch[0][j]; for (auto& b : tb) v2 = b.run (v2); ch[0][j] = (float) v2; } } else m.process (ch, 1, k); res.process (ch, 1, k);
            if (compOn) comp.process (ch, 1, k);
            for (int j = 0; j < k; ++j) { const double xx = ch[0][j], yy = ab0 * xx + az1; az1 = ab1 * xx - aa1 * yy + az2; az2 = ab2 * xx - aa2 * yy; ch[0][j] = (float) yy; }
            des.process (ch, 1, k);
        }
    };
    // the de-esser learns the voice's normal ratio from the chain's own output before it
    { std::vector<float> y (x); des.setAmount (0); run (y); des.learn (y.data(), n, sr); des.setAmount (de); }
    std::vector<float> y (x); run (y);
    // the output level: one target for every voice
    const double lo = voicelearn::loudnessFirst (y.data(), n, sr, 1e9);
    const float go = (float) std::pow (10.0, (-18.0 - lo) / 20.0);
    for (auto& s : y) s *= go;
    f = fopen (argv[2], "wb"); fwrite (y.data(), 4, y.size(), f); fclose (f);
    fprintf (stderr, "lufs %.1f trim %+.1f lowcut %.0f resonances %d out-gain %+.1f\n", lufs, trim, voicelearn::lowCutHz (p10), res.count(), -18.0 - lo);
}
