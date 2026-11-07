#pragma once
// Max Breath: breaths in a vocal brought down while it plays (a plug-in; standard C++ only, reused by the V2 plug-in).
// The rules are the offline detector's (analysis/Breaths) with the limits the user's ears checked on his own vocals
// (2026-11-07, 40 hard cases): a breath is unvoiced (no pitch), 8 dB above the room's noise (the quiet tenth of the
// unsung frames, silence left out; at most 40 dB under the singing), not an "s" / "sh" (energy per Hz above 2 kHz 8 dB over below), 0.15 - 0.9 s long and on average at
// least 15 dB under the singing (the median sung frame) - the levels learnt from what has played so far. Each breath is brought to `underDb` under the voice (a loud breath goes down more, a
// quiet one less or not at all), never more than `maxCutDb` (never removed), with soft edges.
// To know a breath is long enough before it is heard, the audio is delayed by the look-ahead (0.2 s, reported as the
// plug-in's latency, so the host lines it up).
#include <atomic>
#include <cstddef>
#include <vector>

namespace mspitch
{
    class BreathControl
    {
    public:
        struct Settings
        {
            double underDb = 30.0;          // every breath this far under the voice (a quieter one is left as it is)
            double maxCutDb = 24.0;         // never more down than this (never removed)
            double sensitivity = 0.5;       // 0..1: how unvoiced a frame must be (more = more frames count as breath)
            bool listen = false;            // only the breaths are heard (to check what it finds)
        };

        void prepare (double sampleRate, int maxBlock);
        void set (const Settings& s) { settings = s; }
        void reset();
        // in place, 1 or 2 channels
        void process (float* const* ch, int numChannels, int numSamples);

        int latencySamples() const { return lookahead; }
        static constexpr double lookaheadSeconds = 0.2, minBreathSeconds = 0.15, maxBreathSeconds = 0.9, minBelowVoiceDb = 15.0,
                                aboveFloorDb = 8.0;

        // for the display (any thread)
        std::atomic<float> gainDb { 0.0f }, voiceDb { -100.0f }, levelDb { -100.0f };
        std::atomic<bool> inBreath { false };
        std::atomic<int> breathsFound { 0 };
        static constexpr int historySize = 400;                 // 10 ms each: the last 4 s
        std::atomic<float> history[historySize] {};             // applied gain, dB
        std::atomic<int> historyPos { 0 };

    private:
        Settings settings;
        double sr = 44100.0;
        int hop = 220, win = 1323, lookahead = 8820, dec = 4;
        // input history for the analysis (mono), delay lines, and the gain decided for each input sample
        std::vector<float> mono, delayL, delayR, target, mask;
        long long written = 0;                                  // input samples so far
        int sinceHop = 0;
        double voiceLevel = -100.0, floorLevel = -80.0;
        bool voiceSeen = false;
        // the current candidate run
        long long runStart = -1, lastCandEnd = -1, lastWritten = -1;
        int runFrames = 0, gapFrames = 0; double runLevelSum = 0; bool runConfirmed = false;
        double smoothGain = 1.0, smoothMask = 0.0, smoothCoef = 0.0, hpX = 0.0, hpY = 0.0, hpCoef = 0.99;
        std::vector<float> frame, decimated;
        bool frameVoiced (double& highLowDb);
        std::vector<double> voiceHist, floorHist;                 // 0.5 dB bins from -130 dB
        int bridgeFrames = 6;
        void addToHistogram (std::vector<double>& h, double db);
        double percentile (const std::vector<double>& h, double q, double empty = -100.0) const;
        double voiceWeight() const;
        int historyStep = 441, historyCount = 0; double historyMin = 0.0;

        void analyseFrame();
        void writeTarget (long long from, long long to, double g, double m);
        size_t ix (long long i) const { return (size_t) (i % (long long) target.size()); }
    };
}
