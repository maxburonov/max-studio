#pragma once
// Audio files as the engine plays them (ours; standard C++20), docs/engine/PLAN.md part 3.
// A file is never loaded whole: it is read in chunks around the places it is being played ("cursors"), ahead of
// them, by a loader that is NOT the audio thread. The audio thread only copies from chunks that are there; a chunk
// that is not there yet plays as silence and is counted (an underrun) - it never waits for the disk.
// Offline (a render) the read simply loads what it needs first.
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace maxengine
{
    // a file being read: the app gives one per format it can open (through its own readers); ours reads WAV
    struct FileReader
    {
        virtual ~FileReader() = default;
        virtual double sampleRate() const = 0;
        virtual int channels() const = 0;
        virtual long long frames() const = 0;
        // n frames from `start` into dest[channel][frame] (inside the file); false when the read failed. Not real-time
        // safe; called by one thread at a time.
        virtual bool read (long long start, int n, float* const* dest) = 0;
    };
    // the same file read from its last frame to its first (a reversed clip)
    std::unique_ptr<FileReader> reversedReader (std::unique_ptr<FileReader> in);
    using ReaderFactory = std::function<std::unique_ptr<FileReader> (const std::string& path)>;
    std::unique_ptr<FileReader> openWavReader (const std::string& path);      // throws std::runtime_error

    class StreamSource
    {
    public:
        StreamSource (std::unique_ptr<FileReader>, int chunkFrames = 16384);
        ~StreamSource();

        double sampleRate() const { return rate; }
        int channels() const { return chans; }
        long long frames() const { return total; }

        // one place the file is played from (a clip). Made before playing; not real-time safe.
        struct Cursor { std::atomic<long long> pos { -1 }; };
        Cursor* addCursor();

        // n frames from `start` into left / right (a mono file on both), silence outside the file. Real-time safe when
        // `wait` is false: frames whose chunk is not loaded are silence and the miss is counted. `wait` (offline): the
        // chunk is loaded first.
        void read (Cursor&, long long start, int n, float* left, float* right, bool wait);

        // the loader's work (never on the audio thread): chunks around every cursor loaded (one before, `ahead`
        // after), chunks nobody is near given back. `epoch`: a count that grows with every audio block - a chunk
        // taken away is only freed two blocks later, when no audio thread can still be copying from it.
        // True when it loaded something.
        bool service (int aheadChunks, long long epoch);
        // every chunk the cursors need right now, loaded before returning (before play starts, after a jump)
        void preload (int aheadChunks, long long epoch) { while (service (aheadChunks, epoch)) {} }

        long long misses() const { return missed.load(); }      // frames played as silence because their chunk was not there

    private:
        float* load (long long chunk);
        std::unique_ptr<FileReader> reader;
        double rate = 0; int chans = 0; long long total = 0; int chunk = 16384;
        std::vector<std::atomic<float*>> slots;         // per chunk: channels x chunkFrames floats, or null
        std::deque<Cursor> cursors;
        std::mutex io;                                  // the reader, the retired list
        std::vector<std::pair<float*, long long>> retired;
        std::vector<float*> spare;
        std::atomic<long long> missed { 0 };
    };
}
