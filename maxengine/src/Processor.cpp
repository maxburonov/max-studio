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
        // the test instrument: a sine per held note, a straight release, an optional reported latency (its sound is late by it)
        struct Sine : Processor
        {
            float level = 0.25f; int release = 48, latency = 0;
            double sampleRate = 48000;
            struct Voice { bool held = false; bool on = false; double phase = 0, inc = 0; float amp = 0, env = 0; };
            Voice voices[128];
            std::vector<float> dl, dr; size_t at = 0;
            void prepare (double sr, int) override
            {
                sampleRate = sr;
                dl.assign ((size_t) std::max (1, latency), 0.0f); dr = dl; at = 0;
                reset();
            }
            int latencyFrames() const override { return latency; }
            bool acceptsMidi() const override { return true; }
            void reset() override
            {
                for (auto& v : voices) v = Voice();
                std::fill (dl.begin(), dl.end(), 0.0f); std::fill (dr.begin(), dr.end(), 0.0f); at = 0;
            }
            void process (float* l, float* r, int n, const ProcessContext& c) override { processMidi (l, r, n, nullptr, 0, c); }
            void processMidi (float* l, float* r, int n, const MidiEvent* ev, int count, const ProcessContext&) override
            {
                int e = 0;
                const float step = release > 0 ? 1.0f / (float) release : 1.0f;
                for (int i = 0; i < n; ++i)
                {
                    for (; e < count && ev[e].frame <= i; ++e)
                    {
                        const int kind = ev[e].status & 0xf0, key = ev[e].data1 & 127;
                        auto& v = voices[key];
                        if (kind == 0x90 && ev[e].data2 > 0)
                        {
                            v.on = true; v.held = true; v.phase = 0; v.inc = 2.0 * 3.14159265358979323846 * 440.0 * std::pow (2.0, (key - 69) / 12.0) / sampleRate;
                            v.amp = level * (float) ev[e].data2 / 127.0f; v.env = 1.0f;
                        }
                        else if (kind == 0x80 || kind == 0x90) v.held = false;
                    }
                    float s = 0;
                    for (auto& v : voices)
                    {
                        if (! v.on) continue;
                        s += v.amp * v.env * (float) std::sin (v.phase);
                        v.phase += v.inc;
                        if (! v.held) { v.env -= step; if (v.env <= 0.0f) { v.on = false; v.env = 0.0f; } }
                    }
                    if (latency > 0)
                    {
                        const float ol = dl[at]; dl[at] = s; s = ol;
                        l[i] += s; r[i] += s;
                        // (one delay line serves both sides: the signal is mono)
                        if (++at == dl.size()) at = 0;
                    }
                    else { l[i] += s; r[i] += s; }
                }
            }
        };
    }

    std::unique_ptr<Processor> makeBuiltIn (const Insert& in)
    {
        if (in.type == "sine")
        {
            auto p = std::make_unique<Sine>();
            p->level = (float) std::pow (10.0, in.get ("db", -12.0) / 20.0);
            p->release = std::max (0, (int) std::llround (in.get ("release", 48.0)));
            p->latency = std::max (0, (int) std::llround (in.get ("latency", 0.0)));
            return p;
        }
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
