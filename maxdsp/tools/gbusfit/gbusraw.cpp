// raw f32 stereo stdin -> stdout through maxdsp::GBus.
// args: sr thr makeup attackIdx releaseIdx ratioIdx fadeSec fadeOut  then the Fit: detOffset asym atk[6] rel[4] autoFast autoSlowAtk autoSlow autoMix knee[3] ratio[3] grAtk grRel
#include "maxdsp/GBus.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
int main (int c, char** v)
{
    using namespace maxdsp; int i = 1; auto a = [&] { return i < c ? atof (v[i++]) : 0.0; };
    const double sr = a(); GBus::Knobs k; k.thresholdDb = a(); k.makeupDb = a(); k.attack = (int) a(); k.release = (int) a(); k.ratio = (int) a();
    k.fadeSeconds = a(); k.fadeOut = a() > 0.5;
    GBus::Fit f = GBus::fitted();
    if (i < c)
    {
        f.detOffsetDb = a(); f.asym = a(); f.logDet = a(); f.floorDb = a(); for (auto& x : f.atkMs) x = a(); for (auto& x : f.relMs) x = a();
        f.autoFastMs = a(); f.autoSlowAtkMs = a(); f.autoSlowMs = a(); f.autoMix = a();
        for (auto& r : f.slope) for (auto& x : r) x = a(); for (auto& x : f.ratioThrDb) x = a(); for (auto& x : f.grAtkMs) x = a(); f.grRelMs = a();
    }
    GBus m; m.prepare (sr); m.setFit (f); m.setKnobs (k); m.reset();
    std::vector<float> buf; float x[4096]; size_t n; while ((n = fread (x, 4, 4096, stdin)) > 0) buf.insert (buf.end(), x, x + n);
    const size_t fr = buf.size() / 2; std::vector<float> l (fr), r (fr);
    for (size_t q = 0; q < fr; ++q) { l[q] = buf[2 * q]; r[q] = buf[2 * q + 1]; }
    for (size_t q = 0; q < fr; q += 512) { float* ch[2] = { l.data() + q, r.data() + q }; m.process (ch, 2, (int) std::min<size_t> (512, fr - q)); }
    for (size_t q = 0; q < fr; ++q) { buf[2 * q] = l[q]; buf[2 * q + 1] = r[q]; }
    fwrite (buf.data(), 4, buf.size(), stdout);
}
