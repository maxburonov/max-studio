// ctypes entry for the fit tools: render a stereo buffer through Max A-Type with given knobs and fit (tools/atypefit)
#include "maxdsp/AType.h"
#include <vector>
using maxdsp::AType;
extern "C" int atype_render (const float* inL, const float* inR, float* outL, float* outR, int n, double sr,
                             const double* kn, const double* ft, const float* table)
{
    AType::Knobs k;
    k.mode = (int) kn[0]; k.amount = kn[1]; k.mix = kn[2]; k.scFilter = (int) kn[3]; k.scLink = kn[4] > 0.5; k.limit = kn[5] > 0.5;
    k.atkKnee = kn[6]; k.release = kn[7]; for (int b = 0; b < 4; ++b) k.bandGainDb[(size_t) b] = kn[8 + b];
    k.xoverLo = kn[12]; k.xoverMid = kn[13]; k.xoverHi = kn[14]; k.outputDb = kn[15]; k.headroomDbu = kn[16];
    AType::Fit f = AType::fitted();
    if (ft != nullptr)
    {
        int i = 0;
        f.r1 = ft[i++]; f.r2 = ft[i++]; f.r4 = ft[i++]; f.q4 = ft[i++];
        f.atkMs = ft[i++]; f.atkPerStep = ft[i++]; f.relMs = ft[i++]; f.relPerStep = ft[i++]; f.detCalDb = ft[i++];
        f.gainAtkMs = ft[i++]; f.gainRelMs = ft[i++]; f.cutHz = ft[i++]; f.tiltDbPerOct = ft[i++]; f.tiltPivotHz = ft[i++];
        f.gateDb = ft[i++]; f.gateRangeDb = ft[i++]; f.gateMs = ft[i++]; f.compressScale = ft[i++];
        for (int m = 0; m < AType::numModes; ++m) for (int b = 0; b < 4; ++b) f.modeBandDb[(size_t) m][(size_t) b] = (float) ft[i++];
        f.lookaheadMs = ft[i++];
    }
    if (table != nullptr)
        for (int m = 0; m < AType::numModes; ++m) for (int a = 0; a < AType::numAmount; ++a) for (int j = 0; j < AType::numLevel; ++j)
            f.gain[(size_t) m][(size_t) a][(size_t) j] = table[(m * AType::numAmount + a) * AType::numLevel + j];
    if (table != nullptr)
        for (int a = 0; a < AType::numAmount; ++a) for (int j = 0; j < AType::numLevel; ++j)
            f.compressExcite[(size_t) a][(size_t) j] = table[(AType::numModes * AType::numAmount + a) * AType::numLevel + j];
    AType at; at.setFit (f); at.prepare (sr); at.setKnobs (k); at.reset();
    std::vector<float> L (inL, inL + n), R (inR, inR + n);
    float* ch[2] = { L.data(), R.data() };
    // with look-ahead the output is late by its latency: rendered past the end, the latency taken off
    const int la = at.latencySamples();
    L.resize ((size_t) (n + la), 0.0f); R.resize ((size_t) (n + la), 0.0f);
    float* c3[2] = { L.data(), R.data() };
    for (int s = 0; s < n + la; s += 512) { float* c2[2] = { c3[0] + s, c3[1] + s }; at.process (c2, 2, std::min (512, n + la - s)); }
    std::copy (L.begin() + la, L.begin() + la + n, outL); std::copy (R.begin() + la, R.begin() + la + n, outR);
    return 0;
}
