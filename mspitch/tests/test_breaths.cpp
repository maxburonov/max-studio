#include <catch_amalgamated.hpp>
#include "mspitch/analysis/Breaths.h"
#include "mspitch/edit/NoteEdits.h"
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/core/Synth.h"
#include <cmath>
using Catch::Approx;

// (the mechanics only, on the synthetic phrases' breath noise; the model itself is trained on the user's vocals)
TEST_CASE ("breaths: candidates between phrases, lowered softly, never removed", "[breath]")
{
    auto s = mspitch::TestScores::withSibilants (2);
    s.breathDb = -200;                         // the rests: only the -70 dB noise floor ...
    for (size_t i = 0; i + 1 < s.notes.size(); ++i)   // ... and a breath-like noise (200 Hz - 3.5 kHz) before each phrase
    {
        const double gapStart = s.notes[i].start + s.notes[i].duration, gap = s.notes[i + 1].start - gapStart;
        if (gap < 0.3) continue;
        mspitch::SynthSibilant b; b.start = gapStart + 0.08; b.duration = std::min (0.35, gap - 0.25); b.lowHz = 200; b.highHz = 3500; b.gainDb = -36; b.label = "breath";
        s.sibilants.push_back (b);
    }
    auto sig = mspitch::synthesize (s);
    auto t = mspitch::PYin().analyse (sig);
    auto sib = mspitch::detectSibilants (sig, t);
    auto br = mspitch::detectBreaths (sig, t, sib);
    UNSCOPED_INFO ("breaths found: " << br.size());
    REQUIRE (br.size() >= 3);
    for (auto& b : br)
    {
        CHECK (b.end - b.start >= 0.079);
        // not inside a note, not on a sibilant
        for (int f = b.firstFrame; f <= b.lastFrame; ++f) { CHECK_FALSE (t.frames[(size_t) f].voiced); CHECK_FALSE (sib.sibilant[(size_t) f]); }
    }
    mspitch::NoteEdits e;
    for (auto& b : br) e.setBreathGain (b, -12.0);
    e.setBreathGain (br[0], -60.0);            // asked for silence: held at the floor
    CHECK (e.breathGain (br[0]) == Approx (mspitch::NoteEdits::breathFloorDb));
    auto notes = mspitch::splitNotes (t);
    auto c = e.apply (t, notes, mspitch::Scale::twelveTet (6000.0));
    e.applyBreaths (c, br, t.hopSeconds);
    mspitch::PitchEdit pe; pe.hopSeconds = t.hopSeconds;
    for (size_t f = 0; f < t.frames.size(); ++f) { pe.sourceHz.push_back (t.frames[f].voiced ? t.frames[f].hz : 0.0); pe.shiftCents.push_back (0.0); pe.gainDb.push_back (c.gainDb[f]); }
    auto out = mspitch::PsolaShifter().render (sig, pe);
    // the middle of breath 1: -12 dB; breath 0: -24 dB (not silent)
    auto levelIn = [&] (const mspitch::Signal& x, const mspitch::Breath& b)
    {
        double e2 = 0; long n = 0;
        for (long i = (long) ((b.start + 0.02) * sig.sampleRate); i < (long) ((b.end - 0.02) * sig.sampleRate); ++i) { e2 += (double) x.samples[(size_t) i] * x.samples[(size_t) i]; ++n; }
        return 10.0 * std::log10 (e2 / std::max (1L, n) + 1e-30);
    };
    CHECK (levelIn (out, br[1]) - levelIn (sig, br[1]) == Approx (-12.0).margin (0.6));
    CHECK (levelIn (out, br[0]) - levelIn (sig, br[0]) == Approx (-24.0).margin (0.8));
    // soft edges: no step bigger than the input's own
    double din = 0, dout = 0;
    for (size_t i = 1; i < sig.samples.size(); ++i) { din = std::max (din, (double) std::abs (sig.samples[i] - sig.samples[i - 1])); dout = std::max (dout, (double) std::abs (out.samples[i] - out.samples[i - 1])); }
    CHECK (dout <= din * 1.01);
    // and the edits keep through JSON
    auto back = mspitch::NoteEdits::fromJson (e.toJson());
    REQUIRE (back.has_value());
    CHECK (back->breathGain (br[1]) == Approx (-12.0));
    WARN ("breath mechanics checked");
}

TEST_CASE ("the breath model built in (trained on the user's vocals) loads and uses the same units as the detector")
{
    mspitch::BreathModel m;
    REQUIRE (m.loadBuiltIn());
    REQUIRE (m.valid());
    CHECK (m.trainedOn.find ("40 files") != std::string::npos);
    // the centroid feature is in kHz in vec(): its mean must be a few kHz, not thousandths (a unit mix-up once)
    CHECK (m.mean[4] > 0.5);
    CHECK (m.mean[4] < 12.0);
}
