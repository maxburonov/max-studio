#pragma once
// Max Virtual Mix Rack (299): the linear building blocks the fitted EQ modules are made of (tools/vmrfit):
//   Sos            one 2nd-order section  y = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2)
//   SosChain       sections in series (bandfit.py's bands, split into 2nd-order sections when fitted as order 4)
//   ParallelBank   g0 + sum of sections (parfit.py's base responses)
// The fits are made at 48 kHz. At another sample rate each section is taken back to its analog prototype (the
// inverse of the bilinear transform at 48 kHz) and transformed again at the new rate, so the response stays the
// same below about 16 kHz (the bilinear warp near Nyquist differs a little). Standard C++ only.
#include <array>
#include <cmath>
#include <vector>

namespace maxdsp
{
    struct Sos
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        // the same analog section, bilinear-transformed at fsTo instead of fsFrom
        Sos atRate (double fsFrom, double fsTo) const;
        // (306) the same section moved in frequency and Q: analog s -> s / freqScale, the s^1 terms / qScale (a bell's
        // or shelf's centre moves by freqScale, its Q is multiplied by qScale), then bilinear at fsTo
        Sos warped (double fsFrom, double fsTo, double freqScale, double qScale) const;
        // complex response at hz (for the tests and the displays)
        void response (double hz, double fs, double& re, double& im) const;
    };

    class SosChain
    {
    public:
        void set (const std::vector<Sos>& sections48k, double gain, double sampleRate);
        // (306) the measured sections moved in frequency / Q (no allocation: the audio thread may call it)
        void reshape (double freqScale, double qScale);
        void reset();
        float process (float x, int ch);
        double magnitudeDb (double hz) const;
        void response (double hz, double& re, double& im) const;
    private:
        std::vector<Sos> s, orig; double g = 1.0, fs = 48000.0;
        std::vector<std::array<double, 4>> z;   // per section: z1, z2 for 2 channels
    };

    class ParallelBank
    {
    public:
        void set (double g0, const std::vector<Sos>& sections48k, double sampleRate);
        void reset();
        float process (float x, int ch);
        double magnitudeDb (double hz) const;
    private:
        std::vector<Sos> s; double g0 = 1.0, fs = 48000.0;
        std::vector<std::array<double, 4>> z;
    };
}
