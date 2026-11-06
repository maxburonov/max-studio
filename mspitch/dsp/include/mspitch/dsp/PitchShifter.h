#pragma once
// The resynthesis engines (stage 2). Two ways are built behind one interface and chosen by a blind A/B listening
// test: A = WORLD-type analysis / synthesis, B = PSOLA / phase vocoder with the spectral envelope kept.
// No neural resynthesis.
#include "mspitch/core/Signal.h"
#include <string>
#include <vector>

namespace mspitch
{
    struct PitchEdit
    {
        double hopSeconds = 0.005;
        std::vector<double> shiftCents;     // per hop: how far to move the pitch (0 = untouched)
        std::vector<double> formantCents;   // per hop: formant shift (0 = keep the voice's own)
        std::vector<bool> protect;          // per hop: consonants / sibilants - left as they are
    };

    class PitchShifter
    {
    public:
        virtual ~PitchShifter() = default;
        virtual std::string name() const = 0;
        virtual Signal render (const Signal& input, const PitchEdit& edit) = 0;
    };

    // stage 1: passes the audio through untouched (the interface is in place for paths A and B)
    class BypassShifter : public PitchShifter
    {
    public:
        std::string name() const override { return "bypass"; }
        Signal render (const Signal& input, const PitchEdit&) override { return input; }
    };
}
