#include "maxdsp/VoiceLearn.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** argv)
{   // ve in.f32 out.f32 lowcut bellHz   |  ve L in.f32 -> loudness of the first 8 s
    FILE* f = fopen (argv[argc == 3 ? 2 : 1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    if (argc == 3) { printf ("%.3f\n", maxdsp::voicelearn::loudnessFirst (x.data(), (int) x.size(), 48000.0)); return 0; }
    maxdsp::VoiceEq e; e.prepare (48000.0); e.set (atof (argv[3]), atof (argv[4]));
    for (size_t i = 0; i < x.size(); i += 512) { int n = (int) std::min<size_t> (512, x.size() - i); float* ch[1] = { x.data() + i }; e.process (ch, 1, n); }
    f = fopen (argv[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
}
