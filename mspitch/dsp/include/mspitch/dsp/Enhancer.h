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
            double knee = 2.0;              // how soft the side path's hold is (1 soft .. 8 hard)
            double airMult = 1.5;           // the Air band's lift against the others
            double attackMs = 0.0, releaseMs = 0.0;                    // > 0: instead of `speed`
            std::array<double, 4> bandTime { 1.0, 1.0, 1.0, 1.0 };     // each band's attack and release times x this
            std::array<double, 4> bandDepthDb { 0.0, 0.0, 0.0, 0.0 };  // each band's threshold, from depthDb
            double softLiftDb = 0.0, softDepthDb = -50.0;              // a second, gentle stage (knee 1): the quietest detail
            double xLowHz = 80.0, xMidHz = 3000.0, xAirHz = 9000.0;   // the band corners
        };

        // the default: fitted to Gem Dopamine's Plugin Lab renders (its default model, fully wet; 2026-11-07) by a null
        // test plus its level steps and sweep third-octaves - vocal, 1 kHz level steps, sweep, attack / release;
        // tools/glowfit. Residual under the reference render: vocal -22.8 dB, levels -33.9 dB, sweep -16.9 dB,
        // attack / release -34.6 dB (Dopamine's own effect on the vocal: -12.0 dB, so 10.9 dB of it matched);
        // level steps 0.55 dB rms off, sweep third-octaves 0.69 dB rms off.
        static Settings referenceDefault()
        {
            Settings s;
            s.character = Character::bands;
            s.liftDb = 7.156; s.depthDb = -25.63; s.knee = 13.46; s.airMult = 1.297;
            s.band = { 1.099, 1.258, 0.3347, 1.009 };
            s.xLowHz = 102.9; s.xMidHz = 4153.0; s.xAirHz = 12960.0;
            s.attackMs = 15.26; s.releaseMs = 94.36; s.outputDb = -1.959;
            s.bandTime = { 0.9651, 0.8631, 1.003, 1.087 };
            s.bandDepthDb = { 0.218, 1.235, -1.395, 1.002 };
            s.softLiftDb = 1.771; s.softDepthDb = -44.44;
            s.warmth = 0.0; s.mix = 1.0; s.autoGain = false;
            return s;
        }

        void prepare (double sampleRate);
        void set (const Settings& s)
        {
            const bool moved = s.xLowHz != settings.xLowHz || s.xMidHz != settings.xMidHz || s.xAirHz != settings.xAirHz;
            settings = s;
            if (moved) updateFilters();
        }
        void reset();
        // in place, 1 or 2 channels (the side path is linked: the louder channel decides)
        void process (float* const* ch, int numChannels, int numSamples);

        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double z1[2] {}, z2[2] {};
            double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
            void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        };
        // for the display: the lift each band gives now (dB, 0 = none), and the auto gain
        std::array<std::atomic<float>, 4> liftNowDb {};
        std::atomic<float> autoGainDb { 0.0f }, inDb { -100.0f }, outDb { -100.0f };

    private:
        static Biquad lowpass (double sr, double hz, double q);
        static Biquad highpass (double sr, double hz, double q);

        Settings settings;
        double sr = 44100.0;
        void updateFilters();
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
