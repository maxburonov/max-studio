#include "maxdsp/CompModel.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** argv)
{   // cm in.f32 out.f32 sr inputDb thr ratio knee atk rel slowA slowR prog rms scHz h2 h3 colGr lowSh highSh makeup
    FILE* f = fopen (argv[1], "rb"); std::vector<float> x; float v; while (fread (&v, 4, 1, f) == 1) x.push_back (v); fclose (f);
    double a[17]; for (int i = 0; i < 17; ++i) a[i] = atof (argv[4 + i]);
    maxdsp::CompModel::Params p;
    p.inputDb = a[0]; p.thresholdDb = a[1]; p.ratio = a[2]; p.kneeDb = a[3]; p.attackMs = a[4]; p.releaseMs = a[5];
    p.slowAttackMs = a[6]; p.slowReleaseMs = a[7]; p.programRelease = a[8]; p.rmsMs = a[9]; p.scHz = a[10];
    p.h2 = a[11]; p.h3 = a[12]; p.colourGrDb = a[13]; p.lowShelfDb = a[14]; p.highShelfDb = a[15]; p.makeupDb = a[16];
    maxdsp::CompModel c; c.prepare (atof (argv[3])); c.set (p); c.reset();
    for (size_t i = 0; i < x.size(); i += 512) { int n = (int) std::min<size_t> (512, x.size() - i); float* ch[1] = { x.data() + i }; c.process (ch, 1, n); }
    f = fopen (argv[2], "wb"); fwrite (x.data(), 4, x.size(), f); fclose (f);
}
