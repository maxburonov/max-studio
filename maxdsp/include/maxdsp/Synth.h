// Max Synth engine (user 2026-11-23): a clean, rich, analog-natural wavetable synthesiser. Standard C++20, no JUCE.
//
//  - two bandlimited wavetable oscillators (10 tables x 16 morph frames x 11 octave mip levels), up to 8-voice unison each
//  - a breath generator (tone + resonant filtered air) for flutes such as the shakuhachi: chiff, scoop, vibrato by the matrix
//  - sub oscillator and noise, 24 dB / 12 dB ladder (two sub-steps per sample, tanh feedback) and a state-variable HP / BP
//  - two envelopes, two LFOs, eight-slot mod matrix, four macros, poly / legato / mono with glide
//  - arpeggiator and a 16-step sequencer (host-synced when the host gives a position)
//  - analog model: per-voice drift and component spread, soft saturation, gentle top-end tilt - nothing static, nothing brittle
//  - effects: drive, ensemble chorus, ping-pong delay (tempo sync), FDN reverb
// The engine only follows a Patch; the preset bank lives in SynthPresets.h.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace maxdsp::synth
{
constexpr int kSlots = 8, kMacros = 4, kMaxVoices = 32, kPool = 40, kMaxUnison = 8, kSteps = 16;

enum class Src : uint8_t { None, Lfo1, Lfo2, Env2, Velocity, ModWheel, Aftertouch, Key, Macro1, Macro2, Macro3, Macro4, Random, Fall, Count };
enum class Dst : uint8_t { None, PosA, PosB, PitchA, PitchB, Cutoff, Reso, Drive, Amp, Pan, Lfo1Rate, Lfo2Rate, DetuneA, DetuneB, Sub, Noise, Air, Count };

struct Slot { Src src = Src::None; Dst dst = Dst::None; float amount = 0.0f; };   // amount -1..1

struct OscParams
{
    bool on = true;
    int table = 0;          // 0..9, see tableNames()
    float pos = 0.0f;       // 0..1 morph position
    int oct = 0;            // -3..3
    float fine = 0.0f;      // cents
    int unison = 1;         // 1..8
    float detune = 0.0f;    // cents (spread of the outer voices)
    float spread = 0.6f;    // stereo spread of the unison voices 0..1
    float level = 0.8f;     // 0..1.5
    float phase = -1.0f;    // 0..1 fixed start phase, <0 = random
};

struct BreathParams        // the flute generator
{
    bool on = false;
    float level = 0.0f;     // 0..1.5
    float tone = 0.3f;      // 0 pure sine .. 1 richer (2nd, 3rd harmonic)
    float air = 0.5f;       // breath noise 0..1
    float focus = 0.5f;     // 0 broad hiss .. 1 tightly pitched air
    int oct = 0;
};

struct FilterParams
{
    bool on = true;
    int type = 0;           // 0 ladder 24, 1 ladder 12, 2 high-pass, 3 band-pass
    float cutoff = 8000.0f; // Hz
    float reso = 0.1f;      // 0..1
    float drive = 0.2f;     // 0..1
    float env = 0.0f;       // -1..1 (x 7 octaves of envelope 2)
    float key = 0.3f;       // 0..1 key tracking
    int satCurve = 0;       // saturation after filter 1: 0 off, 1 light, 2 soft, 3 hard, 4 fold
    float satAmt = 0.5f;    // 0..1 how hard it is driven
};

struct Filter2Params      // a second, 12 dB state-variable filter
{
    bool on = false;
    int type = 0;           // 0 low-pass, 1 high-pass, 2 band-pass, 3 band-stop
    float offset = 0.0f;    // octaves from filter 1's cutoff (follows its envelope / key / modulation), -5..5
    float reso = 0.1f;      // 0..1
    int routing = 0;        // 0 serial (1 -> saturation -> 2), 1 parallel, 2 split (osc A, sub, breath -> 1; osc B, noise -> 2)
    float balance = 0.0f;   // -1 filter 1 only .. 0 both .. +1 filter 2 only
};

struct EnvParams { float a = 0.005f, d = 0.3f, s = 0.8f, r = 0.3f; };   // seconds, sustain 0..1

struct LfoParams
{
    int shape = 0;          // 0 sine, 1 triangle, 2 saw, 3 square, 4 sample & hold
    float rate = 4.0f;      // Hz (free)
    float depth = 1.0f;     // scales the source in the matrix
    float fade = 0.0f;      // seconds of fade-in per note
    int sync = 0;           // 0 free, else a division (1:1/4 2:1/8 3:1/16 4:1/2 5:1 bar)
};

struct ArpParams
{
    bool on = false;
    int mode = 0;           // 0 up, 1 down, 2 up-down, 3 random, 4 as played, 5 sequencer
    int rate = 3;           // 0 1/4, 1 1/8, 2 1/8T, 3 1/16, 4 1/16T, 5 1/32
    float gate = 0.6f;      // 0.05..1
    float swing = 0.0f;     // 0..1
    int octaves = 1;        // 1..4
    bool latch = false;
    int seqLen = 16;
    std::array<int8_t, kSteps> seqNote {};       // semitones above the lowest held key
    std::array<float, kSteps> seqVel {};         // 0 = rest
    std::array<bool, kSteps> seqTie {};          // the step is held into the next one
};

// A phrase: a melody of up to 96 notes that plays in time while a key is held, transposed by (key - root). For the long lines (a flute
// melody, a bass line) that do not fit the 16 steps of the sequencer.
constexpr int kPhrase = 96;
struct PhraseNote { float beat = 0.0f, len = 1.0f; int8_t semi = 0; float vel = 0.8f; };
struct PhraseParams
{
    bool on = false;
    int root = 69;                 // the key that plays the phrase as written
    float loopBeats = 64.0f;
    float gate = 1.0f;             // x the written length
    int count = 0;
    std::array<PhraseNote, kPhrase> notes {};
};

struct FxParams
{
    float drive = 0.0f;                          // 0..1 tube-like saturation
    float chorus = 0.0f, chorusRate = 0.5f, chorusDepth = 0.5f;
    float delay = 0.0f, delayMs = 375.0f, delayFb = 0.35f; int delaySync = 0;   // 0 free, 1 1/4, 2 1/8, 3 1/8 dotted, 4 1/16
    float delayTone = 0.6f;                      // feedback low-pass 0..1
    float reverb = 0.0f, reverbSize = 0.5f, reverbDamp = 0.5f, reverbPre = 0.0f;   // pre-delay 0..1 = 0..100 ms
    float width = 1.0f;                          // 0..1.5
    float tilt = 0.0f;                           // -1 darker .. +1 brighter (a gentle shelf)
    float lowCut = 0.0f;                         // Hz, 0 = off: a 12 dB high-pass at the output, so pads / leads leave the low end to the bass
    float boost = 0.0f, boostTune = 0.5f;        // analog low-end boost 0..1 (saturating), tuned 50..160 Hz
};

struct Patch
{
    OscParams a, b;
    BreathParams breath;
    float sub = 0.0f; int subWave = 0;           // 0 sine, 1 triangle
    float noise = 0.0f;
    FilterParams filter;
    Filter2Params filter2;
    float punch = 0.0f;                          // 0..1 a short push on the attack of every note
    EnvParams amp, env2;
    LfoParams lfo1, lfo2;
    std::array<Slot, kSlots> matrix {};
    std::array<float, kMacros> macro { 0, 0, 0, 0 };
    float analog = 0.5f;                         // drift + component spread 0..1
    float glide = 0.0f;                          // seconds
    int mode = 0;                                // 0 poly, 1 legato, 2 mono
    int voices = 16;
    float bend = 2.0f;
    float master = 0.7f;
    FxParams fx;
    ArpParams arp;
    PhraseParams phrase;
};

struct Preset
{
    std::string name, category, type, pack, tags;   // tags: "warm wide slow"
    int rating = 3;                                 // 1..5 (house opinion)
    std::array<uint8_t, 6> character {};            // dark, bright, active, spiky, wide, dirty (0..4)
    Patch patch;
};

const char* tableName (int t);
int tableCount();

class Engine
{
public:
    Engine();
    ~Engine();
    void prepare (double sampleRate, int maxBlock);
    void reset();
    void setPatch (const Patch& p);                 // audio thread (or while not processing)
    const Patch& patch() const;
    void noteOn (int note, float velocity);        // velocity 0..1
    void noteOff (int note);
    void allNotesOff();
    void pitchBend (float v);                      // -1..1
    void modWheel (float v);
    void aftertouch (float v);
    void sustain (bool down);
    void setMacro (int i, float v);                // 0..1
    void setTempo (double bpm);
    void setHost (bool playing, double ppq);       // optional: host position for the arp / sync
    void process (float* left, float* right, int n);   // overwrites
    int activeVoices() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
