// Max Voice: learn the Match EQ on a raw f32 stereo voice from stdin; print the bands and the curve at 100 % on the
// target grid (one line "hz db" per point). args: sr
#include "maxdsp/MaxVoice.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** argv)
{
    using namespace maxdsp;
    const double sr = argc > 1 ? std::atof (argv[1]) : 48000.0;
    MaxVoice mv; mv.prepare (sr, 512); mv.learnStart();
    std::vector<float> L (512), R (512); float buf[2]; int k = 0;
    while (std::fread (buf, sizeof (float), 2, stdin) == 2)
    {
        L[(size_t) k] = buf[0]; R[(size_t) k] = buf[1];
        if (++k == 512) { float* ch[2] = { L.data(), R.data() }; mv.process (ch, 2, 512); k = 0; }
    }
    if (! mv.learnStop()) { std::printf ("too little voice\n"); return 1; }
    for (int i = 0; i < 3; ++i) { auto b = mv.matchEq().band (i); std::printf ("band %d %.1f Hz %+.2f dB q %.2f\n", i, b.hz, b.db, b.q); }
}
