#include "maxdsp/vocal/PYin.h"
#include <cstdio>
#include <vector>
#include <algorithm>
int main (int argc, char** argv)
{   // p10 in.f32 rate seconds -> the 10th percentile of the sung pitch (as MaxVoiceHeard: 16 kHz copy, voiced, confidence > 0.5)
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double rate = atof (argv[2]); const int dec = std::max (1, (int) (rate / 16000.0));
    maxdsp::vocal::Signal s; s.sampleRate = rate / dec;
    for (size_t i = 0; i + dec <= x.size(); i += dec) { float a = 0; for (int k = 0; k < dec; ++k) a += x[i + k]; s.samples.push_back (a / dec); }
    auto t = maxdsp::vocal::PYin().analyse (s);
    std::vector<double> f0; for (auto& fr : t.frames) if (fr.voiced && fr.hz > 0 && fr.confidence > 0.5) f0.push_back (fr.hz);
    if (f0.size() < 50) { printf ("0\n"); return 0; }
    std::nth_element (f0.begin(), f0.begin() + f0.size() / 10, f0.end()); printf ("%.2f\n", f0[f0.size() / 10]);
}
