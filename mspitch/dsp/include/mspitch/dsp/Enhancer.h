#pragma once
// Max Glow: an enhancer that lifts the quiet detail already in the sound (it does not make new harmonics).
// The idea is the old, public one of a tape noise-reduction encoder used on its own: the dry signal passes untouched,
// and beside it a side path, split into bands, is compressed hard above a low threshold and added back. Quiet detail
// in a band (breath, room, the air of a voice, the tail of a note) comes up by up to `liftDb`; loud parts of the band
// get almost nothing (the side path is held at the threshold), so the sound gets denser and brighter without getting
// louder at its peaks. Our own implementation (standard C++ only, reused by the V2 plug-in); no product's code.
//   character "Bands"   : 4 fixed bands (below 80 Hz, 80 Hz - 3 kHz, above 3 kHz, above 9 kHz - the last lifts more)
//   character "Sliding" : a high and a low shelf whose corner slides away from the loud part of the spectrum, so only
//                         what is quiet near it is lifted (gentler on dense mixes)
#include <array>
#include <atomic>
#include <cmath>

namespace mspitch
{
    class Enhancer
    {
    public:
        enum class Character { bands = 0, sliding = 1 };
        struct Settings
        {
            Character character = Character::bands;
            double liftDb = 10.0;           // the most a quiet band comes up (0..15)
            double depthDb = -40.0;         // the threshold: the band level (dBFS) under which the full lift is given
            int speed = 1;                  // 0 fast (1 / 40 ms), 1 medium (3 / 120 ms), 2 slow (10 / 400 ms)
            std::array<double, 4> band { 1.0, 1.0, 1.0, 1.0 };  // Low, Mid, High, Air (0..1.5) - Sliding uses Low and High
            double warmth = 0.0;            // 0..1: soft saturation on the lift path only
            double mix = 1.0;               // 0..1
            double outputDb = 0.0;
            bool autoGain = true;           // the average level kept as it came in (slow, ~3 s)
        };

        void prepare (double sampleRate);
        void set (const Settings& s) { settings = s; }
        void reset();
        // in place, 1 or 2 channels (the side path is linked: the louder channel decides)
        void process (float* const* ch, int numChannels, int numSamples);

        // for the display: the lift each band gives now (dB, 0 = none), and the auto gain
        std::array<std::atomic<float>, 4> liftNowDb {};
        std::atomic<float> autoGainDb { 0.0f }, inDb { -100.0f }, outDb { -100.0f };

    private:
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double z1[2] {}, z2[2] {};
            double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
            void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        };
        static Biquad lowpass (double sr, double hz, double q);
        static Biquad highpass (double sr, double hz, double q);

        Settings settings;
        double sr = 44100.0;
        // bands: two filters each (4th order slopes)
        std::array<Biquad, 4> f1, f2, f3;
        std::array<double, 4> env {}, gain {};
        // sliding: the side path's shelves, recomputed every 32 samples
        Biquad slideHi1, slideHi2, slideLo1, slideLo2;
        double hiCorner = 2000.0, loCorner = 400.0, hiEnv = 0, loEnv = 0, hiGain = 0, loGain = 0;
        int sinceSlide = 0;
        double inPow = 0, outPow = 0, agDb = 0, meterIn = 0, meterOut = 0;
    };
}
