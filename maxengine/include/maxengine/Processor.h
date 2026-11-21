#pragma once
// A processor: anything that changes a track's audio in place - a plug-in, one of ours or a hosted one (ours;
// standard C++20). The engine knows only this interface; the app wraps what it hosts (docs/engine/PLAN.md part 6).
// The few built-in ones here are for the engine's own tests.
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace maxengine
{
    // where a block is: the timeline frame of its first frame AS THIS PROCESSOR HEARS IT (delay compensation already
    // taken off), for what follows the song - a hosted plug-in's own automation, tempo-synced effects
    struct ProcessContext { long long timelineFrame = 0; double sampleRate = 48000; bool playing = true; bool rendering = false; };

    class Processor
    {
    public:
        virtual ~Processor() = default;
        virtual void prepare (double sampleRate, int maxBlockSize) = 0;
        // frames by which its output is late (a look-ahead, a linear-phase filter ...): the engine lines everything
        // else up with it. Asked after prepare().
        virtual int latencyFrames() const { return 0; }
        // n <= maxBlockSize frames, stereo, in place; real-time safe
        virtual void process (float* left, float* right, int n, const ProcessContext&) = 0;
        virtual void reset() {}
    };

    // an insert as the project names it: a type and its numbers
    struct Insert { std::string type; std::map<std::string, double> params; double get (const std::string& k, double f) const { auto it = params.find (k); return it == params.end() ? f : it->second; } };

    // makes the processor for an insert, or nullptr when it does not know the type
    using ProcessorFactory = std::function<std::unique_ptr<Processor> (const Insert&)>;

    // the built-in test processors: "gain" (db), "polarity", "delay" (frames: late and NOT reported),
    // "latency" (frames: late and reported - what a look-ahead plug-in does)
    std::unique_ptr<Processor> makeBuiltIn (const Insert&);
}
