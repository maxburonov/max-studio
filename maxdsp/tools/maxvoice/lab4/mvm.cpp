// mvm in.f32 out.f32 p10 mode(0 static,1 dynamic,2 spectral)
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace maxdsp;
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    std::vector<float> voice;
    if (argc > 5) MaxVoice::kPeakOverLoudness = atof (argv[5]);
    auto l = MaxVoice::learnTake (x.data(), (int) x.size(), 48000.0, atof (argv[3]), 50.0, {}, voice);
    MaxVoice mv; mv.prepare (48000.0, 512); mv.setIntensity (50.0); mv.setTameMode ((MaxVoice::TameMode) atoi (argv[4]));
    mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
    const int lat = mv.latency(); x.resize (x.size() + (size_t) lat, 0.0f);
    for (size_t s = 0; s < x.size(); s += 512) { float* ch[1] = { x.data() + s }; mv.process (ch, 1, (int) std::min<size_t> (512, x.size() - s)); }
    f = fopen (argv[2], "wb"); fwrite (x.data() + lat, 4, x.size() - (size_t) lat, f); fclose (f);
}
