// raw f32 stereo stdin -> stdout through maxdsp::GateModel. args: sr thr ratio range knee atk hold rel releaseLin detFall scHp scLp gain [scOrder transWeight transOffset transFastMs transSlowMs]
#include "maxdsp/GateModel.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>
int main (int argc, char** v)
{
    if (argc < 14) return 1;
    using namespace maxdsp; GateModel::Params p; const double sr = atof (v[1]); int i = 2; auto a = [&] { return atof (v[i++]); };
    p.thresholdDb = a(); p.ratio = a(); p.rangeDb = a(); p.kneeDb = a(); p.attackMs = a(); p.holdMs = a(); p.releaseMs = a();
    p.releaseLin = a(); p.detFallMs = a(); p.scHpHz = a(); p.scLpHz = a(); p.gainDb = a();
    if (argc >= 19) { p.scOrder = (int) a(); p.transWeight = a(); p.transOffsetDb = a(); p.transFastMs = a(); p.transSlowMs = a(); }
    GateModel m; m.prepare (sr); m.set (p); m.reset();
    std::vector<float> buf; float x[1024]; size_t n; while ((n = fread (x, 4, 1024, stdin)) > 0) buf.insert (buf.end(), x, x + n);
    const size_t fr = buf.size() / 2; std::vector<float> l (fr), r (fr);
    for (size_t k = 0; k < fr; k++) { l[k] = buf[2 * k]; r[k] = buf[2 * k + 1]; }
    for (size_t k = 0; k < fr; k += 512) { float* ch[2] = { l.data() + k, r.data() + k }; m.process (ch, 2, (int) std::min<size_t> (512, fr - k)); }
    for (size_t k = 0; k < fr; k++) { buf[2 * k] = l[k]; buf[2 * k + 1] = r[k]; }
    fwrite (buf.data(), 4, buf.size(), stdout);
}
