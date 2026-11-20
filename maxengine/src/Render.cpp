#include "maxengine/Render.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace maxengine
{
    namespace
    {
        struct PreparedClip
        {
            const Audio* src = nullptr;
            long long start = 0, end = 0;        // timeline frames [start, end)
            long long offset = 0;                // source frame at `start`
            float gain = 1;
            long long fadeIn = 0, fadeOut = 0;   // frames
            Fade fadeInType = Fade::linear, fadeOutType = Fade::linear;
        };
        struct PreparedTrack { std::vector<PreparedClip> clips; float l = 1, r = 1; bool on = true; };
    }

    Audio render (const Project& p, const RenderOptions& opt)
    {
        const double sr = p.sampleRate;
        const long long total = std::llround (p.length * sr);
        const int block = std::max (1, opt.blockSize);

        std::map<std::string, Audio> files;
        for (auto& [key, file] : p.sources)
        {
            (void) file;
            auto a = readWav (p.sourcePath (key));
            if (a.sampleRate != sr) throw std::runtime_error ("source " + key + " is at " + std::to_string ((int) a.sampleRate) + " Hz (v0 plays sources at the project's rate only)");
            files[key] = std::move (a);
        }

        bool anySolo = false;
        for (auto& t : p.tracks) anySolo = anySolo || t.solo;
        std::vector<PreparedTrack> tracks;
        for (auto& t : p.tracks)
        {
            PreparedTrack pt;
            pt.on = ! t.mute && (! anySolo || t.solo);
            panGains (t.volumeDb, t.pan, p.panLaw, pt.l, pt.r);
            for (auto& c : t.clips)
            {
                if (c.mute || c.length <= 0) continue;
                PreparedClip pc;
                pc.src = &files.at (c.source);
                pc.start = std::llround (c.start * sr); pc.end = std::llround ((c.start + c.length) * sr);
                pc.offset = std::llround (c.offset * sr);
                pc.gain = (float) std::pow (10.0, c.gainDb / 20.0);
                pc.fadeIn = std::llround (c.fadeIn * sr); pc.fadeOut = std::llround (c.fadeOut * sr);
                pc.fadeInType = c.fadeInType; pc.fadeOutType = c.fadeOutType;
                pt.clips.push_back (pc);
            }
            tracks.push_back (std::move (pt));
        }
        float ml = 1, mr = 1;
        panGains (p.masterVolumeDb, 0.0, PanLaw::linear, ml, mr);

        Audio out; out.sampleRate = sr;
        out.ch.assign (2, std::vector<float> ((size_t) total, 0.0f));
        std::vector<float> tl ((size_t) block), tr ((size_t) block);
        for (long long b0 = 0; b0 < total; b0 += block)
        {
            const int n = (int) std::min<long long> (block, total - b0);
            for (auto& t : tracks)
            {
                if (! t.on || t.clips.empty()) continue;
                std::fill (tl.begin(), tl.begin() + n, 0.0f); std::fill (tr.begin(), tr.begin() + n, 0.0f);
                bool any = false;
                for (auto& c : t.clips)
                {
                    const long long a = std::max (b0, c.start), e = std::min (b0 + n, c.end);
                    if (e <= a) continue;
                    any = true;
                    const auto& L = c.src->ch[0];
                    const auto& R = c.src->ch[c.src->channels() > 1 ? 1 : 0];
                    const long long have = (long long) c.src->frames();
                    for (long long i = a; i < e; ++i)
                    {
                        const long long s = c.offset + (i - c.start);
                        if (s < 0 || s >= have) continue;
                        float g = c.gain;
                        if (c.fadeIn > 0 && i - c.start < c.fadeIn) g *= fadeGain (c.fadeInType, (float) ((double) (i - c.start) / (double) c.fadeIn));
                        if (c.fadeOut > 0 && c.end - i <= c.fadeOut) g *= fadeGain (c.fadeOutType, (float) ((double) (c.end - i) / (double) c.fadeOut));
                        tl[(size_t) (i - b0)] += L[(size_t) s] * g;
                        tr[(size_t) (i - b0)] += R[(size_t) s] * g;
                    }
                }
                if (! any) continue;
                auto* ol = out.ch[0].data() + b0; auto* orr = out.ch[1].data() + b0;
                for (int i = 0; i < n; ++i) { ol[i] += tl[(size_t) i] * t.l; orr[i] += tr[(size_t) i] * t.r; }
            }
            if (ml != 1.0f || mr != 1.0f)
            {
                auto* ol = out.ch[0].data() + b0; auto* orr = out.ch[1].data() + b0;
                for (int i = 0; i < n; ++i) { ol[i] *= ml; orr[i] *= mr; }
            }
        }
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
