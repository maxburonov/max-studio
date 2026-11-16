// SPACE through the whole chain, stereo out: mvspace in.f32(mono) out.f32(L R interleaved) p10 spaceOn(0/1) [duck%] [decay s] [room]
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
using namespace maxdsp;
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    const double sr = 48000, nan = std::nan ("");
    std::vector<float> voice;
    auto l = MaxVoice::learnTake (x.data(), (int) x.size(), sr, atof (argv[3]), 50.0, {}, voice);
    MaxVoice mv; mv.prepare (sr, 512); mv.setTameMode (MaxVoice::TameMode::spectral); mv.setSpaceOn (atoi (argv[4]) != 0);
    mv.setSpace (VoiceSpace::Note::eighthDotted, true, 28, nan, argc > 7 ? (VoiceSpace::Room) atoi (argv[7]) : VoiceSpace::Room::hall,
                 argc > 6 ? atof (argv[6]) : 1.8, 24, nan, argc > 5 ? atof (argv[5]) : 60.0);
    mv.setIntensity (50.0); mv.matchEq().setVoiceSpectrum (voice); mv.updateTone(); mv.setLearnt (l);
    std::vector<float> L = x, R = x;
    for (size_t s = 0; s < x.size(); s += 512) { float* ch[2] = { L.data() + s, R.data() + s }; mv.process (ch, 2, (int) std::min<size_t> (512, x.size() - s)); }
    f = fopen (argv[2], "wb"); for (size_t i = 0; i < x.size(); ++i) { fwrite (&L[i], 4, 1, f); fwrite (&R[i], 4, 1, f); } fclose (f);
}
