#pragma once
// The playback graph, first form (ours; standard C++20), docs/engine/PLAN.md part 2.
// A Project is compiled into a plan: every track is a task that fills its own stereo buffer (its clips with gain and
// fades, then the fader and pan); the master adds the tracks IN TRACK ORDER and applies its volume. Tracks do not
// depend on each other, so they run on several threads - and because each writes only its own buffer and the sum has
// a fixed order, the output is the same to the last bit whatever the number of threads.
// process() takes no lock and allocates nothing: the workers are handed tasks through atomics and woken by a
// condition variable (notified without its mutex); the calling (audio) thread works too and waits for the
// stragglers by spinning.
#include "maxengine/Project.h"
#include "maxengine/Wav.h"
#include <atomic>
#include <memory>
#include <thread>

namespace maxengine
{
    class Player
    {
    public:
        // threads: the workers beside the calling thread (0 = everything on the calling thread)
        // loads the sources; throws std::runtime_error. `factory` makes the processors of the inserts (the built-in
        // test ones when it is empty or does not know a type; an unknown type is an error)
        Player (const Project&, int maxBlockSize, int threads = 0, ProcessorFactory factory = {});
        ~Player();
        Player (const Player&) = delete;
        Player& operator= (const Player&) = delete;

        // Delay compensation: processors that report a latency make everything else wait for them, so what comes out
        // of process() is the project `latency()` frames late - output frame f is timeline frame f - latency().
        int latency() const;
        long long position() const { return pos; }                       // output frames since the start (see latency())
        void setPosition (long long frame) { pos = frame; }
        // the next n frames (n <= maxBlockSize) into left / right; real-time safe
        void process (float* left, float* right, int n);

    private:
        struct Impl;
        std::unique_ptr<Impl> d;
        long long pos = 0;
    };
}
