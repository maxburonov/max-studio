// learn from a part, process the whole: mvs whole.f32 out.f32 p10 mode seconds   (mode: whole | first | spread)
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
using namespace maxdsp;
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double sr = 48000; const char* mode = argv[4]; const double secs = atof (argv[5]);
    // the singing only: 100 ms blocks within 40 dB of the loudest
    const int B = 4800; std::vector<double> e; for (size_t i = 0; i + B <= x.size(); i += B) { double s = 0; for (int k = 0; k < B; ++k) s += x[i + k] * (double) x[i + k]; e.push_back (s); }
    double top = 0; for (double a : e) top = std::max (top, a);
    std::vector<int> act; for (int i = 0; i < (int) e.size(); ++i) if (e[(size_t) i] > top * 1e-4) act.push_back (i);
    const int want = (int) (secs * 10);
    std::vector<int> pick;
    if (! strcmp (mode, "first")) for (int i = 0; i < (int) act.size() && (int) pick.size() < want; ++i) pick.push_back (act[(size_t) i]);
    else if (! strcmp (mode, "spread"))   // 2 s pieces spread evenly over the singing
    { const int pieces = std::max (1, want / 20); for (int p = 0; p < pieces; ++p) { const int s0 = (int) ((double) p / pieces * act.size()); for (int k = 0; k < 20 && s0 + k < (int) act.size(); ++k) pick.push_back (act[(size_t) (s0 + k)]); } }
    std::vector<float> part;
    if (! strcmp (mode, "whole")) part = x; else for (int b : pick) part.insert (part.end(), x.begin() + b * B, x.begin() + (b + 1) * B);
    std::vector<float> voice;
    auto l = MaxVoice::learnTake (part.data(), (int) part.size(), sr, atof (argv[3]), 50.0, {}, voice);
    MaxVoice mv; mv.prepare (sr, 512); mv.setIntensity (50.0); mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
    for (size_t s = 0; s < x.size(); s += 512) { float* ch[1] = { x.data() + s }; mv.process (ch, 1, (int) std::min<size_t> (512, x.size() - s)); }
    f = fopen (argv[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
    printf ("%s\n", l.toText().c_str());
}
