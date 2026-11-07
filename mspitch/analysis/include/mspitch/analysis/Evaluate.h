#pragma once
// Measures an F0 track against a known ground truth (synthetic signals): cent errors on the frames both call voiced,
// raw pitch accuracy (within 50 and within 10 cents), octave errors and voicing recall / false alarms.
// "steady" leaves out the frames within guardSeconds of a voicing change (onsets / offsets), reported separately.
#include "mspitch/analysis/PYin.h"
#include "mspitch/core/Synth.h"
#include <string>
#include <vector>

namespace mspitch
{
    struct F0Metrics
    {
        int truthVoiced = 0, bothVoiced = 0, falseAlarms = 0, truthUnvoiced = 0;
        double meanAbsCents = 0, medianAbsCents = 0, p95AbsCents = 0, maxAbsCents = 0;
        double rpa50 = 0, rpa10 = 0;            // share of truth-voiced frames within 50 / 10 cents
        double octaveErrors = 0;                // share of both-voiced frames off by more than 600 cents
        double voicingRecall = 0, voicingFalseAlarm = 0;
        // the same, only away from onsets / offsets
        double steadyMedianAbsCents = 0, steadyP95AbsCents = 0, steadyRpa10 = 0;
    };

    F0Metrics evaluate (const F0Track& estimate, const GroundTruth& truth, double guardSeconds = 0.03);

    // note split against the score's notes. Onsets match within `tolerance` (50 ms, as usual for onset F1).
    // A note that slides in (glideIn > 0) has no single onset: it is matched to the middle of its slide and reported
    // apart from the hard onsets.
    struct NoteMetrics
    {
        int truthNotes = 0, estNotes = 0, matched = 0;
        double precision = 0, recall = 0, f1 = 0;
        double medianOnsetMs = 0, p95OnsetMs = 0;           // hard onsets (attacks after a rest or a jump)
        double medianGlideOnsetMs = 0, p95GlideOnsetMs = 0; // onsets inside a slide (to its middle)
        double medianOffsetMs = 0, p95OffsetMs = 0;
        double medianCentreCents = 0, p95CentreCents = 0;   // note centre vs the score's cents
    };
    struct Note;
    NoteMetrics evaluateNotes (const std::vector<Note>& notes, const SynthScore& score, double tolerance = 0.05);
    std::string noteMetricsHeader();
    std::string noteMetricsRow (const std::string& name, const NoteMetrics& m);
    std::string metricsRow (const std::string& name, const F0Metrics& m);   // one markdown table row
    std::string metricsHeader();
}
