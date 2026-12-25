#pragma once
// Max Voice COLOR (ours, design/324_mod_color.png): harmonic saturation that leaves the clean voice untouched.
//   The voice is pre-emphasised (tone tilt around 1 kHz, a focus bell), shaped by a biased tanh (the bias gives the even
//   harmonics; band-limited by first-order anti-derivative anti-aliasing, Adaa.h) and only the NON-LINEAR part (what the
//   curve adds over its own small-signal gain) is de-emphasised, DC-blocked and mixed back in. So the linear path is the
//   input itself: Mix 0 or Drive 0 is exactly the input, and any Mix has no comb filtering and no latency.
//   Modes set the even/odd balance, the focus and the warmth the knobs start from: Tube (even-rich), Tape (odd, softer
//   top, low bump), Console (balanced, tighter).
//   Calibration (Drive 20 = the Intensity default, Console / even-odd 0, -12 dBFS 100 Hz sine): H2 about -35 dB,
//   H3 about -55 dB under the fundamental - where the reference's measured harmonics sit at vocal level (Lab run 4:
//   H2 -35, H3 -56 at -12 dBFS). Measured in tests/test_voicecolor.cpp.
// Standard C++, no allocation in process().
#include "maxdsp/Adaa.h"
#include <array>
#include <cmath>

namespace maxdsp
{
    class VoiceColor
    {
    public:
        enum class Mode { tube = 0, tape = 1, console = 2 };
        void prepare (double sampleRate) { sr = sampleRate; design(); reset(); }
        void reset();
        void setMode (Mode m) { mode = m; design(); }
        Mode getMode() const { return mode; }
        void setDrive (double pct)    { drive = pct; design(); }     // 0..100
        void setMix (double pct)      { mix = pct; }                 // 0..100
        void setEvenOdd (double v)    { evenOdd = v; design(); }     // -100 (odd only) .. +100 (even rich); NaN: the mode's
        void setTone (double v)       { tone = v; design(); }        // -100 (dark harmonics) .. +100 (bright)
        void setFocus (double hz)     { focusHz = hz; design(); }    // where the drive bites most (Hz); NaN: the mode's
        void setWarmth (double db)    { warmthDb = db; design(); }   // low shelf after (dB); NaN: the mode's
        void setOutput (double db)    { outDb = db; }
        void process (float* const* ch, int numChannels, int numSamples);

        // the static curve the shaper applies at this drive / balance (input -> output, normalised), for the display
        double transfer (double x) const;
        // the harmonics 1..10 (dB re the fundamental, H1 = 0) of a 100 Hz sine at levelDb through a copy of this stage
        // (full wet), for the display and the tests
        std::array<double, 10> harmonics (double levelDb = -12.0) const;
        double modeEvenOdd() const { return mode == Mode::tube ? 35.0 : mode == Mode::tape ? -55.0 : 0.0; }
        double modeFocusHz() const { return mode == Mode::tube ? 900.0 : mode == Mode::tape ? 400.0 : 2000.0; }
        double modeWarmthDb() const { return mode == Mode::tube ? 0.8 : mode == Mode::tape ? 1.5 : 0.0; }
        double evenOddNow() const { return std::isnan (evenOdd) ? modeEvenOdd() : evenOdd; }
        double focusNow() const   { return std::isnan (focusHz) ? modeFocusHz() : focusHz; }
        double warmthNow() const  { return std::isnan (warmthDb) ? modeWarmthDb() : warmthDb; }
        double driveNow() const   { return drive; }
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
                    void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; } };
        void design();
        static void bell (Bq& b, double sr, double hz, double db, double q);
        static void shelf (Bq& b, double sr, double hz, double db, bool high);
        static Bq inverse (const Bq& b);
        double sr = 48000.0, drive = 20.0, mix = 100.0, evenOdd = std::nan (""), tone = 0.0, focusHz = std::nan (""),
               warmthDb = std::nan (""), outDb = 0.0;
        Mode mode = Mode::console;
        double g = 0.64, t = 0.22, gb = 0.22, norm = 1.0, wet = 1.0;     // drive gain, tanh(g b), g b, 1 / (g (1 - t^2)), drive fade-in
        Bq preTilt, postTilt, preFocus, postFocus, dc, warm, tapeTop;
        std::array<TanhResidualAdaa, 2> adaa {}; bool fresh = true;
    };
}
