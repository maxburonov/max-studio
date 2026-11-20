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
        Player (const Project&, int maxBlockSize, int threads = 0);      // loads the sources; throws std::runtime_error
        ~Player();
        Player (const Player&) = delete;
        Player& operator= (const Player&) = delete;

        long long position() const { return pos; }                       // frames from the project's start
        void setPosition (long long frame) { pos = frame; }
        // the next n frames (n <= maxBlockSize) into left / right; real-time safe
        void process (float* left, float* right, int n);

    private:
        struct Impl;
        std::unique_ptr<Impl> d;
        long long pos = 0;
    };
}
