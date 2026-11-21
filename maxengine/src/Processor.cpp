#include "maxengine/Processor.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace maxengine
{
    namespace
    {
        struct Gain : Processor
        {
            float g = 1;
            void prepare (double, int) override {}
            void process (float* l, float* r, int n, const ProcessContext&) override { for (int i = 0; i < n; ++i) { l[i] *= g; r[i] *= g; } }
        };
        struct Delay : Processor
        {
            int frames = 0; bool reported = false;
            std::vector<float> bl, br; size_t at = 0;
            void prepare (double, int) override { bl.assign ((size_t) std::max (1, frames), 0.0f); br = bl; at = 0; }
            int latencyFrames() const override { return reported ? frames : 0; }
            void reset() override { std::fill (bl.begin(), bl.end(), 0.0f); std::fill (br.begin(), br.end(), 0.0f); at = 0; }
            void process (float* l, float* r, int n, const ProcessContext&) override
            {
                if (frames <= 0) return;
                for (int i = 0; i < n; ++i)
                {
                    const float ol = bl[at], orr = br[at];
                    bl[at] = l[i]; br[at] = r[i];
                    l[i] = ol; r[i] = orr;
                    if (++at == bl.size()) at = 0;
                }
            }
        };
    }

    std::unique_ptr<Processor> makeBuiltIn (const Insert& in)
    {
        if (in.type == "gain") { auto p = std::make_unique<Gain>(); p->g = (float) std::pow (10.0, in.get ("db", 0.0) / 20.0); return p; }
        if (in.type == "polarity") { auto p = std::make_unique<Gain>(); p->g = -1.0f; return p; }
        if (in.type == "delay" || in.type == "latency")
        {
            auto p = std::make_unique<Delay>();
            p->frames = (int) std::llround (in.get ("frames", 0.0)); p->reported = in.type == "latency";
            return p;
        }
        return nullptr;
    }
}
