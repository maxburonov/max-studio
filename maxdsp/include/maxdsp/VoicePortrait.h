#pragma once
// Max Match (376): the portrait of a mixed vocal - everything about its sound that can be measured from the audio alone.
// The same measurement is made on the reference vocal (the vocal stem of a finished song) and on our own vocal after
// our chain; the chain's settings are then moved until the two portraits agree (the matcher, next step). So each
// number only has to move the right way when the matching control moves - it does not have to be a studio-grade
// meter by itself.
// Measured: tone (long-term spectrum), loudness, how even the level is (compression), fast peaks, "s" level
// (de-esser), the tail after a phrase ends (reverb: level and decay), a repeat (delay: time, level, feedback),
// side against mid (width).
// NOT measured (cannot be told from the audio alone): which compressor / reverb model was used, saturation,
// pitch correction, a delay that is modulated or changes its time.
// Standard C++ only. measure() allocates: run it off the audio thread.
#include <vector>

namespace maxdsp
{
    struct VoicePortrait
    {
        static constexpr int kToneN = 120;       // the tone grid: VoiceMatchEq's (60 Hz .. 16 kHz, 1/6-octave bands)

        bool valid = false;                      // false: under 1 s of singing found
        double seconds = 0;                      // how much singing was measured
        std::vector<float> toneDb;               // long-term spectrum of the singing, dB re 1 kHz (kToneN points)
        double loudnessLufs = -100;              // integrated loudness (BS.1770, gated)
        double levelDb = -100;                   // rms of the body of the singing (its loud, not dying-away frames), dBFS
        double spreadDb = 0;                     // how far the loud moments stand over the usual level: 95th - 50th
                                                 // percentile of the 50 ms levels (more compression = smaller)
        double peakDb = 0;                       // fast peaks over the level: the 99.99th percentile sample - levelDb
        double sibilanceDb = 0;                  // the loud 5 - 10 kHz moments ("s") against the 300 Hz - 3 kHz level
        int    ends = 0;                         // phrase ends found (the tail numbers need 3 or more)
        double tailDb = -60;                     // level 100 - 200 ms after a phrase end, re the phrase (<= 0, floor -60)
        double decaySec = 0;                     // the tail's decay as RT60 (0: no tail to measure)
        std::vector<float> tailCurve;            // the level after a phrase end, every 10 ms from the moment it is 6 dB down
                                                 // (dB re the phrase, the median over the ends; as long as the ends allow)
        double echoMs = 0;                       // the repeat's time (0: none found), 60 ms .. 1 s
        double echoDb = -100;                    // the repeat's level re the voice
        double echoFeedbackDb = -100;            // the second repeat re the first (-100: none), approximate
        double widthDb = -100;                   // side over mid in the singing (-100: mono)

        // left / right: the vocal (right may be null or the same pointer for mono), any rate from 16 kHz.
        // parts: the tone and the repeat cost the most and may be left out (the matcher's inner steps); toneDb then
        // stays empty / echoMs 0
        enum Parts { core = 0, tone = 1, echo = 2, all = 3 };
        static VoicePortrait measure (const float* left, const float* right, int numSamples, double sampleRate, int parts = all);
    };
}
