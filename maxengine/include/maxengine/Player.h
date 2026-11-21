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
#include "maxengine/Source.h"
#include <atomic>
#include <memory>
#include <thread>

namespace maxengine
{
    class Player
    {
    public:
        // threads: the workers beside the calling thread (0 = everything on the calling thread)
        struct Options
        {
            int maxBlockSize = 512;
            int threads = 0;                 // the workers beside the calling thread
            ProcessorFactory processors;     // the inserts' processors (the built-in test ones when empty / unknown type)
            ReaderFactory readers;           // opens a source file (ours reads WAV when empty)
            // real time: files are read ahead by a loader thread and process() never waits for the disk (a piece that
            // is not there yet is silence, counted in underruns()). Not real time (a render): process() reads what it
            // needs itself.
            bool realTime = false;
            int chunkFrames = 16384, aheadChunks = 4;
        };
        Player (const Project&, const Options&);                          // opens the sources; throws std::runtime_error
        Player (const Project& p, int maxBlockSize, int threads = 0, ProcessorFactory processors = {})
            : Player (p, [&] { Options o; o.maxBlockSize = maxBlockSize; o.threads = threads; o.processors = std::move (processors); return o; }()) {}
        ~Player();
        Player (const Player&) = delete;
        Player& operator= (const Player&) = delete;

        // Delay compensation: processors that report a latency make everything else wait for them, so what comes out
        // of process() is the project `latency()` frames late - output frame f is timeline frame f - latency().
        int latency() const;
        long long position() const { return pos; }                       // output frames since the start (see latency())
        // jumps there; in real time the files' pieces for that place are loaded before it returns (not for the audio
        // thread: stop, set the position, start)
        void setPosition (long long frame);
        // whether the song is running (processors are told: a tempo-synced effect follows the song only then)
        void setPlaying (bool);
        long long underruns() const;         // frames played as silence because the disk was late (real time only)
        // the next n frames (n <= maxBlockSize) into left / right; real-time safe
        void process (float* left, float* right, int n);

    private:
        struct Impl;
        std::unique_ptr<Impl> d;
        long long pos = 0;
    };
}
