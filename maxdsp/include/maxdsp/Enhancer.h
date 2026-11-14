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
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include "Adaa.h"

namespace maxdsp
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
            // a broadband compressor after the lift (the measured references bring loud parts down too: at 0 dBFS up
            // to -9.6 dB), with a pre-emphasis shelf on what it hears and on the signal
            double busRatio = 1.0, busThrDb = -30.0, busKneeDb = 6.0, busAttackMs = 5.0, busReleaseMs = 100.0, busRmsMs = 10.0;
            double emphDb = 0.0, emphHz = 2000.0, detEmphDb = 0.0;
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

        // ---- the reference's knobs, carried over (Gem Dopamine, Plugin Lab 2026-11-07, each setting on a fresh instance,
        // repeat check -300 dB). Measured laws, exact to -146 .. -152 dB:
        //   output = Dry^2 x dry + Wet^2 x 10^(30 (Level - 0.5) / 20) x the effect path;  Model and Vocal Mod switch at 0.5.
        // The effect path's inner settings were fitted by a null test at Compression 0, .25, .4, .75, 1 (Model 1) and
        // interpolated between (log for frequencies and times); checked on the 0.1 grid: vocal residual -28.7 (0) ..
        // -22.6 (0.4) .. -19.5 (0.5) .. -15.4 (0.75) .. -10.7 dB (1.0). Model 2 (-16.2 dB) and Vocal Mod (-16.1 dB) are
        // single fits, moved by the Model-1 change with Compression - approximate until their own fits are done.
        static constexpr int profileSize = 35;
        static Settings fromVector (const double* v)
        {
            Settings s;
            s.character = Character::bands;
            s.liftDb = v[0]; s.depthDb = v[1]; s.knee = v[2]; s.airMult = v[3];
            s.band = { v[4], v[5], v[6], v[7] };
            s.xLowHz = v[8]; s.xMidHz = v[9]; s.xAirHz = v[10]; s.speed = (int) v[11]; s.warmth = v[12];
            s.attackMs = v[13]; s.releaseMs = v[14]; s.outputDb = v[15];
            s.bandTime = { v[16], v[17], v[18], v[19] }; s.bandDepthDb = { v[20], v[21], v[22], v[23] };
            s.softLiftDb = v[24]; s.softDepthDb = v[25];
            s.busRatio = v[26]; s.busThrDb = v[27]; s.busKneeDb = v[28]; s.busAttackMs = v[29]; s.busReleaseMs = v[30]; s.busRmsMs = v[31];
            s.emphDb = v[32]; s.emphHz = v[33]; s.detEmphDb = v[34];
            s.mix = 1.0; s.autoGain = false;
            return s;
        }
        static Settings referenceProfile (int model, bool vocal, double compression)
        {
            static const double c0[] = { 3.915, -15.25, 11.93, 1.234, 1.229, 2.302, 0.3559, 1.028, 35.88, 4808, 1.392e+04, 1, 0, 21.71, 112.7, -0.8309, 0.8336, 1.795, 1.192, 0.5863, 10.28, 1.479, 2.81, 6.098, 1.698, -42.52, 1, -31.35, 5.892, 4.519, 75.74, 7.45, 0.1211, 1887, -0.9467 };
            static const double c25[] = { 5.49, -24.28, 10.52, 1.272, 1.228, 1.409, 0.478, 0.7406, 71.85, 4901, 1.198e+04, 1, 0, 16.79, 113.2, -1.537, 1.388, 0.8846, 0.9847, 1.6, 4.936, 5.728, 6.813, 7.064, 3.029, -39.33, 1, -29.73, 5.41, 7.176, 101.8, 7.75, -0.03182, 2237, -0.249 };
            static const double c40[] = { 7.145, -25.56, 13.48, 1.287, 1.109, 1.223, 0.3401, 0.9787, 104.8, 4234, 1.287e+04, 1, 0, 15.16, 93.59, -1.954, 0.9903, 0.8518, 0.974, 1.181, 0.2272, 1.278, -1.592, 1.066, 1.764, -44.16, 1, -30.54, 5.749, 5.28, 102.1, 9.946, 0.04806, 2071, -0.0851 };
            static const double c75[] = { 12.54, -30.48, 15.82, 0.7159, 0.7284, 1.598, 0.05818, 1.38, 44, 3777, 1.582e+04, 1, 0, 9.117, 101.7, -3.645, 0.2, 0.7898, 1.81, 1.331, 5.504, -7.108, -2.036, 5.706, 0.2374, -59.92, 1.098, -29.55, 3.201, 3.321, 118.8, 5.335, 0.9704, 1727, -0.6013 };
            static const double c100[] = { 17.02, -42.95, 11.29, 0.962, 1.092, 2.775, 0.9465, 0.3426, 30, 1945, 1.446e+04, 1, 0, 11.86, 126.5, -3.818, 1.23, 0.2616, 2.142, 1.715, -2.853, -5.116, -7.075, -2.491, 1.069, -49.5, 1.347, -25.87, 4.885, 0.1, 114.2, 9.472, 5.066, 2873, 2.164 };
            static const double m2[] = { 17.69, -35.45, 15.62, 1.925, 0.01325, 0.4679, 1.7, 1.414, 84.87, 3186, 8273, 1, 0, 14.49, 127, -2.855, 1.798, 1.168, 1.517, 1.688, 0.8561, -1.06, 2.446, 9.047, 1.801, -36.89, 1.287, -33.47, 4.666, 0.1, 137, 3.561, -3.497, 2330, 2.009 };
            static const double vm[] = { 5.241, -27.05, 13.55, 1.565, 1.041, 0, 0.2474, 1.094, 41.97, 4646, 1.49e+04, 1, 0, 4.218, 90.23, -2.995, 1.036, 0.8559, 1.269, 0.5483, 0.1267, 3.771, 5.053, 14.65, 0.753, -58.69, 1, -26.9, 4.619, 7.278, 89.07, 11.8, -0.5662, 1831, -0.5615 };
            const double* an[] = { c0, c25, c40, c75, c100 };
            const double at[] = { 0.0, 0.25, 0.4, 0.75, 1.0 };
            auto isLog = [] (int i) { return i == 8 || i == 9 || i == 10 || i == 13 || i == 14 || i == 29 || i == 30 || i == 31 || i == 33; };
            // model 180 does not use Compression on the reference (renders at 0 and 1 are identical to the bit, 2026-11-08)
            const double c = model == 1 ? 0.4 : std::clamp (compression, 0.0, 1.0);
            int k = 0; while (k < 3 && c > at[k + 1]) ++k;
            const double t = (c - at[k]) / (at[k + 1] - at[k]);
            double v[profileSize];
            for (int i = 0; i < profileSize; ++i)
            {
                const double a = an[k][i], b = an[k + 1][i];
                v[i] = isLog (i) && a > 0 && b > 0 ? std::exp (std::log (a) * (1 - t) + std::log (b) * t) : a * (1 - t) + b * t;
            }
            if (model == 1 || vocal)
            {
                const double* base = model == 1 ? m2 : vm;
                for (int i = 0; i < profileSize; ++i)
                    v[i] = isLog (i) && base[i] > 0 && v[i] > 0 && c40[i] > 0 ? base[i] * v[i] / c40[i] : base[i] + (v[i] - c40[i]);
            }
            v[2] = std::max (0.5, v[2]);
            return fromVector (v);
        }

        void prepare (double sampleRate);
        void set (const Settings& s)
        {
            const bool moved = s.xLowHz != settings.xLowHz || s.xMidHz != settings.xMidHz || s.xAirHz != settings.xAirHz
                            || s.emphDb != settings.emphDb || s.emphHz != settings.emphHz || s.detEmphDb != settings.detEmphDb;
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
        Biquad emph, detEmph;
        double busMs = 0, busGr = 0;
        std::array<double, 4> env {}, gain {};
        // sliding: the side path's shelves, recomputed every 32 samples
        Biquad slideHi1, slideHi2, slideLo1, slideLo2;
        double hiCorner = 2000.0, loCorner = 400.0, hiEnv = 0, loEnv = 0, hiGain = 0, loGain = 0;
        int sinceSlide = 0;
        TanhResidualAdaa sat[2];                 // (2026-11-14, review AE7) warmth saturation, band-limited
        double inPow = 0, outPow = 0, agDb = 0, meterIn = 0, meterOut = 0;
    };
}
