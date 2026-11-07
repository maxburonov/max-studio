#pragma once
// Synthetic test signals with a known pitch (the ground truth comes free): notes at exact cents (any cents, not only
// the 12-TET grid), vibrato (depth / rate / onset), portamento into a note, short melismas, rests and noise.
// The voice is a harmonic tone with a vowel-like spectral envelope, so pitch trackers see what they see in singing.
#include "mspitch/core/Signal.h"
#include <cstdint>
#include <string>
#include <vector>

namespace mspitch
{
    struct SynthNote
    {
        double start = 0.0, duration = 0.5;     // seconds
        double cents = 6900.0;                  // absolute (MIDI note * 100): 6900 = A4
        double vibratoDepth = 0.0;              // cents, peak (+-)
        double vibratoRate = 5.5;               // Hz
        double vibratoOnset = 0.15;             // seconds until the vibrato has its full depth
        double glideIn = 0.0;                   // seconds of portamento from the previous note's pitch (0 = a jump)
        double gainDb = 0.0;
        std::string label;                      // "stable", "vibrato", "portamento", "melisma" (what the test is about)
    };

    struct SynthScore
    {
        std::string name;
        double sampleRate = 44100.0;
        std::vector<SynthNote> notes;
        double noiseDb = -200.0;                // white noise, dB relative to full scale RMS (-200 = none)
        double breathDb = -200.0;               // noise bursts in the rests (consonant / breath stand-in)
        int harmonics = 24;
        double formantShift = 1.0;              // scales the vowel envelope (1 = an "a"-like vowel)
        uint32_t seed = 1;
    };

    // the true pitch at hop steps: cents (0 where unvoiced) and the voiced flag
    struct GroundTruth
    {
        double hopSeconds = 0.005;
        std::vector<double> cents;
        std::vector<bool> voiced;
        std::vector<int> noteIndex;             // which note is sounding (-1 = none)
    };

    Signal synthesize (const SynthScore& score, GroundTruth* truth = nullptr, double truthHopSeconds = 0.005);

    // the pitch curve of the score at time t (cents; < 0 = no note sounding), and which note it belongs to
    double scorePitchAt (const SynthScore& score, double t, int* noteIndex = nullptr);

    // writes the score and the ground truth as JSON (for research/ and for listening tests)
    bool writeGroundTruthJson (const std::string& path, const SynthScore& score, const GroundTruth& truth);

    // ready-made scores for the tests: each one isolates one kind of material
    namespace TestScores
    {
        SynthScore stableMicrotonal (double sampleRate = 44100.0);     // held notes on 12-TET and between (+-14, +33, -47 cents ...)
        SynthScore lowMaleRegister (double sampleRate = 44100.0);      // E2-A3 (82-220 Hz)
        SynthScore highRegister (double sampleRate = 44100.0);         // C5-A5
        SynthScore vibrato (double sampleRate = 44100.0);              // depths 20 / 50 / 100 cents, rates 4.5-7 Hz
        SynthScore portamento (double sampleRate = 44100.0);           // slides of 2-7 semitones over 80-300 ms
        SynthScore melisma (double sampleRate = 44100.0);              // runs of 90-140 ms notes with short glides
        SynthScore withNoise (double snrDb, double sampleRate = 44100.0);   // the microtonal score with white noise
        SynthScore phrases (uint32_t seed, double sampleRate = 44100.0);   // song-like: phrases, breaths, mixed notes
        std::vector<SynthScore> all (double sampleRate = 44100.0);
    }
}
