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

    // a MIDI message at a place in a block: `frame` is its offset into the block (0 .. n - 1), as the processor hears it
    struct MidiEvent { int frame = 0; unsigned char status = 0, data1 = 0, data2 = 0; };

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
        // the same with a key (a side-chain: another track's output, lined up in time with this processor's own
        // input by the engine). keyLeft == nullptr: the key is silent this block. Called instead of process() for an
        // insert whose `sidechain` names a track; a processor that has no use for a key just processes.
        virtual void processKeyed (float* left, float* right, const float* keyLeft, const float* keyRight, int n, const ProcessContext& c)
        {
            (void) keyLeft; (void) keyRight; process (left, right, n, c);
        }
        // an instrument (a synth, a sampler): true = it is given the track's MIDI. Asked after prepare().
        virtual bool acceptsMidi() const { return false; }
        // the same as process() with the MIDI of this block (sorted by frame; a note-off before a note-on at one frame;
        // numEvents may be 0). Called instead of process() for an insert that accepts MIDI; real-time safe.
        virtual void processMidi (float* left, float* right, int n, const MidiEvent* events, int numEvents, const ProcessContext& c)
        {
            (void) events; (void) numEvents; process (left, right, n, c);
        }
        // stop and seek: forget what is sounding (a held note, a tail) - not called from the audio thread
        virtual void reset() {}
    };

    // an insert as the project names it: a type and its numbers
    struct Insert
    {
        std::string type; std::map<std::string, double> params;
        // a side-chain: the track (an index into Project::tracks) whose output - after its inserts and fader - is this
        // insert's key, or -1. A track that is not heard (muted, or not soloed) still gives its key: today's engine
        // takes the key before the track's mute (read in its graph builder, 2026-11-22), so a muted "ghost" track
        // keeps ducking - unlike a send, which a track that is not heard does not feed.
        int sidechain = -1;
        double get (const std::string& k, double f) const { auto it = params.find (k); return it == params.end() ? f : it->second; }
    };

    // makes the processor for an insert, or nullptr when it does not know the type
    using ProcessorFactory = std::function<std::unique_ptr<Processor> (const Insert&)>;

    // the built-in test processors: "sine" (an instrument: one sine per held note at its MIDI pitch, velocity / 127 x
    // db (default -12), a `release` of frames (48) after the note-off; `latency` frames late and reported - what a
    // look-ahead synth does; ADDS to the track's audio), "gain" (db), "polarity", "delay" (frames: late and NOT reported),
    // "latency" (frames: late and reported - what a look-ahead plug-in does), "key" (adds its key x db to the signal),
    // "duck" (turns the signal down by `amount` x the key's level, sample by sample, to nothing at most)
    std::unique_ptr<Processor> makeBuiltIn (const Insert&);
}
