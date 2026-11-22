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
        // the two keyed ones: with no key they leave the signal alone
        struct Key : Processor
        {
            float g = 1; bool duck = false;
            void prepare (double, int) override {}
            void process (float*, float*, int, const ProcessContext&) override {}
            void processKeyed (float* l, float* r, const float* kl, const float* kr, int n, const ProcessContext&) override
            {
                if (kl == nullptr) return;
                if (! duck) for (int i = 0; i < n; ++i) { l[i] += kl[i] * g; r[i] += kr[i] * g; }
                else for (int i = 0; i < n; ++i)
                {
                    const float d = 1.0f - std::min (1.0f, g * 0.5f * (std::abs (kl[i]) + std::abs (kr[i])));
                    l[i] *= d; r[i] *= d;
                }
            }
        };
    }

    std::unique_ptr<Processor> makeBuiltIn (const Insert& in)
    {
        if (in.type == "key") { auto p = std::make_unique<Key>(); p->g = (float) std::pow (10.0, in.get ("db", 0.0) / 20.0); return p; }
        if (in.type == "duck") { auto p = std::make_unique<Key>(); p->duck = true; p->g = (float) in.get ("amount", 1.0); return p; }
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
