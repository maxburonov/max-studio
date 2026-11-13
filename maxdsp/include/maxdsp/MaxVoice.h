#pragma once
// Max Voice (324): our vocal chain plug-in. Its blocks are built on the Max Virtual Mix Rack engines (user 2026-11-13)
// and fitted to Plugin Lab measurements of the reference vocal chain (docs/maxvoice/lab2.md). First stage (this file):
//   input trim -> tone (measured FIR: steep low cut, 7-10 kHz dip, air lift; FirConvolver) -> dynamics (CompModel fitted
//   by a null test to the reference's level steps and attack / release) -> output trim.
// Intensity follows the reference's measured macro table (Intensity 0 / 25 / 50 / 100 / 150 %); in this stage it moves
// the dynamics amount (the reference's "Compress Amount") as a blend of reduction. Later stages: learnt Match EQ, Tame,
// Color, Air & Width, Space, Tune.
// Latency = FIR peak + convolver block. Standard C++ only; process() does not allocate.
#include "maxdsp/CompModel.h"
#include "maxdsp/FirConvolver.h"
#include <atomic>
#include <complex>
#include <vector>

namespace maxdsp
{
    // Match EQ (324): listens to the voice (learn), compares its long-term spectrum with the measured target the reference
    // aims at, and sets three bands (low shelf, bell, high shelf) towards it; Match Amount scales the gains.
    // Band rule (ours, fitted on the reference's renders of 5 vocals): gain = scale * mean (target - voice) over +-1/2 octave
    // around the band; bell at the strongest excess of the voice over the target in 250 .. 1600 Hz; shelves at 300 Hz
    // and 9.4 kHz (where the reference's learnt shelves sit). Learning may run on the audio thread (no allocation).
    class VoiceMatchEq
    {
    public:
        struct Band { double hz = 0, db = 0, q = 0.707; };
        void prepare (double sampleRate);
        void reset();
        // what is being learnt: the voice to treat, or a reference vocal (an isolated / acapella vocal of a finished
        // song: the target becomes its spectrum instead of the measured one)
        enum class Learn { voice, reference };
        void learnStart (Learn what = Learn::voice, double sourceRate = 0);   // sourceRate: of what is fed (0: the prepared rate)
        void learnFeed (const float* mono, int n);
        bool learnStop();                       // false: too little voice heard (nothing changes)
        void clearReference();                  // back to the measured target
        void setAmount (double pct);            // Match Amount 0..100
        void process (float* const* ch, int nc, int n);
        Band band (int i) const { return bands[i]; }   // learnt (at 100 %), for the display
        bool learnt() const { return hasLearnt; }
        bool hasReference() const { return hasRef; }
        // the spectra on the target grid (dB re 1 kHz, kGridN points kGridLo .. kGridHi), kept with the project
        static constexpr int kGridN = 120; static constexpr double kGridLo = 60.0, kGridHi = 16000.0;
        static double gridHz (int i);
        const std::vector<float>& voiceDb() const { return ltasDb; }
        const std::vector<float>& referenceDb() const { return refDb; }
        std::vector<float> targetDb() const;   // the measured target, or the reference's spectrum
        void setVoiceSpectrum (const std::vector<float>& db);       // restore (message thread)
        void setReferenceSpectrum (const std::vector<float>& db);
        // the 100 % curve in dB at hz (display)
        double curveDb (double hz) const;
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design(); void computeBands(); std::vector<float> spectrumNow() const;
        double sr = 48000.0, amount = 70.0, learnRate = 48000.0;
        Band bands[3]; bool hasLearnt = false, hasRef = false; Learn mode = Learn::voice;
        Bq live[3], pending[3]; std::atomic<bool> fresh { false };
        // learning
        static constexpr int N = 4096;
        std::vector<float> fifo, win; std::vector<std::complex<double>> buf; std::vector<double> pow; int fill = 0, frames = 0;
        std::vector<float> ltasDb, refDb;
    };

    class MaxVoice
    {
    public:
        // the reference's Intensity macro, measured (Lab run 2): knob values the macro sets at 0, 25, 50, 100, 150 %
        struct Macro { double compress, drive, air, width, delay, reverb, match; };
        static Macro macroAt (double intensityPct);

        // the dynamics stage fitted to the reference's default (Lab run 1: levels.wav + attrel.wav, tools/maxvoice)
        static CompModel::Params fittedDynamics();

        void prepare (double sampleRate, int maxBlock);
        void reset();
        void setIntensity (double pct);            // 0..150
        void setInputDb (double db)  { inDb = db; }
        void setOutputDb (double db) { outDb = db; }
        void setToneOn (bool on)     { toneOn = on; }
        void setDynamicsOn (bool on) { dynOn = on; }
        // the fit tools: dynamics with other parameters (the Intensity scaling is applied on top)
        // Match EQ: learn while the voice plays (Listen), then the bands follow the target; Match Amount 0..100
        void learnStart (VoiceMatchEq::Learn what = VoiceMatchEq::Learn::voice) { match.learnStart (what); learning = true; }
        bool learnStop()  { learning = false; return match.learnStop(); }   // single-threaded use (tools / tests)
        // in a host: stop feeding first, then (once the audio thread has left process()) finish on the message thread
        void stopFeeding() { learning = false; }
        bool finishLearning() { return match.learnStop(); }
        void setMatchAmount (double pct) { matchUser = pct; match.setAmount (pct); }
        VoiceMatchEq& matchEq() { return match; }
        bool isLearning() const { return learning; }
        void setDynamics (const CompModel::Params& p) { custom = p; useCustom = true; setIntensity (intensity); }
        void process (float* const* ch, int numChannels, int numSamples);
        int latency() const;
        std::atomic<float> grDb { 0.0f };

    private:
        FirConvolver fir, dry;           // dry: a pure delay of the same latency (tone off)
        CompModel::Params custom; bool useCustom = false;
        CompModel comp;
        VoiceMatchEq match; std::atomic<bool> learning { false }; double matchUser = -1;   // -1: Match Amount follows Intensity
        std::vector<float> mono;
        double sr = 48000.0, inDb = 0.0, outDb = 0.0, intensity = 50.0;
        bool toneOn = true, dynOn = true;
        int firPeak = 0;
    };
}
