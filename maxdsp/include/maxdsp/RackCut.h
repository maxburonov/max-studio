#pragma once
// Max Virtual Mix Rack (306, Lab 1.6): AirEQ's HiCut / LoCut - every combination of frequency, Q and slope.
// Measured (maxdsp/tools/vmrfit/cutfit.py): an analog Butterworth of order slope / 6 at fc (magnitude exact to 0.0 dB),
// the Q only raising / lowering a bump near fc (a peaking section at k * fc, fitted per measured Q, between them by log Q).
// Made of matched sections (magnitude like the analog filter up to Nyquist; M. Vicanek's matched second-order filters and
// a one-pole matched at DC, fc and Nyquist) - the same math as vmrfit/matched.py.
#include <array>
#include <string>
#include <vector>

namespace maxdsp
{
    struct RackCutData { const char* module; const char* prefix; bool highPass; double fcDefault; double fcScale; int nq; double q[12]; double pk[12][3]; };
    namespace rackcut { const RackCutData* find (const std::string& module); }

    class RackCut
    {
    public:
        void prepare (const RackCutData& d, double sampleRate);
        // a control of this cut: "<prefix>_On / _Frequency (Hz) / _Q / _Slope (6 .. 36)"; true when it was one
        bool setKnob (const std::string& control, double value);
        bool setChoice (const std::string& control, const std::string& choice);
        void reset();
        float process (float x, int ch);
        // the sections' magnitude in dB at hz (the tests)
        double responseDb (double hz) const;
    private:
        struct Sec { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; double z1[2] {}, z2[2] {}; };
        const RackCutData* data = nullptr; double sr = 48000.0;
        bool on = false; double fc = 1000.0, q = 0.71; int order = 1;      // the targets
        double fcNow = 1000.0, qNow = 0.71; bool onNow = false; int orderNow = 1;
        // (306, independent test: clicks on knob moves) frequency / Q glide (30 ms, the sections rebuilt every 32 samples
        // with their states kept); a slope or on / off change crossfades from the old sections to the new ones (20 ms)
        std::vector<Sec> secs, old; int fadeLeft = 0, fadeLen = 960, tick = 0; double fadeT = 1.0;
        std::vector<Sec> build (double f, double qq, int n) const;
        static double run (std::vector<Sec>& v, double x, int ch);
        void rebuild();
    };
}
