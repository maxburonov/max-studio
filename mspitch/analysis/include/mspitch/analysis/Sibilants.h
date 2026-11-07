#pragma once
// Sibilant detection ("s", "sh", "z", "ch" ...): noise with its energy high up and little low down, not periodic.
// Per F0 frame (same hops as the pitch track): the energy above `splitHz` against the energy below it, per Hz of
// band (white noise / breath = about 1, a sibilant = many times more), the level, and pYIN's voicing. Frames that pass
// are joined into segments. Sibilants are never pitch-shifted (the renderer protects them) and get their own level
// (F8 Sibilant).
#include "mspitch/analysis/PYin.h"
#include <vector>

namespace mspitch
{
    struct SibilantParams
    {
        double splitHz = 2000.0;        // "low" = 80 Hz .. splitHz, "high" = splitHz .. 12 kHz
        double minRatioDb = 8.0;        // high / low energy per Hz of band
        double minLevelDb = -55.0;      // frame RMS (dBFS)
        double maxVoicedProb = 0.6;     // a clearly periodic frame is not a sibilant
        double minSeconds = 0.025;      // shorter segments are dropped
        double bridgeSeconds = 0.015;   // gaps up to this are joined
    };

    struct Sibilant
    {
        int firstFrame = 0, lastFrame = 0;
        double start = 0, end = 0;      // seconds
        double centroidHz = 0;          // where its energy is ("s" higher, "sh" lower)
        double levelDb = -200;          // RMS over the segment
    };

    struct SibilantTrack
    {
        std::vector<float> score;       // per frame: the high / low ratio in dB (for display and tests)
        std::vector<bool> sibilant;     // per frame: inside a detected segment
        std::vector<Sibilant> segments;
    };

    SibilantTrack detectSibilants (const Signal& signal, const F0Track& track, const SibilantParams& params = {});

    // frame-level and segment-level agreement with a ground truth (segment found = overlaps a true one)
    struct SibilantMetrics { double framePrecision = 0, frameRecall = 0, segmentRecall = 0, segmentPrecision = 0, onsetMedianMs = 0, offsetMedianMs = 0; int truthSegments = 0, foundSegments = 0; };
    SibilantMetrics evaluateSibilants (const SibilantTrack& found, const std::vector<bool>& truthFrames, double hopSeconds);
}
