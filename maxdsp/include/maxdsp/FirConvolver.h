#pragma once
// A uniformly partitioned FFT convolution for the rack's measured FIRs (299): the same method as Max Tape's (our own
// radix-2 FFT, partitions of `block` samples), as a small reusable piece. Latency = block samples; one or two channels.
// No allocation in process(). Standard C++ only.
#include <complex>
#include <vector>

namespace maxdsp
{
    class FirConvolver
    {
    public:
        // kernel at the host rate (resample it before if the FIR was measured at another rate: resample48k())
        void prepare (const std::vector<float>& kernel, int block = 128);
        void reset();
        // one sample in, one sample out, `block` samples later
        float process (float x, int ch);
        int latency() const { return B; }
        // the FIR measured at 48 kHz, at another rate (windowed-sinc, band-limited when going down)
        static std::vector<float> resample48k (const std::vector<float>& h48, double sampleRate, int peakIndex);

        struct Fft
        {
            int n = 0; std::vector<int> rev; std::vector<std::complex<float>> tw;
            void init (int size); void run (std::complex<float>* a, bool inverse) const;
        };

    private:
        Fft fft; int B = 128, N = 256, P = 0, bins = 129;
        std::vector<std::complex<float>> K;                  // P * bins
        struct Chan { std::vector<std::complex<float>> fdl, buf; std::vector<float> in, last, out; int head = 0, pos = 0; };
        Chan c[2];
        void runBlock (Chan& ch);
    };
}
