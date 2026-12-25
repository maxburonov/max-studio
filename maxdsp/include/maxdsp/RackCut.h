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
        // (2026-12-26, plugins-25) what the controls ask for, as plain numbers: read on one side, taken on the audio side
        struct Targets { bool on = false; double fc = 1000.0, q = 0.71; int order = 1; };
        Targets targets() const { return { on, fc, q, order }; }
        void take (const Targets& t) { on = t.on; fc = t.fc; q = t.q; order = t.order; }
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
        // (a fixed list: the glide makes the sections again every 32 samples on the audio thread, no memory asked for there)
        struct Secs
        {
            std::array<Sec, 24> s; size_t n = 0;
            void push_back (const Sec& x) { if (n < s.size()) s[n++] = x; }
            size_t size() const { return n; } bool empty() const { return n == 0; } void clear() { n = 0; }
            Sec& operator[] (size_t i) { return s[i]; }
            Sec* begin() { return s.data(); } Sec* end() { return s.data() + n; }
            const Sec* begin() const { return s.data(); } const Sec* end() const { return s.data() + n; }
        };
        Secs secs, old; int fadeLeft = 0, fadeLen = 960, tick = 0; double fadeT = 1.0;
        Secs build (double f, double qq, int n) const;
        static double run (Secs& v, double x, int ch);
        void rebuild();
    };
}
