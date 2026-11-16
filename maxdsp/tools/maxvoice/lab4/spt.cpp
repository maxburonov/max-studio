// spt in.f32 out.f32 depth sel width amount  - the spectral tame alone
#include "maxdsp/VoiceTame.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** argv)
{
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    maxdsp::VoiceSpectralTame s; s.prepare (48000.0); s.setDepth (atof (argv[3])); s.setSelectivity (atof (argv[4])); s.setWidth (atof (argv[5])); s.setAmount (atof (argv[6]));
    const int lat = s.latency(); x.resize (x.size() + (size_t) lat, 0.0f);
    for (size_t i = 0; i < x.size(); i += 512) { float* ch[1] = { x.data() + i }; s.process (ch, 1, (int) std::min<size_t> (512, x.size() - i)); }
    f = fopen (argv[2], "wb"); fwrite (x.data() + lat, 4, x.size() - (size_t) lat, f); fclose (f);
}
