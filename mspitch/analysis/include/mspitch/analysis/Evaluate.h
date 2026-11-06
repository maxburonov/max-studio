#pragma once
// Measures an F0 track against a known ground truth (synthetic signals): cent errors on the frames both call voiced,
// raw pitch accuracy (within 50 and within 10 cents), octave errors and voicing recall / false alarms.
// "steady" leaves out the frames within guardSeconds of a voicing change (onsets / offsets), reported separately.
#include "mspitch/analysis/PYin.h"
#include "mspitch/core/Synth.h"
#include <string>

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
    std::string metricsRow (const std::string& name, const F0Metrics& m);   // one markdown table row
    std::string metricsHeader();
}
