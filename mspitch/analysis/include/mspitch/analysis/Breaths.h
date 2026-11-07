#pragma once
// Breaths in a vocal: noise between (or just before) sung phrases - not periodic, not a sibilant (its energy is low and
// spread, not high up), louder than the room, usually 80 - 900 ms, often right before the voice starts again.
//
// 1. candidates (rules, `findBreathCandidates`): frames pYIN calls unvoiced, not part of a sibilant, at least
//    `aboveFloorDb` above the recording's noise floor (the 10th percentile of the unvoiced frames' levels); joined into segments.
// 2. each candidate gets a few numbers (`BreathFeatures`), and a score 0..1: from the rules, or - once trained on the
//    user's own vocals - from `BreathModel` (logistic regression on those numbers; mspitch_breaths trains it).
// Breaths are never removed: the editor only lowers them (at most -24 dB) with soft edges, so the voice stays alive.
#include "mspitch/analysis/PYin.h"
#include "mspitch/analysis/Sibilants.h"
#include <string>
#include <vector>

namespace mspitch
{
    struct BreathParams
    {
        double aboveFloorDb = 8.0;      // a breath is this much louder than the noise floor
        double maxVoicedProb = 0.45;
        double minSeconds = 0.08, maxSeconds = 0.9;
        double bridgeSeconds = 0.03;
        double minScore = 0.5;          // a candidate with a lower score is not a breath
        // what the user's ears said (40 hard cases, 2026-11-07): the short ones close to the singing's level were note
        // tails and consonants, not breaths - a breath is at least this long and this far under the voice
        double minBreathSeconds = 0.15, minBelowVoiceDb = 15.0;
    };

    // the numbers a breath is told by (also the model's input)
    struct BreathFeatures
    {
        static constexpr int count = 8;
        double durationS = 0, levelAboveFloorDb = 0, levelBelowVoiceDb = 0, highLowRatioDb = 0, centroidHz = 0,
               flatness = 0, gapToNextVoiceS = 0, gapFromLastVoiceS = 0;
        std::vector<double> vec() const
        { return { durationS, levelAboveFloorDb, levelBelowVoiceDb, highLowRatioDb, centroidHz / 1000.0, flatness, gapToNextVoiceS, gapFromLastVoiceS }; }
    };

    struct Breath
    {
        int firstFrame = 0, lastFrame = 0;
        double start = 0, end = 0;
        double levelDb = -200;
        double score = 0;               // 0..1: how sure it is a breath
        BreathFeatures features;
    };

    struct BreathModel
    {
        std::vector<double> w, mean, sd; double b = 0;
        std::string trainedOn;
        bool valid() const { return (int) w.size() == BreathFeatures::count; }
        double score (const BreathFeatures& f) const;
        bool save (const std::string& path) const;
        bool load (const std::string& path);
        bool loadFromText (const std::string& json);
        // the model trained on the user's own vocals, built into the program (analysis/src/BreathModelBuiltIn.cpp)
        bool loadBuiltIn();
    };

    // every candidate (score set by the model if given and valid, else by the rules); `breaths` = score >= minScore
    std::vector<Breath> findBreathCandidates (const Signal& s, const F0Track& t, const SibilantTrack& sib, const BreathParams& p = {},
                                              const BreathModel* model = nullptr);
    std::vector<Breath> detectBreaths (const Signal& s, const F0Track& t, const SibilantTrack& sib, const BreathParams& p = {},
                                       const BreathModel* model = nullptr);
    // the rule score alone (what the candidates get before a model exists)
    double breathRuleScore (const BreathFeatures& f);
}
