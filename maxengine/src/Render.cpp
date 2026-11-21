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
        Player::Options po; po.maxBlockSize = block; po.threads = opt.threads; po.processors = opt.factory; po.readers = opt.readers;
        Player player (p, po);
        // the output is latency() frames late (delay compensation): that much is played first and dropped, so the
        // file starts at the project's start
        const long long late = player.latency();
        Audio out; out.sampleRate = p.sampleRate;
        out.ch.assign (2, std::vector<float> ((size_t) total, 0.0f));
        std::vector<float> l ((size_t) block), r ((size_t) block);
        const long long pre = std::max (0LL, opt.preRollFrames);
        if (pre > 0) player.setPosition (-pre);
        for (long long f = -pre, n = 0; f < total + late; f += n)
        {
            n = std::min<long long> (block, (f < 0 ? 0 : total + late) - f);
            player.setPlaying (f >= 0);
            player.process (l.data(), r.data(), (int) n);
            for (int i = 0; i < (int) n; ++i)
            {
                const long long at = f + i - late;
                if (at >= 0) { out.ch[0][(size_t) at] = l[(size_t) i]; out.ch[1][(size_t) at] = r[(size_t) i]; }
            }
        }
        return out;
    }

    NullResult nullTest (const Audio& ref, const Audio& test, long long skip)
    {
        NullResult r;
        const size_t n = std::min (ref.frames(), test.frames());
        r.sameLength = ref.frames() == test.frames() && ref.channels() == test.channels();
        r.frames = (long long) n;
        const int chs = std::min (ref.channels(), test.channels());
        double sq = 0, rsq = 0, peak = 0;
        for (int c = 0; c < chs; ++c)
            for (size_t i = (size_t) std::max (0LL, skip); i < n; ++i)
            {
                const double d = (double) test.ch[(size_t) c][i] - (double) ref.ch[(size_t) c][i];
                sq += d * d; rsq += (double) ref.ch[(size_t) c][i] * ref.ch[(size_t) c][i];
                peak = std::max (peak, std::abs (d));
            }
        const double count = (double) std::max<size_t> (1, (n > (size_t) std::max (0LL, skip) ? n - (size_t) std::max (0LL, skip) : 0) * (size_t) std::max (1, chs));
        auto db = [] (double v) { return v > 1.0e-20 ? 20.0 * std::log10 (v) : -400.0; };
        r.residualRmsDb = db (std::sqrt (sq / count)); r.residualPeakDb = db (peak);
        r.referenceRmsDb = db (std::sqrt (rsq / count));
        r.underReferenceDb = r.referenceRmsDb - r.residualRmsDb;
        return r;
    }
}
