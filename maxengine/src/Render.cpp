#include "maxengine/Render.h"
#include "maxengine/Player.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace maxengine
{
    Audio render (const Project& p, const RenderOptions& opt)
    {
        const long long total = std::llround (p.length * p.sampleRate);
        const int block = std::max (1, opt.blockSize);
        Player player (p, block, opt.threads);
        Audio out; out.sampleRate = p.sampleRate;
        out.ch.assign (2, std::vector<float> ((size_t) total, 0.0f));
        for (long long b0 = 0; b0 < total; b0 += block)
            player.process (out.ch[0].data() + b0, out.ch[1].data() + b0, (int) std::min<long long> (block, total - b0));
        return out;
    }

    NullResult nullTest (const Audio& ref, const Audio& test)
    {
        NullResult r;
        const size_t n = std::min (ref.frames(), test.frames());
        r.sameLength = ref.frames() == test.frames() && ref.channels() == test.channels();
        r.frames = (long long) n;
        const int chs = std::min (ref.channels(), test.channels());
        double sq = 0, rsq = 0, peak = 0;
        for (int c = 0; c < chs; ++c)
            for (size_t i = 0; i < n; ++i)
            {
                const double d = (double) test.ch[(size_t) c][i] - (double) ref.ch[(size_t) c][i];
                sq += d * d; rsq += (double) ref.ch[(size_t) c][i] * ref.ch[(size_t) c][i];
                peak = std::max (peak, std::abs (d));
            }
        const double count = (double) std::max<size_t> (1, n * (size_t) std::max (1, chs));
        auto db = [] (double v) { return v > 1.0e-20 ? 20.0 * std::log10 (v) : -400.0; };
        r.residualRmsDb = db (std::sqrt (sq / count)); r.residualPeakDb = db (peak);
        r.referenceRmsDb = db (std::sqrt (rsq / count));
        r.underReferenceDb = r.referenceRmsDb - r.residualRmsDb;
        return r;
    }
}
