#pragma once
// Max Tape: a tape machine fitted to Plugin Lab measurements of a reference tape plug-in (every switch combination -
// 2 tapes x 2 speeds x 2 machines x 3 biases - each at three input settings; tools/tapefit/tapefit2.py).
// Standard C++ only (pocketfft, BSD-3, for the convolution).
// Signal per channel:  input gain -> pre-emphasis shelf P -> static soft curve g -> de-emphasis 1/P -> small-signal
// response h (FIR, 32 taps before its peak, partitioned FFT convolution) -> wow / flutter (a randomly moving
// fractional delay, measured as delay noise in three bands) -> output gain -> dry / wet mix (dry delayed to match).
// Switching TAPE / SPEED / MACHINE / BIAS: a second chain is primed with the last input and crossfaded in (no click).
#include <array>
#include <atomic>
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace maxdsp
{
    class Tape
    {
    public:
        enum TapeType { modern = 0, vintage = 1 };        // the fit's FG9 / FG456 measurements
        enum Speed { ips15 = 0, ips30 = 1 };
        enum Machine { halfInch2T = 0, twoInch16T = 1 };   // the fit's A80 / A827 measurements
        enum Bias { low = 0, normal = 1, high = 2 };
        enum Hiss { hissAuto = 0, hissOn = 1, hissOff = 2 };

        struct Knobs
        {
            int tape = modern, speed = ips30, machine = halfInch2T, bias = normal;
            double inputDb = 0.0;        // -18 .. +18, a plain pre-gain (measured: +5.40 -> +5.39 dB at low level)
            double outputDb = 0.0;       // -18 .. +18, a clean post-gain
            double wow = 1.0;            // 0 .. 2; 1 = the measured wow / flutter
            double mix = 1.0;            // 0 .. 1
            int hiss = hissAuto;         // AUTO = as measured (the reference's output is silent without input); ON = our own hiss
        };

        struct Combo                      // one switch combination's fitted constants (TapeData.inc)
        {
            float a2, a3, a5, T, n, asym; // the curve
            float fc, boostDb;            // the emphasis shelf
            float firScale;               // fir[i] = q[i] * firScale
            const int16_t* fir;           // firLength taps at 48 kHz, the peak at preTaps
        };
        static constexpr int firLength = 4096, preTaps = 32, numCombos = 24;
        static int comboIndex (int tape, int speed, int machine, int bias) { return ((tape * 2 + speed) * 2 + machine) * 3 + bias; }
        static const Combo& combo (int index);
        // the curve and the harmonics it makes for a sine of amplitude `amp` at 1 kHz (for the H2 / H3 bars)
        static double curve (const Combo& c, double u);
        static void harmonicsAt (const Combo& c, double amp, double& gainDb, double& h2Db, double& h3Db);

        Tape();
        ~Tape();
        void prepare (double sampleRate, int maxBlockSize);
        void setKnobs (const Knobs& k);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        int latencySamples() const { return latency; }
        static int latencyFor (double sampleRate)
        {
            const double r = sampleRate / 48000.0;
            return (r > 1.5 ? 256 : 128) + (int) (preTaps * r + 0.5) + (int) (6 * r + 0.999999);
        }

        // for the display (written by the audio thread)
        std::atomic<float> inPeakDb { -100.0f }, outPeakDb { -100.0f }, inRmsDb { -100.0f }, outRmsDb { -100.0f }, satDb { 0.0f };

    private:
        struct Engine; struct FftImpl;
        std::unique_ptr<FftImpl> fft;
        std::vector<float> scratchX, scratchY;
        Knobs knobs;
        double sr = 48000.0;
        int maxBlock = 512, block = 128, fftSize = 256, numParts = 32, firLen = firLength, pre = preTaps, latency = 0;
        std::vector<std::vector<std::complex<float>>> kernels;     // per combo: numParts * (fftSize / 2 + 1)
        std::vector<std::vector<float>> resampled;                 // per combo: the FIR at this sample rate
        std::unique_ptr<Engine> eng[2];
        int active = 0, fadeLeft = 0, fadeLen = 1024;
        // input history (after the input gain) to prime a new chain when a switch changes
        std::vector<float> hist[2]; int histPos = 0;
        // block buffering
        std::vector<float> inBuf[2], outBuf[2]; int bufPos = 0;
        // wow
        std::vector<float> wowLine[2]; int wowPos = 0, wowBase = 6;
        struct Bp { double b0 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0, norm = 1; double run (double x); };
        std::array<Bp, 3> wowBands; std::array<double, 3> wowRmsUs {}; uint32_t rng = 0x1234567u; int wowCtl = 0; double wowCur = 0, wowStep = 0;
        // dry path
        std::vector<float> dryLine[2]; int dryPos = 0;
        // hiss (ours)
        double hissState[2][3] {}; double gIn = 1, gOut = 1, gMix = 1;
        double gInS = 1, gOutS = 1, gMixS = 1;
        int curCombo = 0;
        double noise();
        void buildKernels();
        void startCombo (int index);
        void processBlock (int numChannels);
    };
}
