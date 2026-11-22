#pragma once
// The key of a piece of music from its sound - chords, bass, anything pitched together (user 2026-11-23: the song's
// key read from the backing track, for cleaning a vocal by it). Ours, from published methods:
//   T. Fujishima, "Realtime chord recognition of musical sound", ICMC 1999 (the pitch-class profile);
//   E. Gomez, "Tonal description of polyphonic audio for music content processing", INFORMS J. Computing 18, 2006
//   (spectral peaks rather than bins, the tuning read from the peaks themselves);
//   C. Krumhansl, E. Kessler, 1982 (the major and minor key profiles a pitch-class profile is compared with).
// How: Hann frames of about 0.19 s, half overlapped; the spectral peaks between 65 Hz and 2.1 kHz, each placed by a
// parabola through its three bins; every frame's peaks, their weights summing to one, go into a histogram of the
// octave in 1 c steps. From it: the tuning (where the peaks sit against the semitone grid), the twelve pitch classes
// on that tuning, and the key whose profile fits them best. The confidence is how far the best key is ahead of the
// next one. It can be fed block by block (a plug-in on a track) or asked about a whole file.
// Where it stands (2026-11-23): chord progressions made in the unit test - right in every key, major and minor, the
// tuning within 4 c. Real backing tracks: NOT measured yet (none at hand). On four solo voices with known keys it
// named one right and three a fifth high with the right key second (a voice's third harmonic reads as a fifth): for a
// voice alone the pitch-track key of VocalMatch is the one to use.
// Standard C++20, no JUCE.
#include <array>
#include <complex>
#include <cstddef>
#include <string>
#include <vector>

namespace maxdsp::key
{
    struct Result
    {
        bool valid = false;                 // enough pitched sound was heard (2 s and more)
        int root = 0;                       // 0 = C ... 11 = B
        bool minor = false;
        double tuningCents = 0.0;           // the music's A against 440 Hz, -50 .. +50 c
        double confidence = 0.0;            // 0 .. 1: the best key's fit less the next key's
        double seconds = 0.0;               // how much sound it rests on
        std::array<double, 12> chroma {};   // the pitch classes' shares (sum 1), C first
        // the next best key (often the relative or the dominant: worth showing when the confidence is low)
        int secondRoot = 0; bool secondMinor = false;
        std::string name() const;           // "Bb minor"
        std::string secondName() const;
    };

    std::string keyName (int root, bool minor);

    class Finder
    {
    public:
        explicit Finder (double sampleRate = 48000.0);
        void reset();
        void push (const float* mono, size_t numSamples);       // any block size; not real-time safe on the first call only (it allocates in the constructor)
        Result result() const;
        // what another finder heard is added (clips of one track read one by one, at whatever rate each file has)
        void add (const Finder& other);
        double sampleRate() const { return sr; }

    private:
        void frame();
        double sr = 48000.0;
        size_t N = 8192, fill = 0;
        std::vector<float> ring, window;
        std::vector<std::complex<float>> buf;
        std::vector<float> mag;
        std::array<double, 1200> hist {};
        double heard = 0.0;                 // seconds of sound in the histogram
    };

    Result find (const float* mono, size_t numSamples, double sampleRate);
}
