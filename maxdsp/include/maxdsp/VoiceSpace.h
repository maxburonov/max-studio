#pragma once
// Max Voice SPACE (ours, design/324_mod_space.png): a tempo-synced echo and a vocal reverb, both in parallel to the voice
// (the dry voice passes untouched: no latency). Neither is a copy of the reference: its reverb is randomised per setting
// (it cannot be nulled - lab4.md), so ours is matched by what is measurable - decay (RT60) and level - and made to sit
// better with the voice: the reverb and echo are high-passed (no low-mid build-up under the voice), damped on top,
// and ducked while the voice sings (they come up in its gaps).
//   Echo: ping-pong delay (1/4, 1/8 dotted, 1/8 of the tempo, or the same times at 120 BPM with sync off), feedback with
//     a band-limited loop (the echo filter, default 250 Hz - 6 kHz: each repeat thinner and darker).
//   Reverb: an 8-line feedback delay network (Householder mixing, per-line damping, slow modulation on three lines),
//     pre-delay; the size picks the room: room / plate / hall / lush (line lengths, damping, modulation). Decay is RT60.
//   Duck: the wet signals come down while the dry voice is loud (up to 12 dB at 100 %, released over 150 ms).
// Standard C++, no allocation in process() (buffers sized in prepare()).
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace maxdsp
{
    class VoiceSpace
    {
    public:
        enum class Note { quarter = 0, eighthDotted = 1, eighth = 2 };
        enum class Room { room = 0, plate = 1, hall = 2, lush = 3 };
        void prepare (double sampleRate);
        void reset();
        void setTempo (double bpm)          { tempo = bpm > 20 && bpm < 400 ? bpm : 120.0; }
        void setEcho (Note n, bool sync, double feedbackPct, double levelDb) { note = n; synced = sync; fb = feedbackPct; echoDb = levelDb; }
        void setReverb (Room r, double decaySec, double preDelayMs, double levelDb);
        void setDuck (double pct)           { duck = pct; }
        // the echo's filter (user 2026-11-17): what goes into the echo and every repeat is band-passed between these
        // (12 dB / oct each side), so the repeats get thinner and darker with each pass
        void setEchoFilter (double lowHz, double highHz);
        double echoLow() const { return echoLo; }
        // the reverb's EQ (user 2026-11-17 23:47): what goes into the reverb is band-passed between these (default
        // 250 Hz - 9 kHz): less low-mid mud, a darker or brighter room
        void setReverbFilter (double lowHz, double highHz);
        double echoHigh() const { return echoHi; }
        double echoSeconds() const;
        // process stereo (or mono) in place: out = in + echo + reverb
        void process (float* const* ch, int numChannels, int numSamples);
        // display: the wet level now (dB, peak over the last block) and the duck now (dB <= 0)
        float echoLevelDb() const   { return echoNow.load (std::memory_order_relaxed); }
        float reverbLevelDb() const { return revNow.load (std::memory_order_relaxed); }
        float duckDb() const        { return duckNow.load (std::memory_order_relaxed); }
        static const char* roomName (Room r) { static const char* n[] { "room", "plate", "hall", "lush" }; return n[(int) r]; }
    private:
        static constexpr int N = 8;
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
                    void clear() { z1 = z2 = 0; } };
        static Bq hp (double sr, double hz);
        static Bq lp (double sr, double hz);
        void designReverb();
        double sr = 48000.0, tempo = 120.0, fb = 28.0, echoDb = -22.0, decay = 1.8, preMs = 24.0, revDb = -26.0, duck = 60.0;
        Note note = Note::eighthDotted; bool synced = true; Room room = Room::hall;
        // echo
        std::vector<float> eL, eR; int ePos = 0; double eTime = 0;   // eTime: the delay now (samples, glides)
        Bq eHp[2], eLp[2], eInHp, eInLp; double echoLo = 250.0, echoHi = 6000.0, revLo = 250.0, revHi = 9000.0;
        void designEchoFilter();
        // reverb
        std::vector<float> pre; int prePos = 0;
        std::array<std::vector<float>, N> line; std::array<int, N> lPos {}; std::array<double, N> len {}, gain {}, damp {}, lpz {};
        double modDepth = 0, lfo = 0, dampCoef = 0.3, roomGain = 1.0;
        Bq rInHp, rInLp;
        // duck
        double env = 0, duckG = 1.0;
        std::atomic<float> echoNow { -100.0f }, revNow { -100.0f }, duckNow { 0.0f };
    };
}
