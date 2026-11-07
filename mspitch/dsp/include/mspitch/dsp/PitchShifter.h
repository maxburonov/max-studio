#pragma once
// The resynthesis engines (stage 2). Two ways are built behind one interface and chosen by a blind A/B listening
// test: A = WORLD-type analysis / synthesis, B = PSOLA with the spectral envelope kept. No neural resynthesis.
#include "mspitch/core/Signal.h"
#include <string>
#include <vector>

namespace mspitch
{
    struct PitchEdit
    {
        double hopSeconds = 0.005;          // frame k is at k * hopSeconds
        std::vector<double> sourceHz;       // per hop: the analysed F0 (0 = unvoiced)
        std::vector<double> shiftCents;     // per hop: how far to move the pitch (0 = untouched)
        std::vector<double> formantCents;   // per hop: formant shift (0 = keep the voice's own)
        std::vector<double> gainDb;         // per hop: level change
        std::vector<bool> protect;          // per hop: consonants / sibilants - left as they are

        bool isIdentity() const;
    };

    class PitchShifter
    {
    public:
        virtual ~PitchShifter() = default;
        virtual std::string name() const = 0;
        virtual Signal render (const Signal& input, const PitchEdit& edit) = 0;
        // several channels moved together: the timing (pitch marks) comes from `guide` (e.g. the mono mix), so the
        // channels stay in phase with each other
        virtual std::vector<Signal> renderChannels (const Signal& guide, const std::vector<Signal>& channels, const PitchEdit& edit)
        {
            (void) guide;
            std::vector<Signal> out;
            for (auto& c : channels) out.push_back (render (c, edit));
            return out;
        }
    };

    // passes the audio through untouched
    class BypassShifter : public PitchShifter
    {
    public:
        std::string name() const override { return "bypass"; }
        Signal render (const Signal& input, const PitchEdit&) override { return input; }
    };

    // Path B: TD-PSOLA (time-domain pitch-synchronous overlap-add; Moulines & Charpentier 1990, a published method).
    // The voice is cut into grains two periods long, centred on its glottal pulses ("pitch marks"); each grain carries
    // the vocal tract's response, i.e. the spectral envelope, so placing the same grains closer together (higher) or
    // further apart (lower) moves the pitch and keeps the formants. A formant shift resamples the grains themselves.
    // Unvoiced and protected parts pass through unchanged (the grains then sum back to the input exactly).
    class PsolaShifter : public PitchShifter
    {
    public:
        struct Params
        {
            double lowpassHz = 1200.0;      // the pulses are searched on a smoothed copy of the signal
            double searchShare = 0.3;       // +- this share of a period around the predicted next pulse
            double unvoicedStepSeconds = 0.005;
            double minHz = 50.0, maxHz = 1600.0;
            double lowerWiden = 1.0;        // a lower pitch spaces the grains apart: grains up to this x longer (measured: 1 is best)
            double lowerShrinkPower = 0.5;  // ... and shorter, x ratio^this: a long grain carries the old period along (measured)
        };
        PsolaShifter() = default;
        explicit PsolaShifter (Params p) : params (p) {}

        std::string name() const override { return "B: PSOLA"; }
        Signal render (const Signal& input, const PitchEdit& edit) override;
        std::vector<Signal> renderChannels (const Signal& guide, const std::vector<Signal>& channels, const PitchEdit& edit) override;

        // the analysis pitch marks (sample positions) for a signal: one per period where voiced, every
        // unvoicedStepSeconds where not; first at 0, last at the final sample
        std::vector<double> pitchMarks (const Signal& guide, const PitchEdit& edit) const;

    private:
        Params params;
        Signal renderWithMarks (const Signal& input, const std::vector<double>& marks, const std::vector<bool>& voicedMark, const PitchEdit& edit) const;
    };
}
