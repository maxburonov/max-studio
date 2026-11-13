// raw f32 stereo stdin -> stdout through maxdsp::MaxVoice (tone FIR + dynamics), latency removed.
// args: sr intensity [17 CompModel params as compraw: inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup]
#include "maxdsp/MaxVoice.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** argv)
{
    using namespace maxdsp;
    if (argc < 3) { std::fprintf (stderr, "usage: mvraw sr intensity [17 params]\n"); return 1; }
    const double sr = std::atof (argv[1]);
    MaxVoice mv; mv.prepare (sr, 512);
    if (argc >= 20)
    {
        CompModel::Params p; double v[17]; for (int i = 0; i < 17; ++i) v[i] = std::atof (argv[3 + i]);
        p.inputDb = v[0]; p.thresholdDb = v[1]; p.ratio = v[2]; p.kneeDb = v[3]; p.attackMs = v[4]; p.releaseMs = v[5];
        p.slowAttackMs = v[6]; p.slowReleaseMs = v[7]; p.programRelease = v[8]; p.rmsMs = v[9]; p.scHz = v[10];
        p.h2 = v[11]; p.h3 = v[12]; p.colourGrDb = v[13]; p.lowShelfDb = v[14]; p.highShelfDb = v[15]; p.makeupDb = v[16];
        mv.setDynamics (p);
    }
    mv.setIntensity (std::atof (argv[2]));
    std::vector<float> in; float buf[2];
    while (std::fread (buf, sizeof (float), 2, stdin) == 2) { in.push_back (buf[0]); in.push_back (buf[1]); }
    const int lat = mv.latency(), n = (int) in.size() / 2 + lat;
    std::vector<float> L (n, 0.0f), R (n, 0.0f);
    for (int i = 0; i < (int) in.size() / 2; ++i) { L[i] = in[2 * i]; R[i] = in[2 * i + 1]; }
    for (int s = 0; s < n; s += 512)
    {
        const int m = std::min (512, n - s); float* ch[2] = { L.data() + s, R.data() + s };
        mv.process (ch, 2, m);
    }
    for (int i = lat; i < n; ++i) { buf[0] = L[i]; buf[1] = R[i]; std::fwrite (buf, sizeof (float), 2, stdout); }
}
