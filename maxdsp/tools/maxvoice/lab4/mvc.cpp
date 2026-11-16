// the real class: mvc in.f32 out.f32 pitchP10 [intensity]
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace maxdsp;
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double inten = argc > 4 ? atof (argv[4]) : 50.0;
    std::vector<float> voice;
    auto l = MaxVoice::learnTake (x.data(), (int) x.size(), 48000.0, atof (argv[3]), inten, {}, voice);
    MaxVoice mv; mv.prepare (48000.0, 512); mv.setIntensity (inten);
    mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
    for (size_t s = 0; s < x.size(); s += 512) { float* ch[1] = { x.data() + s }; mv.process (ch, 1, (int) std::min<size_t> (512, x.size() - s)); }
    f = fopen (argv[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
    fprintf (stderr, "%s\n", l.toText().c_str());
}
