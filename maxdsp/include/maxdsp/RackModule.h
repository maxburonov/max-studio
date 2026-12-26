#pragma once
// Max Virtual Mix Rack (299): one module of the rack, any of the fitted ones, behind one interface:
//   prepare (sampleRate) -> setKnob ("Attack", 3.25) / setChoice ("Console", "Brit_4k_G") -> process (stereo block)
// Engines (all fitted per measured setting, see docs/vmr_modules.md):
//   EQ      base (parallel sections) + one RackEqBand per measured gain control           FG-S, FG-N, FG-A, CS-EQ,
//                                                                                          AirEQ Air / Earth, CS-Lift, Revival
//   curve   static curve + measured FIR per setting (RackCurveChain); the control moved farthest from its default picks
//           the setting, numeric controls blend the two measured settings around the value  Hollywood, London, New York,
//                                                                                          VCC Channel / MixBuss, Revival Thickness
//   dyn     CompModel / GateModel with rackdyn::params                                     the compressors and gates
//   trim    exact gain and polarity                                                        Trimmer
// Output / Make-Up / Trim / Mix controls of the EQ and curve modules are applied exactly (a gain, a dry / wet blend).
// A setting change in a curve module primes the new chain with the last input (no click) and crossfades over 25 ms.
// (2026-12-26, plugins-6) several controls of a curve module moved together: the measured difference of each from its
// default is multiplied in (curve and FIR), one combined chain. Sound 0 = the module of a project saved before that date
// (only the control moved farthest is heard; at 44.1 / 96 kHz the FIRs cut as they were).
// (2026-12-26, dsp-21) sound 2: the compressors' Mix is a dry / wet blend (sounds 0 and 1: one more set of fitted parameters).
// (2026-12-26, c8-1) sound 3: a compressor / gate as opened is its measured default (rackdyn::moved); before it was not.
// (2026-12-26, plugins-25) setKnob / setChoice (one thread) work everything out and leave plain numbers for the audio
// thread, which takes them at the start of process() without waiting or allocating.
// Standard C++ only; process() does not allocate.
#include "maxdsp/RackCurve.h"
#include "maxdsp/RackCut.h"
#include "maxdsp/RackVariant.h"
#include "maxdsp/RackDyn.h"
#include "maxdsp/RackEq.h"
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace maxdsp
{
    class RackModule
    {
    public:
        enum class Engine { eq, curve, dyn, trim, none };
        static std::vector<std::string> names();          // the modules this build has fits for
        static Engine engineOf (const std::string& name);
        // the controls a module shows (with a sound in this build): knob (range, default) or switch (words, default)
        struct Control { std::string name; bool isSwitch = false; double lo = 0, hi = 1, def = 0; std::vector<std::string> words; std::string defWord; };
        static std::vector<Control> controlsOf (const std::string& name);

        bool create (const std::string& name, double sampleRate, int sound = 3);   // false: unknown module; sound 0: @see above
        const std::string& name() const { return modName; }
        Engine engine() const { return eng; }
        void setKnob (const std::string& control, double value);    // Lab control name with spaces or underscores
        void setChoice (const std::string& control, const std::string& choice);
        void hold (bool on) { held = on; if (! on) publish(); }     // many controls at once: worked out once, at the end
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        int latency() const;
        // the dynamics modules' gain reduction now (dB, >= 0; 0 for the others) - for the window's meter
        float grDb() const { return eng == Engine::dyn ? (dData != nullptr && dData->isGate ? gate.grDb.load() : comp.grDb.load()) : 0.0f; }

    private:
        // what the audio side needs of the controls: plain numbers, copied over
        struct Settings
        {
            double outGain = 1, mix = 1, polarity = 1, drive = 1, w = 0; int a = -1, b = -1;
            CompModel::Params comp; GateModel::Params gate;
            struct Band { double value = 0, freq = 1, q = 1; bool on = true; };
            std::array<Band, 32> band {};
            RackCut::Targets cut;
            std::array<RackVariants::Biq, RackVariants::maxSections> var {}; int numVar = 0;
            struct Part { double drive = 1, w = 0; int a = -1, b = -1; };
            std::array<Part, 4> part {};
        };
        Settings want, posted, taken; bool stale = false, held = false, isPosted = false;
        std::atomic_flag mailbox = ATOMIC_FLAG_INIT;      // around `posted`: a copy long; the audio side only tries
        void knob (const std::string& c, double value); void choice (const std::string& c, const std::string& word);
        void publish(); void take(); void apply (const Settings& s);
        RackVariants variantsWanted; std::unique_ptr<RackCut> cutWanted;     // the controls' side of the two
        std::array<Settings::Band, 32> bandNow {}; bool first = true;        // what each band has now
        int sound = 3, firLate = 0;                                           // firLate: the FIRs' own delay (samples)

        std::string modName; Engine eng = Engine::none; double sr = 48000.0;
        std::map<std::string, double> knobs; std::map<std::string, std::string> choices;
        double outGain = 1.0, mix = 1.0, outGainS = 1.0, mixS = 1.0;
        // eq
        const RackEqModuleData* eqData = nullptr; ParallelBank base; bool hasBase = false;
        std::vector<std::pair<std::string, std::unique_ptr<RackEqBand>>> bands;
        std::map<std::string, std::pair<double, double>> bandShape;   // (306) band -> its frequency / Q scale
        std::vector<std::unique_ptr<RackModule>> subs;   // curve-engine parts after the EQ: Revival Thickness, measured HP / LP positions
        std::string defaultsOf;                          // a part reads its defaults from its module
        std::unique_ptr<RackCut> cut;                    // (306) AirEQ's HiCut / LoCut
        RackVariants variants;                           // (306) circuits / modes / tones over the default position
        std::vector<std::string> sectionsOff;            // (306) "<section>_On" = Off: that section's bands pass flat

        void updateBandOn();
        bool controls (const std::string& c) const;     // a part answers for this control
        // curve
        const RackCurveModule* cData = nullptr;
        struct Chain { int setting = -1; RackCurveChain c; };
        std::vector<Chain> chains;                       // one per measured setting, prepared once
        // chains made for several moved controls: number chains.size() + i. 0 free (the controls' side may fill it),
        // 1 filled, 2 with the audio side, which gives it back when it is heard no more
        struct Extra { RackCurveChain c; std::atomic<int> state { 0 }; };
        std::array<Extra, 6> extra;
        RackCurveChain& chainAt (int i) { return i < (int) chains.size() ? chains[(size_t) i].c : extra[(size_t) i - chains.size()].c; }
        void setExtra (int i, int state) { if (i >= (int) chains.size() && ! chains.empty()) extra[(size_t) i - chains.size()].state.store (state, std::memory_order_release); }
        void freeExtras();
        struct Pair { int a = -1, b = -1; double w = 0; };
        using Steps = std::map<std::string, std::vector<std::pair<std::string, int>>>;
        Pair pairOf (Steps& per, const std::string& c, bool atDefault);
        int combine (Steps& per, const std::string& base, const std::vector<std::string>& others);
        std::map<int, std::vector<float>> tables; std::map<int, std::vector<std::complex<float>>> spectra; FirConvolver::Fft fft; int kernelLen = 0;
        const std::vector<float>& tableOf (int setting); const std::vector<std::complex<float>>& spectrumOf (int setting);
        double wS = -1;                                  // (2026-12-26, app6-7; sound 4) the weight as it is heard: it glides (20 ms), it stepped per block. < 0: at the target
        int curA = -1, curB = -1; double curW = 0;       // the blend in use
        double drive = 1.0;                              // (306) the mic modules' Intensity on a changed mic
        int oldA = -1, oldB = -1; double oldW = 0; int fadeLeft = 0, fadeLen = 1200;
        std::vector<float> hist[2]; int histPos = 0; std::vector<float> dryLine[2]; int dryPos = 0;
        void pickCurve();
        int wantA = -1, wantB = -1; double wantW = 0;    // the blend asked for
        int nextA = -1, nextB = -1; double nextW = 0; int behind = 0; bool justTaken = false;   // the pair being made ready
        void followWanted();
        // dyn
        const RackDynModule* dData = nullptr; CompModel comp; GateModel gate;
        void updateDyn();
        static std::string key (std::string s);
    };
}
