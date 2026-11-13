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

namespace maxdsp
{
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
        void setDynamics (const CompModel::Params& p) { custom = p; useCustom = true; setIntensity (intensity); }
        void process (float* const* ch, int numChannels, int numSamples);
        int latency() const;
        std::atomic<float> grDb { 0.0f };

    private:
        FirConvolver fir, dry;           // dry: a pure delay of the same latency (tone off)
        CompModel::Params custom; bool useCustom = false;
        CompModel comp;
        double sr = 48000.0, inDb = 0.0, outDb = 0.0, intensity = 50.0;
        bool toneOn = true, dynOn = true;
        int firPeak = 0;
    };
}
