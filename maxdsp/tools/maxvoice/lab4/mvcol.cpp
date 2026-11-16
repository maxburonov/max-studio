// COLOR on the whole chain: mvcol in.f32 out.f32 p10 tameMode drive mode(0 tube 1 tape 2 console)   (drive 0: COLOR off)
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
using namespace maxdsp;
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double sr = 48000, drive = atof (argv[5]); const auto mode = (VoiceColor::Mode) atoi (argv[6]);
    const double nan = std::nan ("");
    std::vector<float> voice;
    auto l = MaxVoice::learnTake (x.data(), (int) x.size(), sr, atof (argv[3]), 50.0, {}, voice);
    MaxVoice mv; mv.prepare (sr, 512); mv.setTameMode ((MaxVoice::TameMode) atoi (argv[4]));
    mv.setColor (mode, drive, 100, nan, 0, nan, nan, 0); mv.setIntensity (50.0);
    mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
    for (size_t s = 0; s < x.size(); s += 512) { float* ch[1] = { x.data() + s }; mv.process (ch, 1, (int) std::min<size_t> (512, x.size() - s)); }
    f = fopen (argv[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
}
