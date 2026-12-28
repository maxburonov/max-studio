#pragma once
// Max Match (376): a vocal chain that is SET BY MEASUREMENT to sound like a reference vocal (the vocal of a finished
// song). fit() measures our vocal through the chain with VoicePortrait, the same way the reference was measured, and
// moves each setting until the two portraits agree:
//   tone      -> 17 half-octave bells (63 Hz .. 16 kHz, minimum phase), solved for the whole curve, refined on the result
//   spread    -> compressor threshold (CompModel, 4:1, soft knee)
//   peaks     -> a fast peak stage's ceiling
//   "s"       -> de-esser (VoiceDeEsser) amount
//   repeat    -> a delay at the reference's time, its level and feedback
//   tail      -> reverb (VoiceSpace's network) decay and level
//   width     -> side level
//   loudness  -> output gain (the take keeps its own loudness: a stem of a mastered song is far louder than a vocal track)
// What it cannot know is said in Fit::notes (nothing is guessed silently). No latency. process() does not allocate.
#include "maxdsp/CompModel.h"
#include "maxdsp/VoicePortrait.h"
#include "maxdsp/VoiceSpace.h"
#include "maxdsp/VoiceTame.h"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace maxdsp
{
    class MaxMatch
    {
    public:
        static constexpr int kEq = 17;
        static double eqHz (int i);                           // 63 Hz * 2^(i/2)

        struct Settings
        {
            bool valid = false;
            std::array<double, kEq> eqDb {};                  // the bells' gains
            bool compOn = false;  double compThrDb = 0;       // dBFS, at the level the take had when it was fitted
            bool peakOn = false;  double peakDb = 0;          // the peak stage's ceiling, dBFS
            double deessPct = 0, deessNormalDb = -12;         // VoiceDeEsser: amount, the learnt normal ratio (shifted down when 150 % is not enough)
            double echoMs = 0, echoDb = -100, echoFbPct = 0;  // echoMs 0 = no delay
            int room = 1; double revDecay = 1.5, revPreMs = 20, revDb = -100;   // revDb <= -80 = no reverb
            double sideDb = 0, outDb = 0;
            std::string toText() const;
            static Settings fromText (const std::string& s);
        };

        struct Fit
        {
            Settings settings;
            VoicePortrait target, before, after;              // the reference, our vocal as it is, our vocal through the chain
            double toneBeforeDb = 0, toneAfterDb = 0;         // rms difference of the tone curves, 100 Hz - 12 kHz
            std::vector<std::string> notes;                   // what could not be matched or was not measurable, in words
            int runs = 0;                                     // how many times the chain was run
        };
        // rms difference of two portraits' tone curves over 100 Hz - 12 kHz (dB)
        static double toneDifference (const VoicePortrait& a, const VoicePortrait& b);
        // left / right: our vocal as recorded (right may be null). At most the 60 s with the most singing are used.
        // progress (0..1) may return false to stop (the result is then not valid). Runs on any thread, takes seconds.
        static Fit fit (const float* left, const float* right, int numSamples, double sampleRate, const VoicePortrait& target,
                        const std::function<bool (double)>& progress = {});

        void prepare (double sampleRate);
        void set (const Settings& s);
        void reset();
        void process (float* const* ch, int numChannels, int numSamples);
        // the bells' response together at hz (dB), for a display
        double eqCurveDb (double hz) const;
        // the gains that make the 17 bells together hit `wantDb` at their centres (+-12 dB each)
        static std::array<double, kEq> solveEq (const std::array<double, kEq>& wantDb, double sampleRate);

    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
                    void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; } };
        static Bq bell (double hz, double db, double sr);
        static double bellDb (const Bq& b, double hz, double sr);
        Settings st; double sr = 48000.0;
        std::array<Bq, kEq> eq {}; std::array<bool, kEq> eqUsed {};
        CompModel comp; VoiceDeEsser des; VoiceSpace space;
        double pkG = 1.0;
        std::vector<float> dly; int dPos = 0; Bq dHp, dLp;
    };
}
