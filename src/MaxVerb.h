#pragma once
#include "Common.h"
#include "MaxLook.h"

//==============================================================================
// Max Verb: Max Studio's own algorithmic reverb.
//   pre-delay (ms or tempo) -> an echo (time, feedback, ping-pong) -> input diffusion (4 all-passes) -> early reflections
//   (a room's first taps) + an 8-line feedback delay network (Householder mixing, modulated lines, a decay that differs
//   with frequency: bass x, treble damping) -> tone (low / high cut) -> width -> duck (the dry signal pushes the wet down)
//   -> mix. Six characters: Room, Chamber, Hall, Plate, Vintage (an 80s digital reverb: darker, chorused, a little grit),
//   Cosmic (huge and moving). Freeze holds the tail.
namespace MaxVerb
{
    enum Mode { room, chamber, hall, plate, vintage, cosmic, shimmer };
    constexpr int numModes = 7, numLines = 8, gateSteps = 8;
    inline const char* modeName (int m) { const char* n[] = { "Room", "Chamber", "Hall", "Plate", "Vintage", "Cosmic", "Shimmer" }; return n[jlimit (0, numModes - 1, m)]; }

    struct Settings
    {
        int mode = hall;
        float mix = 0.25f;            // 0..1
        float predelayMs = 12.0f;
        float size = 0.6f;            // 0..1
        float decay = 2.2f;           // RT60 in seconds (mid frequencies)
        float diffusion = 0.75f;      // 0..1
        float early = 0.5f;           // 0 = only the tail, 1 = only the early reflections
        float lowCut = 80.0f, highCut = 14000.0f;
        float bassMult = 1.2f;        // bass decays this many times longer
        float damping = 6000.0f;      // above this the tail dies faster (treble decay = decay * trebleMult)
        float trebleMult = 0.5f;
        float modDepth = 0.35f, modRate = 0.6f;   // 0..1, Hz
        float width = 1.0f;           // 0 mono .. 1 normal .. 1.5 wide
        float duckDb = 0.0f;          // 0 .. -30: how far the wet goes down while the dry plays
        float duckRelease = 300.0f;   // ms
        float echoMs = 0.0f, echoFeedback = 0.3f, echoLevel = 0.0f;   // echo off when level = 0
        bool echoBounce = true;
        bool freeze = false;
        float outputDb = 0.0f;
        bool cleanTail = false;       // the tail without mud (a dip at 300 Hz, lows cut higher) and without hissing esses
        // Gate: a rhythm on the wet (8 steps at a tempo note), each step a level; attack / release shape the edges
        bool gateOn = false;
        std::array<float, 8> gateLevels { 1.0f, 0.35f, 1.0f, 0.6f, 1.0f, 0.0f, 0.8f, 0.35f };
        float gateStepBeats = 0.25f, gateAttackMs = 2.0f, gateReleaseMs = 60.0f, gateDepth = 1.0f;
        // the song position at the start of the block (beats) and how far one sample moves it; playing = follow the song
        double beatPos = 0.0, beatsPerSample = 0.0;
        bool playing = false;
    };

    // the character of each mode: line lengths, early-reflection pattern, colour
    struct Character { float lineScale, erScale, erLevel, diffusion, mod, grit, highCut; };
    inline Character characterOf (int m)
    {
        switch (m)
        {
            case room:    return { 0.45f, 0.45f, 1.00f, 0.70f, 0.6f, 0.0f, 20000.0f };
            case chamber: return { 0.70f, 0.70f, 0.75f, 0.80f, 0.8f, 0.0f, 20000.0f };
            case plate:   return { 0.55f, 0.00f, 0.00f, 0.95f, 1.0f, 0.0f, 20000.0f };
            case vintage: return { 0.85f, 0.60f, 0.50f, 0.85f, 2.2f, 0.6f, 20000.0f };
            case cosmic:  return { 1.60f, 1.40f, 0.30f, 0.90f, 3.0f, 0.0f, 20000.0f };
            case shimmer: return { 1.40f, 1.20f, 0.25f, 0.92f, 1.6f, 0.0f, 20000.0f };
            default:      return { 1.00f, 1.00f, 0.55f, 0.85f, 1.0f, 0.0f, 20000.0f };   // hall
        }
    }

    // the measured voicing of each character at TONE = neutral (Plugin Lab, Nov 2026: the RT60 of the bass and of the
    // treble relative to 1 kHz, where the treble starts to die faster, and where the tail is cut):
    //   Room    ~ a tight studio room       bass 1.05x  8 kHz 0.75x  rolls off above ~9 kHz
    //   Chamber ~ an echo chamber           bass 1.30x  8 kHz 0.64x  flat to 8 kHz
    //   Hall    ~ a classic concert hall    bass 1.55x  8 kHz 0.42x  warm, -14 dB at 8 kHz in the tail
    //   Plate   ~ a steel plate             bass 1.15x  8 kHz 0.50x  dense at once, cut above ~13 kHz
    //   Vintage ~ an 80s digital unit       bass 1.60x  8 kHz 0.40x  dark (cut near 8 kHz)
    //   Cosmic  ~ a huge modern space       bass 1.30x  8 kHz 0.64x  open to 14 kHz
    //   Shimmer ~ a big space that climbs an octave as it rings (the octave fed back into the tail)
    struct Voicing { float bass, damping, treble, highCut; };
    inline Voicing voicingOf (int m)
    {
        switch (m)
        {
            case room:    return { 1.05f, 5000.0f, 0.75f, 9500.0f };
            case chamber: return { 1.30f, 4500.0f, 0.64f, 12000.0f };
            case plate:   return { 1.15f, 2500.0f, 0.50f, 13000.0f };
            case vintage: return { 1.60f, 2000.0f, 0.40f, 8000.0f };
            case cosmic:  return { 1.30f, 4500.0f, 0.64f, 14000.0f };
            case shimmer: return { 1.10f, 6000.0f, 0.80f, 16000.0f };
            default:      return { 1.55f, 2500.0f, 0.42f, 10000.0f };   // hall
        }
    }

    // a delay line with a fractional, modulated read
    struct Line
    {
        std::vector<float> buf; int w = 0, mask = 0;
        void setMax (int n) { int s = 1; while (s < n + 4) s <<= 1; buf.assign ((size_t) s, 0.0f); mask = s - 1; w = 0; }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
        inline void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
        inline float read (float delay) const
        {
            const float pos = (float) w - 1.0f - delay;
            const int i0 = (int) std::floor (pos);
            const float f = pos - (float) i0;
            // 4-point Hermite: no treble loss per pass (a linear read dulls a modulated tail with every round)
            const float xm1 = buf[(size_t) ((i0 + 1) & mask)], x0 = buf[(size_t) (i0 & mask)], x1 = buf[(size_t) ((i0 - 1) & mask)], x2 = buf[(size_t) ((i0 - 2) & mask)];
            const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            return ((c3 * f + c2) * f + c1) * f + x0;
        }
        inline float readInt (int delay) const { return buf[(size_t) ((w - 1 - delay) & mask)]; }
    };

    struct OnePole { float z = 0; inline float lp (float x, float a) { z += a * (x - z); return z; } };

    // shelving loss filter for one line: DC gain gd (bass), Nyquist gain gn (treble), turning over at fc
    // per-pass loss of one delay line, in three bands: bass (below ~250 Hz), mids, and treble (above the damping
    // frequency) - two one-pole shelves around the mid gain, so the bass setting does not stretch the mids
    struct Loss
    {
        struct Shelf
        {
            float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
            void set (float dc, float nyq, float fc, float sr)
            {
                a1 = -std::exp (-MathConstants<float>::twoPi * jlimit (40.0f, sr * 0.45f, fc) / sr);
                const float s = dc * (1.0f + a1), d = nyq * (1.0f - a1);
                b0 = 0.5f * (s + d); b1 = 0.5f * (s - d);
            }
            inline float run (float x) { const float y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
            void clear() { x1 = y1 = 0; }
        } low, high;
        float g = 1.0f;
        void set (float gMid, float gd, float gn, float fc, float sr)
        {
            g = gMid;
            low.set (gd / gMid, 1.0f, 180.0f, sr);
            high.set (1.0f, gn / gMid, fc, sr);
        }
        inline float run (float x) { return g * high.run (low.run (x)); }
        void clear() { low.clear(); high.clear(); }
    };

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void pass (double f, double sr, bool high, double q = 0.7071)
        {
            const double w0 = MathConstants<double>::twoPi * jlimit (10.0, sr * 0.49, f) / sr, cw = std::cos (w0), al = std::sin (w0) / (2 * q), a0 = 1 + al;
            if (high) { b0 = (1 + cw) / 2 / a0; b1 = -(1 + cw) / a0; b2 = b0; }
            else      { b0 = (1 - cw) / 2 / a0; b1 = (1 - cw) / a0; b2 = b0; }
            a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        inline float run (float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
        void clear() { z1 = z2 = 0; }
    };

    // an octave up, from a delay line read twice as fast by two heads that cross-fade (Hann windows that add up to 1)
    struct OctaveUp
    {
        Line buf; float d = 0, win = 2048;
        void prepare (float sr) { win = std::round (0.045f * sr); buf.setMax ((int) win + 8); d = win; }
        void clear() { buf.clear(); }
        inline float run (float x)
        {
            buf.push (x);
            d -= 1.0f; if (d < 0.0f) d += win;                   // reading 2 samples for every 1 written = one octave up
            float d2 = d + win * 0.5f; if (d2 >= win) d2 -= win;
            const float w1 = std::sin (MathConstants<float>::pi * d / win), w2 = std::sin (MathConstants<float>::pi * d2 / win);
            return buf.read (d + 1.0f) * w1 * w1 + buf.read (d2 + 1.0f) * w2 * w2;
        }
    };

    //==========================================================================
    struct Core
    {
        void prepare (double sampleRate, int maxBlock)
        {
            sr = (float) sampleRate;
            const int maxLen = (int) (0.25f * sr * 2.2f) + 64;      // longest line: Cosmic at full size
            for (auto& l : lines) l.setMax (maxLen);
            pre.setMax ((int) (0.6f * sr));
            echoL.setMax ((int) (2.1f * sr)); echoR.setMax ((int) (2.1f * sr));
            for (auto& a : ap) a.setMax ((int) (0.03f * sr * 2.2f));
            er.setMax ((int) (0.2f * sr * 1.6f));
            wetL.resize ((size_t) maxBlock); wetR.resize ((size_t) maxBlock);
            octave.prepare (sr);
            reset();
            apply (true);
        }
        void reset()
        {
            for (auto& l : lines) l.clear();
            pre.clear(); echoL.clear(); echoR.clear(); er.clear();
            for (auto& a : ap) a.clear();
            for (auto& l : loss) l.clear();
            for (auto& b : cutL) b.clear(); for (auto& b : cutR) b.clear();
            duckEnv = 0; erLp = {}; erLpR = {}; phase = 0;
            for (auto* b : { &mudL, &mudR, &lowL, &lowR, &essL, &essR }) b->clear();
            envAll = envHi = 0; essGain = 1.0f;
            octave.clear(); shHp.clear(); shLp.clear(); shimmerFb = 0; gateEnv = 1.0f; gateFree = 0;
        }
        void set (const Settings& s) { target = s; }
        float duckNow() const { return duckGainDb; }
        int gateStep() const { return gateStepNow; }
        float tailLevel() const { return tailRms; }

        void process (float* const* ch, int nch, int n)
        {
            apply (false);
            const auto& s = cur;
            const bool stereoIn = nch > 1;
            float* L = ch[0]; float* R = stereoIn ? ch[1] : ch[0];
            const float mix = jlimit (0.0f, 1.0f, s.mix);
            // the wet level: each character brought to the input's level at 100 % wet (measured with steady white
            // noise at the default settings - sendlevel hook: before this the wet came out 5.8 - 10.7 dB under the
            // input, so a send had to be about 8 dB higher than in other hosts for the same amount of reverb)
            static constexpr float makeupDb[numModes] = { 5.77f, 7.40f, 8.94f, 7.41f, 8.73f, 10.74f, 10.40f };
            const float makeup = Decibels::decibelsToGain (makeupDb[jlimit (0, numModes - 1, s.mode)]);
            const float dryG = std::cos (mix * MathConstants<float>::halfPi), wetG = std::sin (mix * MathConstants<float>::halfPi) * makeup;
            const float outG = Decibels::decibelsToGain (s.outputDb);
            const float erG = s.early * character.erLevel * 1.4f, tailG = (1.0f - 0.6f * s.early);
            const float diff = jlimit (0.0f, 0.82f, s.diffusion * character.diffusion * 0.82f);
            const float modDepthS = s.freeze ? 0.0f : s.modDepth * character.mod * 0.0016f * sr;     // up to ~1.6 ms (x mode); none while frozen (lossless)
            const float modInc = MathConstants<float>::twoPi * jmax (0.05f, s.modRate) / sr;
            const float duckA = 1.0f - std::exp (-1.0f / (0.004f * sr)), duckR = 1.0f - std::exp (-1.0f / (jmax (20.0f, s.duckRelease) * 0.001f * sr));
            const float echoD = s.echoMs * 0.001f * sr;
            const bool echoOn = s.echoLevel > 0.001f && echoD > 1.0f;
            const float grit = character.grit;
            const float essA = 1.0f - std::exp (-1.0f / (0.002f * sr)), essR2 = 1.0f - std::exp (-1.0f / (0.06f * sr));
            const float shimmerAmt = (s.mode == shimmer && ! s.freeze) ? 0.32f : 0.0f;
            const float gA = 1.0f - std::exp (-1.0f / (jmax (0.2f, s.gateAttackMs) * 0.001f * sr)), gR = 1.0f - std::exp (-1.0f / (jmax (1.0f, s.gateReleaseMs) * 0.001f * sr));
            const double bps = s.beatsPerSample > 0 ? s.beatsPerSample : 2.0 / sr;
            double e = 0;
            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R[i];
                // duck: follow the dry level
                const float lvl = jmax (std::abs (inL), std::abs (inR));
                duckEnv += (lvl - duckEnv) * (lvl > duckEnv ? duckA : duckR);
                // pre-delay
                pre.push (0.5f * (inL + inR) * (s.freeze ? 0.0f : 1.0f));
                float x = pre.readInt (preSamples);
                // echo (before the space), ping-pong when bouncing
                float exL = 0, exR = 0;
                if (echoOn)
                {
                    const float dl = echoL.read (echoD), dr = echoR.read (echoD);
                    const float fb = jlimit (0.0f, 0.95f, s.echoFeedback);
                    if (s.echoBounce) { echoL.push (x + dr * fb); echoR.push (dl * fb); }
                    else              { echoL.push (x + dl * fb); echoR.push (x + dr * fb); }
                    exL = dl * s.echoLevel; exR = dr * s.echoLevel;
                    x += 0.5f * (exL + exR);
                }
                else { echoL.push (0); echoR.push (0); }
                // input diffusion: 4 all-passes
                for (int a = 0; a < 4; ++a)
                {
                    const float d = ap[(size_t) a].readInt (apLen[a]);
                    const float v = x + diff * d;
                    ap[(size_t) a].push (v);
                    x = d - diff * v;
                }
                // early reflections: taps of the diffused input, left / right alternating, losing top as they go
                er.push (x);
                float erL = 0, erR = 0;
                if (erG > 0.001f)
                {
                    for (int t = 0; t < numTaps; ++t)
                    {
                        const float v = er.readInt (tapPos[t]) * tapGain[t];
                        if (t & 1) erR += v; else erL += v;
                    }
                    erL = erLp.lp (erL, 0.55f) * erG;
                    erR = erLpR.lp (erR, 0.55f) * erG;
                }
                // Shimmer: the tail an octave up, cleaned (no lows, no fizz), softly limited, fed back in
                if (shimmerAmt > 0.0f) x += shimmerFb * shimmerAmt;
                // the tail: 8 modulated lines, Householder mixed, each with its own frequency-dependent loss
                phase += modInc; if (phase > MathConstants<float>::twoPi) phase -= MathConstants<float>::twoPi;
                float o[numLines]; float sum = 0;
                for (int k = 0; k < numLines; ++k)
                {
                    const float m = modDepthS > 0.0f ? modDepthS * (1.0f + std::sin (phase * modMul[k] + (float) k * 0.78f)) : 0.0f;
                    o[k] = modDepthS > 0.0f ? lines[(size_t) k].read (len[k] + m) : lines[(size_t) k].readInt ((int) len[k]);
                    sum += o[k];
                }
                const float hh = sum * (2.0f / numLines);
                float tL = 0, tR = 0;
                for (int k = 0; k < numLines; ++k)
                {
                    float v = o[k] - hh;
                    v = s.freeze ? v : loss[(size_t) k].run (v);
                    if (grit > 0.0f) v = std::tanh (v * (1.0f + grit)) / (1.0f + grit);      // unity for small signals: grit only on loud peaks
                    lines[(size_t) k].push (v + (s.freeze ? 0.0f : x * inGain[k]));
                    tL += o[k] * outL[k]; tR += o[k] * outR[k];
                }
                if (shimmerAmt > 0.0f) shimmerFb = std::tanh (shLp.run (shHp.run (octave.run (hh * 1.2f))));
                tL *= tailG * 0.35f; tR *= tailG * 0.35f;
                float wl = tL + erL + exL * 0.6f, wr = tR + erR + exR * 0.6f;
                // tone: low / high cut on the wet
                wl = cutL[1].run (cutL[0].run (wl)); wr = cutR[1].run (cutR[0].run (wr));
                if (s.cleanTail)
                {
                    // mud: a gentle dip and a higher low cut; esses: the top of the wet ducks when it gets hissy
                    wl = mudL.run (lowL.run (wl)); wr = mudR.run (lowR.run (wr));
                    const float hl = essL.run (wl), hr = essR.run (wr);
                    const float lvlAll = jmax (std::abs (wl), std::abs (wr)), lvlHi = jmax (std::abs (hl), std::abs (hr));
                    envAll += (lvlAll - envAll) * (lvlAll > envAll ? essA : essR2);
                    envHi += (lvlHi - envHi) * (lvlHi > envHi ? essA : essR2);
                    const float want = envHi > 1.0e-6f ? jlimit (0.3f, 1.0f, 0.3f * envAll / envHi) : 1.0f;
                    essGain += (want - essGain) * 0.01f;
                    wl += hl * (essGain - 1.0f); wr += hr * (essGain - 1.0f);
                }
                // width
                const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * s.width;
                wl = mid + side; wr = mid - side;
                // duck
                float duck = 1.0f;
                if (s.duckDb < -0.05f)
                {
                    const float k = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (duckEnv, -100.0f) + 40.0f) / 30.0f);
                    duck = Decibels::decibelsToGain (s.duckDb * k);
                }
                duckGainDb = Decibels::gainToDecibels (duck);
                // gate: the step under the song position (or a free clock when stopped) sets the wet level
                if (s.gateOn)
                {
                    const double beat = s.playing ? s.beatPos + bps * i : (gateFree += bps);
                    const int stp = (int) std::floor (beat / jmax (1.0e-3, (double) s.gateStepBeats)) & (gateSteps - 1);
                    const float want = 1.0f - s.gateDepth * (1.0f - s.gateLevels[(size_t) stp]);
                    gateEnv += (want - gateEnv) * (want > gateEnv ? gA : gR);
                    gateStepNow = stp;
                    duck *= gateEnv;
                }
                e += (double) (wl * wl + wr * wr);
                L[i] = (inL * dryG + wl * wetG * duck) * outG;
                if (stereoIn) R[i] = (inR * dryG + wr * wetG * duck) * outG;
            }
            tailRms = (float) std::sqrt (e / jmax (1, 2 * n));
        }

    private:
        static constexpr int numTaps = 12;
        float sr = 44100.0f;
        Settings target, cur;
        Character character = characterOf (hall);
        std::array<Line, numLines> lines;
        std::array<Loss, numLines> loss;
        std::array<Line, 4> ap;
        Line pre, echoL, echoR, er;
        Biquad cutL[2], cutR[2];
        OnePole erLp, erLpR;
        Biquad mudL, mudR, lowL, lowR, essL, essR;
        float envAll = 0, envHi = 0, essGain = 1.0f;
        OctaveUp octave; Biquad shHp, shLp; float shimmerFb = 0, gateEnv = 1.0f; double gateFree = 0; int gateStepNow = 0;
        float len[numLines] {}, inGain[numLines] {}, outL[numLines] {}, outR[numLines] {}, modMul[numLines] {};
        int apLen[4] {}, tapPos[numTaps] {}, preSamples = 0;
        float tapGain[numTaps] {};
        float duckEnv = 0, duckGainDb = 0, tailRms = 0, phase = 0;
        std::vector<float> wetL, wetR;
        bool first = true;

        // the settings turned into lengths and gains (when they change)
        void apply (bool force)
        {
            const auto& t = target;
            const bool geometry = force || t.mode != cur.mode || std::abs (t.size - cur.size) > 1.0e-4f;
            const bool decayChanged = geometry || t.freeze != cur.freeze || t.decay != cur.decay || t.bassMult != cur.bassMult || t.damping != cur.damping || t.trebleMult != cur.trebleMult;
            const bool toneChanged = force || t.lowCut != cur.lowCut || t.highCut != cur.highCut || t.mode != cur.mode;
            cur = t;
            if (geometry)
            {
                character = characterOf (cur.mode);
                const float scale = (0.25f + 1.0f * cur.size) * character.lineScale;
                const float base[numLines] = { 1031, 1327, 1523, 1871, 2053, 2371, 2689, 3001 };     // primes (44.1 kHz samples)
                for (int k = 0; k < numLines; ++k)
                {
                    len[k] = std::round (jmin ((float) lines[(size_t) k].mask - 8.0f, base[k] * scale * sr / 44100.0f));
                    inGain[k] = (k & 1) ? -0.35f : 0.35f;
                    // orthogonal output patterns: left and right hear different combinations (a wide, natural tail)
                    const float pl[numLines] = { 1, -1, 1, -1, 1, -1, 1, -1 }, pr[numLines] = { 1, 1, -1, -1, 1, 1, -1, -1 };
                    outL[k] = pl[k]; outR[k] = pr[k];
                    modMul[k] = 0.7f + 0.11f * (float) k;
                }
                const float apBase[4] = { 142, 107, 379, 277 };
                for (int a = 0; a < 4; ++a) apLen[a] = jmax (1, (int) (apBase[a] * (0.6f + 0.6f * cur.size) * sr / 44100.0f));
                // early reflections: a room's first taps (later ones quieter and darker)
                const float erMax = (0.012f + 0.09f * cur.size) * character.erScale * sr;
                const float shape[numTaps] = { 0.07f, 0.11f, 0.16f, 0.21f, 0.29f, 0.34f, 0.43f, 0.52f, 0.61f, 0.73f, 0.86f, 1.0f };
                for (int tp = 0; tp < numTaps; ++tp)
                {
                    tapPos[tp] = jlimit (1, er.mask - 2, (int) (erMax * shape[tp]) + 1);
                    tapGain[tp] = (1.0f - 0.65f * shape[tp]) * 0.32f;
                }
            }
            if (decayChanged)
            {
                const float rt = cur.freeze ? 1.0e6f : jmax (0.1f, cur.decay);
                for (int k = 0; k < numLines; ++k)
                {
                    const float g = std::pow (10.0f, -3.0f * len[k] / (sr * rt));            // per pass, mid
                    const float gd = std::pow (g, 1.0f / jmax (0.2f, cur.bassMult));          // bass lasts bassMult longer
                    const float gn = std::pow (g, 1.0f / jmax (0.05f, cur.trebleMult));       // treble trebleMult as long
                    loss[(size_t) k].set (g, gd, gn, cur.damping, sr);
                }
            }
            if (toneChanged || force)
            {
                auto bell = [this] (Biquad& b, double f, double q, double db)
                {
                    const double w0 = MathConstants<double>::twoPi * f / sr, cw = std::cos (w0), al = std::sin (w0) / (2 * q), A = std::pow (10.0, db / 40.0), a0 = 1 + al / A;
                    b.b0 = (1 + al * A) / a0; b.b1 = -2 * cw / a0; b.b2 = (1 - al * A) / a0; b.a1 = -2 * cw / a0; b.a2 = (1 - al / A) / a0;
                };
                bell (mudL, 320.0, 0.9, -3.5); bell (mudR, 320.0, 0.9, -3.5);
                shHp.pass (400.0, sr, true); shLp.pass (7000.0, sr, false);
                lowL.pass (220.0, sr, true); lowR.pass (220.0, sr, true);
                essL.pass (5500.0, sr, true, 0.6); essR.pass (5500.0, sr, true, 0.6);
                const float hc = jmin (cur.highCut, character.highCut);
                cutL[0].pass (cur.lowCut, sr, true); cutR[0].pass (cur.lowCut, sr, true);
                cutL[1].pass (hc, sr, false);        cutR[1].pass (hc, sr, false);
            }
            preSamples = jlimit (0, pre.mask - 2, (int) (cur.predelayMs * 0.001f * sr));
        }
    };
}

//==============================================================================
class MaxVerbPlugin : public te::Plugin, private Timer
{
public:
    static const char* getPluginName() { return "Max Verb"; }
    static const char* xmlTypeName;

    MaxVerbPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        auto logRange = [] (float a, float b)
        {
            return NormalisableRange<float> (a, b, [] (float lo, float hi, float v) { return lo * std::pow (hi / lo, v); },
                                             [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); });
        };
        auto hz = [] (float v) { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
        auto pct = [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; };
        auto ms = [] (float v) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " s" : String (roundToInt (v)) + " ms"; };
        auto db = [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, num);
            p->attachToCurrentValue (v);
        };
        add (mix, mixV, "mix", "Mix", { 0.0f, 1.0f }, 0.25f, pct);
        add (predelay, predelayV, "predelay", "Pre-Delay", logRange (1.0f, 500.0f), 12.0f, ms);
        add (size, sizeV, "size", "Size", { 0.0f, 1.0f }, 0.6f, pct);
        add (decay, decayV, "decay", "Decay", logRange (0.1f, 30.0f), 2.2f, [] (float v) { return String (v, v < 10.0f ? 2 : 1) + " s"; });
        add (diffusion, diffusionV, "diffusion", "Diffusion", { 0.0f, 1.0f }, 0.75f, pct);
        add (early, earlyV, "early", "Early / Tail", { 0.0f, 1.0f }, 0.5f, pct);
        add (lowCut, lowCutV, "lowCut", "Low Cut", logRange (20.0f, 1000.0f), 80.0f, hz);
        add (highCut, highCutV, "highCut", "High Cut", logRange (1000.0f, 20000.0f), 14000.0f, hz);
        add (bassMult, bassMultV, "bassMult", "Bass Decay", logRange (0.5f, 2.5f), 1.2f, [] (float v) { return String (v, 2) + "x"; });
        add (damping, dampingV, "damping", "Damping Freq", logRange (1000.0f, 16000.0f), 6000.0f, hz);
        add (trebleMult, trebleMultV, "trebleMult", "Treble Decay", logRange (0.1f, 1.0f), 0.5f, [] (float v) { return String (v, 2) + "x"; });
        add (modDepth, modDepthV, "modDepth", "Mod Depth", { 0.0f, 1.0f }, 0.35f, pct);
        add (modRate, modRateV, "modRate", "Mod Rate", logRange (0.05f, 5.0f), 0.6f, [] (float v) { return String (v, 2) + " Hz"; });
        add (width, widthV, "width", "Width", { 0.0f, 1.5f }, 1.0f, pct);
        add (duck, duckV, "duck", "Ducking", { -30.0f, 0.0f }, 0.0f, [] (float v) { return String (roundToInt (-v / 30.0f * 100.0f)) + " %"; });   // 100 % = -30 dB
        add (duckRelease, duckReleaseV, "duckRelease", "Duck Release", logRange (20.0f, 2000.0f), 300.0f, ms);
        add (echoTime, echoTimeV, "echoTime", "Echo Time", logRange (10.0f, 2000.0f), 250.0f, ms);
        add (echoFeedback, echoFeedbackV, "echoFeedback", "Echo Feedback", { 0.0f, 0.95f }, 0.3f, pct);
        add (echoLevel, echoLevelV, "echoLevel", "Echo Level", { 0.0f, 1.0f }, 0.0f, pct);
        add (freeze, freezeV, "freeze", "Freeze", { 0.0f, 1.0f, 1.0f }, 0.0f, [] (float v) { return v > 0.5f ? String ("On") : String ("Off"); });
        add (output, outputV, "output", "Output", { -24.0f, 12.0f }, 0.0f, db);
        modeV.referTo (state, "mode", um, (int) MaxVerb::hall);
        echoBounceV.referTo (state, "echoBounce", um, true);
        predelaySyncV.referTo (state, "predelaySync", um, 0);     // 0 = ms, else a note: 1 1/64 .. 6 1/4 etc
        echoSyncV.referTo (state, "echoSync", um, 0);
        cleanTailV.referTo (state, "cleanTail", um, false);
        toneV.referTo (state, "toneMacro", um, 0.5f);
        gateOnV.referTo (state, "gateOn", um, false);
        gateNoteV.referTo (state, "gateNote", um, 4);                         // 1/16
        gateLevelsV.referTo (state, "gateLevels", um, "1 0.35 1 0.6 1 0 0.8 0.35");
        gateAttackV.referTo (state, "gateAttack", um, 2.0f);
        gateReleaseV.referTo (state, "gateRelease", um, 60.0f);
        gateDepthV.referTo (state, "gateDepth", um, 1.0f);
        startTimerHz (4);
        timerCallback();
    }
    ~MaxVerbPlugin() override
    {
        stopTimer();
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Verb"; }
    String getSelectableDescription() override          { return getName(); }
    // stereo in and out: on a mono track the engine feeds the voice to both sides, the space comes out wide
    BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
    double getTailLength() const override               { return freezeV.get() > 0.5f ? 0.0 : jmin (30.0, (double) decayV.get() * jmax (1.0, (double) bassMultV.get()) * 1.3 + 0.6); }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sampleRate = info.sampleRate;
        core.set (settings());
        core.prepare (info.sampleRate, jmax (512, info.blockSizeSamples));
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;                  // (long decaying tails: no slow denormal maths)
        auto s = settings();
        s.playing = rc.isPlaying;
        const double bpb = bpm() / 60.0;
        s.beatPos = rc.editTime.getStart().inSeconds() * bpb;
        s.beatsPerSample = bpb / jmax (1.0, sampleRate);
        core.set (s);
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
        tailNow = core.tailLevel();
        duckNow = core.duckNow();
        gateStepNow = core.gateStep();
        float pk = 0;
        for (int c = 0; c < nch; ++c) for (int i = 0; i < rc.bufferNumSamples; ++i) pk = jmax (pk, std::abs (ch[c][i]));
        outPeak = jmax (pk, outPeak.load() * 0.9f);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, mixV, predelayV, sizeV, decayV, diffusionV, earlyV, lowCutV, highCutV, bassMultV, dampingV, trebleMultV);
        te::copyPropertiesToCachedValues (v, modDepthV, modRateV, widthV, duckV, duckReleaseV, echoTimeV, echoFeedbackV, echoLevelV, freezeV, outputV);
        te::copyPropertiesToCachedValues (v, modeV, echoBounceV, predelaySyncV, echoSyncV);
        te::copyPropertiesToCachedValues (v, cleanTailV, toneV, gateOnV, gateNoteV, gateLevelsV, gateAttackV, gateReleaseV, gateDepthV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    // tempo notes for pre-delay / echo sync
    static const StringArray& noteNames() { static const StringArray n { "ms", "1/64", "1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2", "1 bar" }; return n; }
    static double noteBeats (int i) { const double b[] = { 0, 1.0 / 16, 1.0 / 8, 1.0 / 6, 0.25, 0.375, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1.0, 1.5, 2.0, 4.0 }; return b[jlimit (0, 13, i)]; }
    double bpm() const { return bpmNow.load(); }

    MaxVerb::Settings settings() const
    {
        MaxVerb::Settings s;
        s.mode = jlimit (0, MaxVerb::numModes - 1, modeV.get());
        s.mix = mix->getCurrentValue();
        const double beat = 60.0 / jmax (20.0, bpm());
        s.predelayMs = predelaySyncV.get() > 0 ? (float) (noteBeats (predelaySyncV.get()) * beat * 1000.0) : predelay->getCurrentValue();
        s.predelayMs = jmin (550.0f, s.predelayMs);
        s.size = size->getCurrentValue(); s.decay = decay->getCurrentValue(); s.diffusion = diffusion->getCurrentValue(); s.early = early->getCurrentValue();
        s.lowCut = lowCut->getCurrentValue(); s.highCut = highCut->getCurrentValue();
        s.bassMult = bassMult->getCurrentValue(); s.damping = damping->getCurrentValue(); s.trebleMult = trebleMult->getCurrentValue();
        s.modDepth = modDepth->getCurrentValue(); s.modRate = modRate->getCurrentValue(); s.width = width->getCurrentValue();
        s.duckDb = duck->getCurrentValue(); s.duckRelease = duckRelease->getCurrentValue();
        s.echoMs = echoSyncV.get() > 0 ? (float) (noteBeats (echoSyncV.get()) * beat * 1000.0) : echoTime->getCurrentValue();
        s.echoMs = jmin (2000.0f, s.echoMs);
        s.echoFeedback = echoFeedback->getCurrentValue(); s.echoLevel = echoLevel->getCurrentValue(); s.echoBounce = echoBounceV.get();
        s.freeze = freeze->getCurrentValue() > 0.5f;
        s.outputDb = output->getCurrentValue();
        s.cleanTail = cleanTailV.get();
        s.gateOn = gateOnV.get();
        s.gateStepBeats = (float) noteBeats (jlimit (1, 13, gateNoteV.get()));
        s.gateLevels = gateLevels;
        s.gateAttackMs = gateAttackV.get(); s.gateReleaseMs = gateReleaseV.get(); s.gateDepth = jlimit (0.0f, 1.0f, gateDepthV.get());
        return s;
    }
    double getSampleRate() const { return sampleRate; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr mix, predelay, size, decay, diffusion, early, lowCut, highCut, bassMult, damping, trebleMult,
                                  modDepth, modRate, width, duck, duckRelease, echoTime, echoFeedback, echoLevel, freeze, output;
    CachedValue<float> mixV, predelayV, sizeV, decayV, diffusionV, earlyV, lowCutV, highCutV, bassMultV, dampingV, trebleMultV,
                       modDepthV, modRateV, widthV, duckV, duckReleaseV, echoTimeV, echoFeedbackV, echoLevelV, freezeV, outputV;
    CachedValue<int> modeV, predelaySyncV, echoSyncV;
    CachedValue<bool> echoBounceV, cleanTailV;
    CachedValue<float> toneV;                 // the TONE macro (0 dark .. 1 bright), only for the knob's position
    CachedValue<bool> gateOnV;
    CachedValue<int> gateNoteV;
    CachedValue<String> gateLevelsV;          // 8 levels, "1 0.35 1 ..."
    CachedValue<float> gateAttackV, gateReleaseV, gateDepthV;
    std::array<float, 8> gateLevels { 1.0f, 0.35f, 1.0f, 0.6f, 1.0f, 0.0f, 0.8f, 0.35f };   // parsed (message thread)
    std::atomic<int> gateStepNow { 0 };
    void setGateLevel (int i, float v)
    {
        gateLevels[(size_t) jlimit (0, 7, i)] = jlimit (0.0f, 1.0f, v);
        StringArray t; for (auto x : gateLevels) t.add (String (x, 2));
        gateLevelsV = t.joinIntoString (" ");
    }
    void parseGateLevels()
    {
        auto t = StringArray::fromTokens (gateLevelsV.get(), " ", "");
        for (int i = 0; i < 8; ++i) gateLevels[(size_t) i] = i < t.size() ? jlimit (0.0f, 1.0f, t[i].getFloatValue()) : 1.0f;
    }

    //==========================================================================
    // the macros of the main page: SPACE (size, decay, diffusion, early - shaped for the character) and TONE
    // (high cut, damping, treble decay); they write the real parameters, so every one stays automatable
    static void decayRange (int mode, float& lo, float& hi)
    {
        const float r[][2] = { { 0.25f, 1.6f }, { 0.5f, 3.0f }, { 1.0f, 7.0f }, { 0.6f, 4.5f }, { 0.8f, 6.0f }, { 2.5f, 20.0f }, { 2.0f, 15.0f } };
        lo = r[jlimit (0, 6, mode)][0]; hi = r[jlimit (0, 6, mode)][1];
    }
    float spaceMacro() const
    {
        float lo, hi; decayRange (modeV.get(), lo, hi);
        return jlimit (0.0f, 1.0f, std::log (jmax (lo, decay->getCurrentValue()) / lo) / std::log (hi / lo));
    }
    void setSpace (float v)
    {
        v = jlimit (0.0f, 1.0f, v);
        float lo, hi; decayRange (modeV.get(), lo, hi);
        decay->setParameter (lo * std::pow (hi / lo, v), sendNotification);
        size->setParameter (0.15f + 0.85f * v, sendNotification);
        diffusion->setParameter (0.65f + 0.3f * v, sendNotification);
        early->setParameter (jlimit (0.0f, 1.0f, 0.7f - 0.5f * v), sendNotification);
    }
    void setTone (float v)
    {
        v = jlimit (0.0f, 1.0f, v);
        toneV = v;
        // around the character's measured voicing: neutral = as measured, Dark / Airy about 1.2 octaves either way
        const auto vo = MaxVerb::voicingOf (modeV.get());
        const float k = (v - 0.5f) * 2.0f;
        highCut->setParameter (jlimit (2500.0f, 20000.0f, vo.highCut * std::pow (2.0f, 1.2f * k)), sendNotification);
        damping->setParameter (jlimit (1000.0f, 14000.0f, vo.damping * std::pow (2.0f, k)), sendNotification);
        trebleMult->setParameter (jlimit (0.12f, 1.0f, vo.treble * std::pow (1.7f, k)), sendNotification);
    }
    static String toneName (float v) { return v < 0.2f ? "Dark" : v < 0.42f ? "Warm" : v < 0.62f ? "Neutral" : v < 0.82f ? "Bright" : "Airy"; }
    void setMode (int m)
    {
        const float sp = spaceMacro();
        modeV = jlimit (0, MaxVerb::numModes - 1, m);
        setSpace (sp);                      // the same place on the SPACE knob, in the new character's range
        bassMult->setParameter (MaxVerb::voicingOf (modeV.get()).bass, sendNotification);
        setTone (toneV.get());              // the character's measured voicing, at the same TONE position
    }
    std::atomic<float> tailNow { 0 }, duckNow { 0 }, outPeak { 0 };

    // presets: name, mode, then mix, predelay, size, decay, diffusion, early, lowCut, highCut, bass, damping, treble, modDepth, modRate, width, duck
    struct Preset { const char* name; int mode; float v[15]; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Vocal Plate",       MaxVerb::plate,   { 0.22f, 25, 0.5f, 1.8f, 0.9f, 0.1f, 150, 12000, 1.0f, 7000, 0.55f, 0.35f, 0.5f, 1.1f, -8 } },
            { "Vocal Hall Duck",   MaxVerb::hall,    { 0.30f, 40, 0.7f, 2.8f, 0.8f, 0.4f, 180, 11000, 1.1f, 6000, 0.5f, 0.4f, 0.4f, 1.2f, -12 } },
            { "Small Room",        MaxVerb::room,    { 0.20f, 5, 0.3f, 0.6f, 0.7f, 0.7f, 100, 14000, 1.0f, 8000, 0.6f, 0.2f, 0.6f, 1.0f, 0 } },
            { "Drum Chamber",      MaxVerb::chamber, { 0.18f, 8, 0.45f, 1.2f, 0.8f, 0.6f, 200, 12000, 0.9f, 7000, 0.5f, 0.25f, 0.5f, 1.0f, 0 } },
            { "Church Ambience",   MaxVerb::hall,    { 0.35f, 30, 0.95f, 5.5f, 0.85f, 0.35f, 90, 10000, 1.4f, 4500, 0.45f, 0.35f, 0.3f, 1.2f, 0 } },
            { "80s Vintage",       MaxVerb::vintage, { 0.28f, 20, 0.6f, 2.4f, 0.85f, 0.4f, 150, 8000, 1.2f, 5000, 0.5f, 0.6f, 0.9f, 1.1f, 0 } },
            { "Cosmic Pad",        MaxVerb::cosmic,  { 0.45f, 60, 1.0f, 12.0f, 0.9f, 0.2f, 120, 12000, 1.2f, 5000, 0.6f, 0.8f, 0.25f, 1.4f, 0 } },
            { "Snare Plate",       MaxVerb::plate,   { 0.20f, 5, 0.4f, 1.4f, 0.95f, 0.0f, 250, 13000, 0.9f, 8000, 0.6f, 0.2f, 0.7f, 1.0f, 0 } },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        edit.getUndoManager().beginNewTransaction (String ("Max Verb Preset: ") + p.name);
        modeV = p.mode;
        te::AutomatableParameter* prm[] = { mix.get(), predelay.get(), size.get(), decay.get(), diffusion.get(), early.get(), lowCut.get(), highCut.get(),
                                            bassMult.get(), damping.get(), trebleMult.get(), modDepth.get(), modRate.get(), width.get(), duck.get() };
        for (int k = 0; k < 15; ++k) prm[k]->setParameter (p.v[k], sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
    }

private:
    MaxVerb::Core core;
    double sampleRate = 44100.0;
    std::atomic<double> bpmNow { 120.0 };

    // the tempo for synced pre-delay / echo, read on the message thread
    void timerCallback() override
    {
        auto& tr = edit.getTransport();
        bpmNow = edit.tempoSequence.getTempoAt (tr.getPosition()).getBpm();
        parseGateLevels();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxVerbPlugin)
};
inline const char* MaxVerbPlugin::xmlTypeName = "MaxVerb";


//==============================================================================
// The Max Verb window: few controls, a big result. The character on the left (its colour runs through the window),
// one big SPACE knob (size + decay + density, shaped for the character), TONE and MIX; DUCK, PRE-DELAY, WIDTH and the
// output on the right; Freeze, Clean Tail, Echo and the full set of controls (Advanced) along the bottom.
class MaxVerbEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxVerbEditor (MaxVerbPlugin& p) : plugin (p)
    {
        setSize (964, 564);
        constrainer.setMinimumSize (900, 540);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    static Colour modeColour (int m)
    {
        const uint32 c[] = { 0xffffd23f, 0xffff9a4a, 0xff38b6ff, 0xffdcdce2, 0xffff5a6e, 0xff9b7bff, 0xff7ef0d8 };
        return Colour (c[(size_t) jlimit (0, 6, m)]);
    }
    static const char* modeHint (int m) { const char* h[] = { "tight, close", "warm, round", "big, smooth", "bright, dense", "80s, chorused", "huge, moving", "octave up, glow" }; return h[jlimit (0, 6, m)]; }

    bool showAdvanced = false;

    void resized() override
    {
        auto r = getLocalBounds();
        top = r.removeFromTop (52);
        auto t = top.reduced (18, 11).toFloat();
        prevB = t.removeFromLeft (28); t.removeFromLeft (8);
        presetB = t.removeFromLeft (180); t.removeFromLeft (8);
        nextB = t.removeFromLeft (28);
        powerB = t.removeFromRight (28); t.removeFromRight (8);
        redoB = t.removeFromRight (28); t.removeFromRight (8);
        undoB = t.removeFromRight (28); t.removeFromRight (8);
        abB = t.removeFromRight (40);
        auto body = r.withTrimmedTop (18).reduced (18, 0).withTrimmedBottom (18);
        auto left = body.removeFromLeft (168).toFloat();
        auto right = body.removeFromRight (168).toFloat();
        body.removeFromLeft (18); body.removeFromRight (18);
        modeRects.clear();
        const float ch = (left.getHeight() - 7.0f * 6) / 7.0f;
        for (int m = 0; m < MaxVerb::numModes; ++m) { modeRects.add (left.removeFromTop (ch)); left.removeFromTop (7.0f); }
        const float rh = (right.getHeight() - 8.0f * 3) / 4.3f;
        duckCard = right.removeFromTop (rh); right.removeFromTop (8);
        preCard = right.removeFromTop (rh); right.removeFromTop (8);
        widthCard = right.removeFromTop (rh); right.removeFromTop (8);
        outCard = right;
        auto bottom = body.removeFromBottom (44).toFloat();
        const float bw = (bottom.getWidth() - 8.0f * 4) / 5.0f;
        freezeB = bottom.removeFromLeft (bw); bottom.removeFromLeft (8);
        cleanB = bottom.removeFromLeft (bw); bottom.removeFromLeft (8);
        echoB = bottom.removeFromLeft (bw); bottom.removeFromLeft (8);
        gateB = bottom.removeFromLeft (bw); bottom.removeFromLeft (8);
        advB = bottom;
        centre = body.withTrimmedBottom (14).toFloat();
        fullCentre = centre;
        // Gate on: its panel takes the lower part of the middle, the knobs move up
        gatePanel = {};
        if (plugin.gateOnV.get() && ! showAdvanced)
        {
            gatePanel = centre.removeFromBottom (122.0f);
            centre.removeFromBottom (10.0f);
        }
        const float big = jmin (centre.getWidth() * 0.24f, centre.getHeight() * (gatePanel.isEmpty() ? 0.29f : 0.33f));
        spaceC = { centre.getCentreX(), centre.getY() + centre.getHeight() * 0.38f };
        spaceR = big;
        toneC = { centre.getX() + centre.getWidth() * 0.11f + 10.0f, centre.getY() + centre.getHeight() * 0.74f };
        mixC = { centre.getRight() - centre.getWidth() * 0.11f - 10.0f, toneC.y };
        smallR = big * 0.36f;
        // the advanced page: every control as a small knob, in the middle
        advKnobs.clear();
        auto ar = fullCentre.reduced (8, 4);
        struct K { const char* l; te::AutomatableParameter* p; };
        const K ks[] = { { "SIZE", plugin.size.get() }, { "DECAY", plugin.decay.get() }, { "DIFFUSION", plugin.diffusion.get() }, { "EARLY", plugin.early.get() },
                         { "LOW CUT", plugin.lowCut.get() }, { "HIGH CUT", plugin.highCut.get() }, { "BASS", plugin.bassMult.get() }, { "TREBLE", plugin.trebleMult.get() },
                         { "DAMP FREQ", plugin.damping.get() }, { "MOD DEPTH", plugin.modDepth.get() }, { "MOD RATE", plugin.modRate.get() }, { "DUCK REL.", plugin.duckRelease.get() },
                         { "ECHO TIME", plugin.echoTime.get() }, { "ECHO FB", plugin.echoFeedback.get() }, { "ECHO LEVEL", plugin.echoLevel.get() }, { "OUTPUT", plugin.output.get() } };
        const float cw = ar.getWidth() / 4.0f, rowH = ar.getHeight() / 4.0f;
        for (int i = 0; i < 16; ++i)
        {
            auto cell = Rectangle<float> (ar.getX() + cw * (float) (i % 4), ar.getY() + rowH * (float) (i / 4), cw, rowH);
            const float kw = jmin (cell.getWidth() - 30.0f, cell.getHeight() - 36.0f, 64.0f);
            advKnobs.push_back ({ cell.withSizeKeepingCentre (kw, kw + 32.0f), ks[i].l, ks[i].p });
        }
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        const auto st = plugin.settings();
        const auto mc = shownColour.started ? shownColour.c : modeColour (st.mode);     // eases to the new character's colour
        g.fillAll (bg);
        // the character's light behind the centre, a little white from the top left
        g.setGradientFill (ColourGradient (mc.withAlpha (0.11f), spaceC.x, spaceC.y, mc.withAlpha (0.0f), spaceC.x + spaceR * 2.4f, spaceC.y, true));
        g.fillRect (getLocalBounds());
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.04f), getWidth() * 0.18f, -40.0f, Colours::transparentWhite, getWidth() * 0.18f, 360.0f, true));
        g.fillRect (getLocalBounds());

        // ---- top bar
        g.setColour (Colour (line)); g.fillRect (top.withTop (top.getBottom() - 1));
        iconButton (g, prevB, Icon::prev, false, mc, hoverOf (prevB)); iconButton (g, nextB, Icon::next, false, mc, hoverOf (nextB));
        cardFill (g, presetB, 10.0f, Colour (0x0affffff));
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetB.reduced (12, 0), Justification::centredLeft, true);
        g.setColour (dim); g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")), presetB.reduced (10, 0), Justification::centredRight);
        {
            const String title ("MAX VERB");
            auto f = caps (13.0f, 0.32f);
            const float w = (float) GlyphArrangement::getStringWidth (f, title);
            auto tr = top.toFloat();
            auto tb = Rectangle<float> (tr.getCentreX() - w * 0.5f + 10.0f, tr.getY(), w + 10.0f, tr.getHeight());
            g.setColour (mc); g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ tb.getX() - 14.0f, tr.getCentreY() }));
            g.setColour (Colour (0xffd6d6da)); g.setFont (f); g.drawText (title, tb, Justification::centredLeft, false);
        }
        icon (g, abB, (int) plugin.state.getProperty ("abSlot", 0) == 0 ? "A|b" : "a|B");
        iconButton (g, undoB, Icon::undo, false, mc, hoverOf (undoB));
        iconButton (g, redoB, Icon::redo, false, mc, hoverOf (redoB));
        iconButton (g, powerB, Icon::power, plugin.isEnabled(), mc, hoverOf (powerB));

        // ---- characters
        for (int m = 0; m < MaxVerb::numModes; ++m)
        {
            auto r = modeRects[m];
            const bool on = m == st.mode;
            const auto c = modeColour (m);
            if (on)
            {
                g.setGradientFill (ColourGradient (c.withAlpha (0.14f), 0, r.getY(), c.withAlpha (0.05f), 0, r.getBottom(), false));
                g.fillRoundedRectangle (r, 13.0f);
                g.setColour (c.withAlpha (0.45f)); g.drawRoundedRectangle (r.reduced (0.5f), 13.0f, 1.0f);
            }
            else cardFill (g, r, 13.0f, Colour (card).brighter (0.06f * hoverOf (r)));
            auto in = r.reduced (12, 0);
            auto dot = in.removeFromLeft (9).withSizeKeepingCentre (9, 9);
            if (on) { g.setColour (c.withAlpha (0.35f)); g.fillEllipse (dot.expanded (4)); }
            g.setColour (c); g.fillEllipse (dot);
            in.removeFromLeft (10);
            auto nameR = in.withHeight (in.getHeight() * 0.5f).translated (0, in.getHeight() * 0.06f);
            g.setColour (on ? Colours::white : dim); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (MaxVerb::modeName (m), nameR, Justification::bottomLeft, false);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (modeHint (m), nameR.translated (0, nameR.getHeight()).withHeight (14), Justification::topLeft, false);
        }

        // ---- centre
        if (showAdvanced) paintAdvanced (g, mc);
        else
        {
            // the aura: a ribbon that drifts behind SPACE and swells with the tail (still while frozen)
            {
                Graphics::ScopedSaveState ss (g);
                const auto ar = Rectangle<float> (fullCentre.getX() + 6.0f, spaceC.y - spaceR * 0.8f, fullCentre.getWidth() - 12.0f, spaceR * 1.6f);
                g.reduceClipRegion (ar.toNearestInt());
                aura (g, ar, mc, auraLevel.v, animT);
            }
            for (int i = 0; i < 4; ++i)
            {
                g.setColour (mc.withAlpha (0.09f - 0.02f * (float) i));
                g.drawEllipse (Rectangle<float> ((spaceR + 40 + 24 * i) * 2, (spaceR + 40 + 24 * i) * 2).withCentre (spaceC), 1.0f);
            }
            const float sp = spaceS.started ? spaceS.v : plugin.spaceMacro();
            bigKnob (g, spaceC, spaceR, sp, mc, spaceHover.v, spaceActive.v);
            g.setColour (text); g.setFont (FontOptions (UI::fs (spaceR * 0.36f), Font::plain));
            const String dv = st.freeze ? String (juce::CharPointer_UTF8 ("\xe2\x88\x9e")) : String (st.decay, st.decay < 10 ? 1 : 0) + " s";
            g.drawText (dv, Rectangle<float> (spaceR * 2, spaceR * 0.5f).withCentre (spaceC.translated (0, -spaceR * 0.06f)), Justification::centred, false);
            g.setColour (faint); g.setFont (caps (9.5f, 0.24f));
            g.drawText ("DECAY  " + String (juce::CharPointer_UTF8 ("\xc2\xb7")) + "  SIZE " + String (roundToInt (st.size * 100.0f)) + "%",
                        Rectangle<float> (spaceR * 2, 14).withCentre (spaceC.translated (0, spaceR * 0.26f)), Justification::centred, false);
            g.setColour (Colour (0xffd0d0d4)); g.setFont (caps (12.0f, 0.34f));
            g.drawText ("SPACE", Rectangle<float> (200, 16).withCentre (spaceC.translated (0, spaceR + 46)), Justification::centred, false);
            smallKnob (g, toneC, smallR, toneS.started ? toneS.v : plugin.toneV.get(), Colour (0xffe8e8ea), "TONE", MaxVerbPlugin::toneName (plugin.toneV.get()), toneHover.v, toneActive.v);
            smallKnob (g, mixC, smallR, mixS.started ? mixS.v : plugin.mix->getCurrentNormalisedValue(), Colour (0xffe8e8ea), "MIX", plugin.mix->getCurrentValueAsString(), mixHover.v, mixActive.v);
            // while a knob turns: its value in a small label above it
            if (bubbleAlpha.v > 0.01f)
            {
                const auto at = bubbleOn == 0 ? spaceC.translated (0, -spaceR - 34) : bubbleOn == 1 ? toneC.translated (0, -smallR - 26) : mixC.translated (0, -smallR - 26);
                const String bt = bubbleOn == 0 ? String (roundToInt (plugin.spaceMacro() * 100.0f)) + " %" : bubbleOn == 1 ? String (roundToInt (plugin.toneV.get() * 100.0f)) + " %" : plugin.mix->getCurrentValueAsString();
                bubble (g, at, bt, bubbleAlpha.v);
            }
            if (! gatePanel.isEmpty()) paintGate (g, mc);
        }

        // ---- right: duck, pre-delay, width, output
        {
            cardFill (g, duckCard, 14.0f);
            auto in = duckCard.reduced (14, 12);
            auto head = in.removeFromTop (14);
            g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("DUCKING", head, Justification::centredLeft, false);
            g.setColour (dim); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText ("now " + String (plugin.duckNow.load(), 1), head, Justification::centredRight, false);
            in.removeFromTop (6);
            // the amount in percent (100 % = the wet 30 dB down while the voice sings); the release follows the amount
            const float dd = st.duckDb, pct = jlimit (0.0f, 1.0f, -dd / 30.0f);
            g.setColour (pct > 0.005f ? text : dim); g.setFont (FontOptions (UI::fs (22.0f)));
            g.drawText (pct > 0.005f ? String (roundToInt (pct * 100.0f)) + " %" : String ("Off"), in.removeFromTop (28), Justification::centredLeft, false);
            in.removeFromTop (6);
            duckTrack = in.removeFromTop (6);
            g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (duckTrack, 3.0f);
            g.setGradientFill (ColourGradient (Colour (0xff2a2a2d), duckTrack.getX(), 0, mc, duckTrack.getRight(), 0, false));
            g.fillRoundedRectangle (duckTrack.withWidth (duckTrack.getWidth() * pct), 3.0f);
            const Point<float> th (duckTrack.getX() + duckTrack.getWidth() * pct, duckTrack.getCentreY());
            g.setColour (mc.withAlpha (0.35f)); g.fillEllipse (Rectangle<float> (24, 24).withCentre (th));
            g.setColour (text); g.fillEllipse (Rectangle<float> (17, 17).withCentre (th));
            in.removeFromTop (12);
            // how far it is down right now
            auto bar = in.removeFromTop (4);
            g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (bar, 2.0f);
            const float frac = dd < -0.05f ? jlimit (0.0f, 1.0f, plugin.duckNow.load() / dd) : 0.0f;
            g.setColour (mc.withAlpha (0.8f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac * pct), 2.0f);
        }
        {
            cardFill (g, preCard, 14.0f);
            auto in = preCard.reduced (14, 12);
            auto head = in.removeFromTop (14);
            const bool sync = plugin.predelaySyncV.get() > 0;
            g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("PRE-DELAY", head, Justification::centredLeft, false);
            syncB = head.removeFromRight (44);
            g.setColour (sync ? mc.brighter (0.6f) : faint); g.drawText (sync ? "SYNC" : "MS", syncB, Justification::centredRight, false);
            in.removeFromTop (8);
            preValue = in;
            g.setColour (text); g.setFont (FontOptions (UI::fs (24.0f)));
            g.drawText (sync ? MaxVerbPlugin::noteNames()[plugin.predelaySyncV.get()] : String (roundToInt (st.predelayMs)) + " ms", in.removeFromTop (30), Justification::centredLeft, false);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (sync ? String (roundToInt (st.predelayMs)) + " ms at " + String (roundToInt (plugin.bpm())) + " BPM" : String ("drag up / down"), in.removeFromTop (14), Justification::centredLeft, false);
        }
        {
            cardFill (g, widthCard, 14.0f);
            auto in = widthCard.reduced (14, 12);
            auto head = in.removeFromTop (14);
            g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("WIDTH", head, Justification::centredLeft, false);
            g.setColour (text); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (plugin.width->getCurrentValueAsString(), head, Justification::centredRight, false);
            in.removeFromTop (16);
            widthTrack = in.removeFromTop (6);
            const float f = plugin.width->getCurrentNormalisedValue();
            g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (widthTrack, 3.0f);
            g.setGradientFill (ColourGradient (Colour (0xff2a2a2d), widthTrack.getX(), 0, mc, widthTrack.getRight(), 0, false));
            g.fillRoundedRectangle (widthTrack.withWidth (widthTrack.getWidth() * f), 3.0f);
            const Point<float> th (widthTrack.getX() + widthTrack.getWidth() * f, widthTrack.getCentreY());
            g.setColour (mc.withAlpha (0.35f)); g.fillEllipse (Rectangle<float> (24, 24).withCentre (th));
            g.setColour (text); g.fillEllipse (Rectangle<float> (17, 17).withCentre (th));
            in.removeFromTop (10);
            g.setColour (faint); g.setFont (caps (8.5f, 0.14f));
            g.drawText ("MONO", in.removeFromTop (12), Justification::centredLeft, false);
            g.drawText ("WIDE", in.translated (0, -12).removeFromTop (12), Justification::centredRight, false);
        }
        {
            cardFill (g, outCard, 14.0f);
            auto in = outCard.reduced (14, 12);
            g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("OUTPUT", in.removeFromTop (14), Justification::centredLeft, false);
            in.removeFromTop (12);
            for (int c = 0; c < 2; ++c)
            {
                auto m = in.removeFromTop (6); in.removeFromTop (5);
                g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (m, 3.0f);
                const float db = Decibels::gainToDecibels (plugin.outPeak.load(), -60.0f);
                const float w = m.getWidth() * jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
                g.setGradientFill (ColourGradient (Colour (0xff4fe07a), m.getX(), 0, Colour (0xffffd23f), m.getX() + m.getWidth() * 0.8f, 0, false));
                g.fillRoundedRectangle (m.withWidth (w), 3.0f);
            }
            g.setColour (dim); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (plugin.output->getCurrentValueAsString(), in.removeFromTop (16), Justification::centredLeft, false);
        }

        // ---- bottom buttons
        toggle (g, freezeB, String (juce::CharPointer_UTF8 ("\xe2\x9d\x84  Freeze")), st.freeze, mc);
        toggle (g, cleanB, "Clean Tail", st.cleanTail, mc, true);
        {
            const bool on = st.echoLevel > 0.001f;
            toggle (g, echoB, "", on, mc);
            auto r = echoB.reduced (12, 0);
            const String chip = (plugin.echoSyncV.get() > 0 ? MaxVerbPlugin::noteNames()[plugin.echoSyncV.get()] : String (roundToInt (st.echoMs)) + " ms")
                                + (st.echoBounce ? String (juce::CharPointer_UTF8 (" \xc2\xb7 PP")) : String());
            const float cw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (10.0f)), chip) + 14.0f;
            const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f)), "Echo");
            auto content = Rectangle<float> (tw + 10.0f + cw, 22.0f).withCentre (r.getCentre());
            g.setColour (on ? text : dim); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText ("Echo", content.removeFromLeft (tw), Justification::centredLeft, false);
            content.removeFromLeft (10);
            echoChip = content;
            g.setColour (on ? mc.withAlpha (0.18f) : Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (echoChip, 6.0f);
            g.setColour (on ? mc.withAlpha (0.45f) : Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (echoChip.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (on ? Colours::white : dim); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (chip, echoChip, Justification::centred, false);
        }
        {
            const bool on = plugin.gateOnV.get();
            toggle (g, gateB, "", on, mc);
            const String chip = MaxVerbPlugin::noteNames()[jlimit (1, 13, plugin.gateNoteV.get())] + String (juce::CharPointer_UTF8 (" \xc2\xb7 8"));
            const float cw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (10.0f)), chip) + 14.0f;
            const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f)), "Gate");
            auto content = Rectangle<float> (tw + 10.0f + cw, 22.0f).withCentre (gateB.getCentre());
            g.setColour (on ? text : dim); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText ("Gate", content.removeFromLeft (tw), Justification::centredLeft, false);
            content.removeFromLeft (10);
            gateChip = content;
            g.setColour (on ? mc.withAlpha (0.18f) : Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (gateChip, 6.0f);
            g.setColour (on ? mc.withAlpha (0.45f) : Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (gateChip.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (on ? Colours::white : dim); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (chip, gateChip, Justification::centred, false);
        }
        toggle (g, advB, String ("Advanced ") + (showAdvanced ? String (juce::CharPointer_UTF8 ("\xe2\x96\xb4")) : String (juce::CharPointer_UTF8 ("\xe2\x96\xbe"))), showAdvanced, Colours::white);
    }

    //==========================================================================
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        if (prevB.contains (pos) || nextB.contains (pos))
        {
            const int n = (int) MaxVerbPlugin::presets().size();
            int i = (int) plugin.state.getProperty ("presetIndex", -1);
            i = ((i < 0 ? 0 : i) + (prevB.contains (pos) ? n - 1 : 1)) % n;
            plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); repaint(); return;
        }
        if (presetB.contains (pos))
        {
            PopupMenu m;
            const auto& ps = MaxVerbPlugin::presets();
            for (int i = 0; i < (int) ps.size(); ++i) m.addItem (ps[(size_t) i].name, [this, i] { plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (abB.contains (pos)) { switchAB(); repaint(); return; }
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        for (int m = 0; m < modeRects.size(); ++m)
            if (modeRects[m].contains (pos)) { um.beginNewTransaction ("Max Verb Character"); plugin.setMode (m); repaint(); return; }
        if (duckCard.contains (pos)) { um.beginNewTransaction ("Max Verb Ducking"); drag.what = Drag::duck; plugin.duck->parameterChangeGestureBegin(); setDuckFrom (pos.x); return; }
        if (syncB.contains (pos)) { um.beginNewTransaction ("Max Verb Pre-Delay Sync"); plugin.predelaySyncV = plugin.predelaySyncV.get() > 0 ? 0 : 4; repaint(); return; }
        if (freezeB.contains (pos)) { um.beginNewTransaction ("Max Verb Freeze"); plugin.freeze->setParameter (plugin.freeze->getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); repaint(); return; }
        if (cleanB.contains (pos)) { um.beginNewTransaction ("Max Verb Clean Tail"); plugin.cleanTailV = ! plugin.cleanTailV.get(); repaint(); return; }
        if (echoChip.contains (pos)) { showEchoMenu(); return; }
        if (echoB.contains (pos))
        {
            um.beginNewTransaction ("Max Verb Echo");
            const bool on = plugin.echoLevel->getCurrentValue() > 0.001f;
            plugin.echoLevel->setParameter (on ? 0.0f : 0.3f, sendNotification);
            if (! on && plugin.echoSyncV.get() == 0) plugin.echoSyncV = 7;
            repaint(); return;
        }
        if (gateChip.contains (pos)) { showGateMenu(); return; }
        if (gateB.contains (pos))
        {
            um.beginNewTransaction ("Max Verb Gate");
            plugin.gateOnV = ! plugin.gateOnV.get();
            resized(); repaint(); return;
        }
        if (advB.contains (pos)) { showAdvanced = ! showAdvanced; resized(); repaint(); return; }
        // the gate panel
        if (! gatePanel.isEmpty() && gatePanel.contains (pos))
        {
            if (gateRandomB.contains (pos))
            {
                um.beginNewTransaction ("Max Verb Gate Random");
                Random rnd;
                for (int i = 0; i < 8; ++i) { const float r = rnd.nextFloat(); plugin.setGateLevel (i, r < 0.2f ? 0.0f : r < 0.45f ? 0.35f : r < 0.65f ? 0.6f : 1.0f); }
                plugin.setGateLevel (0, 1.0f);          // the downbeat stays
                repaint(); return;
            }
            for (int i = 0; i < gateStepRects.size(); ++i)
                if (gateStepRects[i].expanded (3, 0).contains (pos))
                {
                    um.beginNewTransaction ("Max Verb Gate Step");
                    drag.what = Drag::gate; setGateStepFrom (pos); return;
                }
            for (int i = 0; i < gateRateRects.size(); ++i)
                if (gateRateRects[i].contains (pos))
                {
                    um.beginNewTransaction ("Max Verb Gate Rate");
                    const int note = plugin.gateNoteV.get();
                    const int base = note == 10 || note == 9 || note == 11 ? 0 : note == 7 || note == 6 || note == 8 ? 1 : note == 4 || note == 3 || note == 5 ? 2 : 3;
                    const bool trip = note == 9 || note == 6 || note == 3, dot = note == 11 || note == 8 || note == 5;
                    const int straight[] = { 10, 7, 4, 2 }, triplet[] = { 9, 6, 3, 3 }, dotted[] = { 11, 8, 5, 5 };
                    if (i < 4) plugin.gateNoteV = trip ? triplet[i] : dot ? dotted[i] : straight[i];
                    else if (i == 4) plugin.gateNoteV = trip ? straight[base] : triplet[base];
                    else plugin.gateNoteV = dot ? straight[base] : dotted[base];
                    repaint(); return;
                }
            for (int i = 0; i < gateValueRects.size(); ++i)
                if (gateValueRects[i].contains (pos))
                {
                    um.beginNewTransaction ("Max Verb Gate");
                    drag.what = Drag::gateValue; drag.startNote = i; drag.startY = pos.y;
                    drag.start = i == 0 ? plugin.gateAttackV.get() : i == 1 ? plugin.gateReleaseV.get() : plugin.gateDepthV.get();
                    return;
                }
            return;
        }
        um.beginNewTransaction ("Max Verb");
        drag.startY = pos.y; drag.startX = pos.x;
        if (showAdvanced)
        {
            for (auto& k : advKnobs)
                if (k.area.withHeight (k.area.getWidth()).contains (pos))
                { drag.what = Drag::param; drag.p = k.param; drag.start = k.param->getCurrentNormalisedValue(); k.param->parameterChangeGestureBegin(); return; }
        }
        else
        {
            if (pos.getDistanceFrom (spaceC) < spaceR + 14) { drag.what = Drag::space; drag.start = plugin.spaceMacro(); return; }
            if (pos.getDistanceFrom (toneC) < smallR + 12) { drag.what = Drag::tone; drag.start = plugin.toneV.get(); return; }
            if (pos.getDistanceFrom (mixC) < smallR + 12) { drag.what = Drag::param; drag.p = plugin.mix.get(); drag.start = plugin.mix->getCurrentNormalisedValue(); drag.p->parameterChangeGestureBegin(); return; }
        }
        if (preValue.contains (pos)) { drag.what = Drag::pre; drag.start = plugin.predelay->getCurrentNormalisedValue(); drag.startNote = plugin.predelaySyncV.get(); return; }
        if (widthCard.contains (pos)) { drag.what = Drag::width; setWidthFrom (pos.x); return; }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        const float dy = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f);
        switch (drag.what)
        {
            case Drag::space: plugin.setSpace (drag.start + dy); break;
            case Drag::tone:  plugin.setTone (drag.start + dy); break;
            case Drag::param: if (drag.p) drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + dy), sendNotification); break;
            case Drag::pre:
                if (drag.startNote > 0) plugin.predelaySyncV = jlimit (1, 13, drag.startNote + (int) std::round (dy * 13.0f));
                else plugin.predelay->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + dy), sendNotification);
                break;
            case Drag::width: setWidthFrom (e.position.x); break;
            case Drag::duck:  setDuckFrom (e.position.x); break;
            case Drag::gate:  setGateStepFrom (e.position); break;
            case Drag::gateValue:
            {
                const float d = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.2f : 1.0f);
                if (drag.startNote == 0) plugin.gateAttackV = jlimit (0.2f, 50.0f, drag.start * std::pow (1.02f, d));
                else if (drag.startNote == 1) plugin.gateReleaseV = jlimit (5.0f, 500.0f, drag.start * std::pow (1.02f, d));
                else plugin.gateDepthV = jlimit (0.0f, 1.0f, drag.start + d * 0.005f);
                break;
            }
            default: return;
        }
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (drag.what == Drag::param && drag.p) drag.p->parameterChangeGestureEnd();
        if (drag.what == Drag::duck) plugin.duck->parameterChangeGestureEnd();
        drag = {};
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto& um = plugin.edit.getUndoManager();
        um.beginNewTransaction ("Max Verb Default");
        const auto pos = e.position;
        if (! showAdvanced && pos.getDistanceFrom (spaceC) < spaceR + 14) { plugin.setSpace (0.5f); repaint(); return; }
        if (! showAdvanced && pos.getDistanceFrom (toneC) < smallR + 12) { plugin.setTone (0.5f); repaint(); return; }
        auto reset = [] (te::AutomatableParameter* p) { if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification); };
        if (! showAdvanced && pos.getDistanceFrom (mixC) < smallR + 12) { reset (plugin.mix.get()); repaint(); return; }
        if (showAdvanced) for (auto& k : advKnobs) if (k.area.withHeight (k.area.getWidth()).contains (pos)) { reset (k.param); repaint(); return; }
        if (widthCard.contains (pos)) { reset (plugin.width.get()); repaint(); }
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        const auto pos = e.position;
        if (! showAdvanced && pos.getDistanceFrom (spaceC) < spaceR + 14) plugin.setSpace (plugin.spaceMacro() + step);
        else if (! showAdvanced && pos.getDistanceFrom (toneC) < smallR + 12) plugin.setTone (plugin.toneV.get() + step);
        else if (! showAdvanced && pos.getDistanceFrom (mixC) < smallR + 12) plugin.mix->setNormalisedParameter (jlimit (0.0f, 1.0f, plugin.mix->getCurrentNormalisedValue() + step), sendNotification);
        else if (showAdvanced) { for (auto& k : advKnobs) if (k.area.contains (pos)) k.param->setNormalisedParameter (jlimit (0.0f, 1.0f, k.param->getCurrentNormalisedValue() + step), sendNotification); }
        repaint();
    }

private:
    MaxVerbPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> top;
    // motion: the colour, the knobs and the aura ease; a value label shows while a knob turns
    MaxLook::SmoothColour shownColour;
    MaxLook::Smooth spaceS, toneS, mixS, auraLevel, bubbleAlpha, spaceHover, toneHover, mixHover, spaceActive, toneActive, mixActive;
    int bubbleOn = 0; double bubbleUntil = 0, animT = 0;
    float lastSpace = -1, lastTone = -1, lastMix = -1;
    Point<float> mousePos { -100, -100 };
    float hoverOf (Rectangle<float> r) const { return r.contains (mousePos) ? 1.0f : 0.0f; }
    // the gate panel
    Rectangle<float> gateB, gateChip, gatePanel, fullCentre, gateRandomB, gateRateBox;
    Array<Rectangle<float>> gateStepRects, gateRateRects, gateValueRects;
    Rectangle<float> prevB, nextB, presetB, abB, undoB, redoB, powerB, duckCard, preCard, widthCard, outCard, freezeB, cleanB, echoB, advB, centre,
                     syncB, preValue, widthTrack, echoChip;
    Array<Rectangle<float>> modeRects;
    Rectangle<float> duckTrack;
    Point<float> spaceC, toneC, mixC;
    float spaceR = 100, smallR = 34;
    struct AdvKnob { Rectangle<float> area; const char* label; te::AutomatableParameter* param; };
    std::vector<AdvKnob> advKnobs;
    struct Drag { enum What { none, space, tone, param, pre, width, duck, gate, gateValue } what = none; te::AutomatableParameter* p = nullptr; float startY = 0, startX = 0, start = 0; int startNote = 0; } drag;
    int64 lastHash = 0;

    void setGateStepFrom (Point<float> pos)
    {
        for (int i = 0; i < gateStepRects.size(); ++i)
        {
            auto r = gateStepRects[i];
            if (pos.x >= r.getX() - 4 && pos.x <= r.getRight() + 4)
            {
                float v = jlimit (0.0f, 1.0f, (r.getBottom() - pos.y) / r.getHeight());
                if (v < 0.06f) v = 0.0f; else if (v > 0.94f) v = 1.0f;
                plugin.setGateLevel (i, v);
            }
        }
        repaint();
    }
    void showGateMenu()
    {
        PopupMenu m;
        const auto& names = MaxVerbPlugin::noteNames();
        for (int i = 1; i < names.size(); ++i)
            m.addItem (names[i], true, plugin.gateNoteV.get() == i, [this, i]
            {
                plugin.edit.getUndoManager().beginNewTransaction ("Max Verb Gate Rate");
                plugin.gateNoteV = i;
                if (! plugin.gateOnV.get()) { plugin.gateOnV = true; resized(); }
                repaint();
            });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseExit (const MouseEvent&) override  { mousePos = { -100, -100 }; }

    // ducking from the slider: 0 .. 100 % (= 0 .. -30 dB), the release longer for more (200 .. 500 ms, so it breathes back)
    void setDuckFrom (float x)
    {
        if (duckTrack.getWidth() <= 0) return;
        const float pct = jlimit (0.0f, 1.0f, (x - duckTrack.getX()) / duckTrack.getWidth());
        plugin.duck->setParameter (-30.0f * pct, sendNotification);
        plugin.duckRelease->setParameter (200.0f + 300.0f * pct, sendNotification);
        repaint();
    }
    void setWidthFrom (float x)
    {
        if (widthTrack.getWidth() <= 0) return;
        plugin.width->setNormalisedParameter (jlimit (0.0f, 1.0f, (x - widthTrack.getX()) / widthTrack.getWidth()), sendNotification);
    }

    void switchAB()
    {
        const int cur = (int) plugin.state.getProperty ("abSlot", 0);
        auto snapshot = [this]
        {
            DynamicObject::Ptr o = new DynamicObject();
            for (int i = 0; i < plugin.state.getNumProperties(); ++i)
            {
                auto id = plugin.state.getPropertyName (i);
                if (id.toString().startsWith ("ab") || id.toString() == "presetName" || id.toString() == "presetIndex") continue;
                o->setProperty (id, plugin.state.getProperty (id));
            }
            return JSON::toString (var (o.get()), true);
        };
        plugin.state.setProperty (cur == 0 ? "abA" : "abB", snapshot(), nullptr);
        auto other = JSON::parse (plugin.state.getProperty (cur == 0 ? "abB" : "abA").toString());
        if (auto* obj = other.getDynamicObject())
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max Verb A / B");
            for (auto& nv : obj->getProperties()) plugin.state.setProperty (nv.name, nv.value, plugin.getUndoManager());
            for (auto p : plugin.getAutomatableParameters()) p->updateFromAttachedValue();
        }
        plugin.state.setProperty ("abSlot", cur == 0 ? 1 : 0, nullptr);
    }

    void showEchoMenu()
    {
        PopupMenu m, times;
        const auto& names = MaxVerbPlugin::noteNames();
        for (int i = 1; i < names.size(); ++i)
            times.addItem (names[i], true, plugin.echoSyncV.get() == i, [this, i]
            {
                plugin.edit.getUndoManager().beginNewTransaction ("Max Verb Echo Time");
                plugin.echoSyncV = i;
                if (plugin.echoLevel->getCurrentValue() < 0.001f) plugin.echoLevel->setParameter (0.3f, sendNotification);
                repaint();
            });
        m.addSubMenu ("Time", times);
        m.addItem ("Ping-Pong", true, plugin.echoBounceV.get(), [this] { plugin.edit.getUndoManager().beginNewTransaction ("Max Verb Ping-Pong"); plugin.echoBounceV = ! plugin.echoBounceV.get(); repaint(); });
        PopupMenu fb;
        for (int k : { 15, 30, 45, 60, 75 })
            fb.addItem (String (k) + " %", true, std::abs (plugin.echoFeedback->getCurrentValue() * 100.0f - (float) k) < 3.0f,
                        [this, k] { plugin.edit.getUndoManager().beginNewTransaction ("Max Verb Echo Feedback"); plugin.echoFeedback->setParameter (k / 100.0f, sendNotification); repaint(); });
        m.addSubMenu ("Feedback", fb);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void icon (Graphics& g, Rectangle<float> r, const String& glyph, bool lit = false)
    {
        MaxLook::cardFill (g, r, 9.0f, lit ? Colour (0x1affffff) : Colour (0x0affffff));
        if (lit) { g.setColour (Colours::white.withAlpha (0.3f)); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f); }
        g.setColour (lit ? Colours::white : MaxLook::dim); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (glyph, r, Justification::centred, false);
    }

    void toggle (Graphics& g, Rectangle<float> r, const String& t, bool on, Colour mc, bool dot = false)
    {
        MaxLook::cardFill (g, r, 12.0f, on ? mc.withAlpha (0.10f) : MaxLook::card.brighter (0.08f * hoverOf (r)));
        if (on) { g.setColour (mc.withAlpha (0.45f)); g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f); }
        if (t.isEmpty()) return;
        g.setFont (FontOptions (UI::fs (12.5f)));
        const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f)), t) + (dot ? 15.0f : 0.0f);
        auto c = Rectangle<float> (tw, r.getHeight()).withCentre (r.getCentre());
        if (dot)
        {
            auto d = c.removeFromLeft (7).withSizeKeepingCentre (7, 7);
            g.setColour (on ? mc : Colour (0xff2c2c2f)); g.fillEllipse (d);
            if (on) { g.setColour (mc.withAlpha (0.35f)); g.fillEllipse (d.expanded (3)); }
            c.removeFromLeft (8);
        }
        g.setColour (on ? Colours::white : MaxLook::dim);
        g.drawText (t, c, Justification::centredLeft, false);
    }

    // the big ring knob: ticks, a lit arc in the character's colour with a glow, a dark body, a short pointer at the rim
    void bigKnob (Graphics& g, Point<float> c, float r, float frac, Colour col, float hover = 0, float active = 0)
    {
        const float a0 = MathConstants<float>::pi * 1.25f, a1 = MathConstants<float>::pi * 2.75f, ang = a0 + (a1 - a0) * jlimit (0.0f, 1.0f, frac);
        auto at = [&] (float a, float rr) { return Point<float> (c.x + rr * std::sin (a), c.y - rr * std::cos (a)); };
        const float tw = jmax (6.0f, r * 0.09f);
        for (int k = 0; k <= 48; ++k)
        {
            const float a = a0 + (a1 - a0) * (float) k / 48.0f;
            g.setColour (a <= ang + 0.001f ? col : Colour (0xff2c2c2f));
            g.drawLine (Line<float> (at (a, r + tw * 0.9f), at (a, r + tw * (k % 4 == 0 ? 2.0f : 1.5f))), 1.6f);
        }
        Path track; track.addCentredArc (c.x, c.y, r, r, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff1e1e20)); g.strokePath (track, PathStrokeType (tw, PathStrokeType::curved, PathStrokeType::rounded));
        Path arc; arc.addCentredArc (c.x, c.y, r, r, 0.0f, a0, ang, true);
        g.setColour (col.withAlpha (0.18f + 0.08f * hover + 0.12f * active)); g.strokePath (arc, PathStrokeType (tw * (2.6f + 1.2f * active), PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (col.withAlpha (0.30f)); g.strokePath (arc, PathStrokeType (tw * 1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (col); g.strokePath (arc, PathStrokeType (tw, PathStrokeType::curved, PathStrokeType::rounded));
        const float br = r - tw * 2.2f;
        g.setGradientFill (ColourGradient (Colour (0xff2e2e32), c.x - br * 0.4f, c.y - br * 0.5f, Colour (0xff0c0c0d), c.x + br * 0.6f, c.y + br, true));
        g.fillEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c));
        g.setColour (Colours::white.withAlpha (0.10f)); g.drawEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c), 1.0f);
        g.setColour (Colours::white); g.drawLine (Line<float> (at (ang, br * 0.8f), at (ang, br * 0.94f)), jmax (2.5f, r * 0.03f));
        // the light at the end of the arc (bigger while turned)
        const float d = tw * (0.9f + 0.5f * active);
        if (frac > 0.005f)
        {
            g.setColour (col.withAlpha (0.35f + 0.3f * active)); g.fillEllipse (Rectangle<float> (d * 2.2f, d * 2.2f).withCentre (at (ang, r)));
            g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (d, d).withCentre (at (ang, r)));
        }
    }

    void smallKnob (Graphics& g, Point<float> c, float r, float frac, Colour col, const String& label, const String& value, float hover = 0, float active = 0)
    {
        MaxLook::knob (g, Rectangle<float> (r * 2 + 16, r * 2 + 16 + 34).withCentre (c.translated (0, 17)), label, value, frac, col, true, hover, active);
    }

    // the gate: 8 steps (drag a step up / down for its level), the rate, the edges (attack, release) and how deep it cuts
    void paintGate (Graphics& g, Colour mc)
    {
        using namespace MaxLook;
        auto r = gatePanel;
        g.setColour (card); g.fillRoundedRectangle (r, 16.0f);
        g.setColour (mc.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 16.0f, 1.0f);
        auto in = r.reduced (16, 10);
        auto head = in.removeFromTop (14);
        g.setColour (faint); g.setFont (caps (9.0f, 0.2f));
        g.drawText (String ("GATE  ") + String (juce::CharPointer_UTF8 ("\xc2\xb7")) + "  RHYTHM ON THE TAIL", head, Justification::centredLeft, false);
        gateRandomB = head.removeFromRight (84);
        g.setColour (mc.brighter (0.5f).withAlpha (0.6f + 0.4f * hoverOf (gateRandomB)));
        g.drawText ("RANDOM", gateRandomB.withTrimmedRight (18), Justification::centredRight, false);
        drawIcon (g, Icon::random, { gateRandomB.getRight() - 7.0f, gateRandomB.getCentreY() }, mc.brighter (0.5f), 0.75f);
        in.removeFromTop (8);
        auto steps = in.removeFromTop (54);
        gateStepRects.clear();
        const float sw = (steps.getWidth() - 7.0f * 7) / 8.0f;
        const int now = plugin.gateStepNow.load();
        for (int i = 0; i < 8; ++i)
        {
            auto sr = steps.removeFromLeft (sw); steps.removeFromLeft (7);
            gateStepRects.add (sr);
            g.setColour (Colour (0xff1b1b1e)); g.fillRoundedRectangle (sr, 6.0f);
            const float v = plugin.gateLevels[(size_t) i];
            auto fill = sr.withTop (sr.getBottom() - sr.getHeight() * v);
            const bool hot = i == now && plugin.isEnabled();
            if (hot) { g.setColour (mc.withAlpha (0.35f)); g.fillRoundedRectangle (sr.expanded (2), 8.0f); }
            g.setGradientFill (ColourGradient (mc.brighter (0.35f).withAlpha (hot ? 1.0f : 0.6f), 0, fill.getY(), mc.withAlpha (hot ? 1.0f : 0.5f), 0, fill.getBottom(), false));
            if (v > 0.01f) g.fillRoundedRectangle (fill, 6.0f);
        }
        in.removeFromTop (10);
        auto row = in.removeFromTop (24);
        const StringArray rates { "1/4", "1/8", "1/16", "1/32", "T", "D" };
        gateRateBox = row.removeFromLeft (jmin (220.0f, row.getWidth() * 0.42f));
        // rate: the note, plus triplet / dotted of it
        const int note = plugin.gateNoteV.get();
        const int base = note == 10 || note == 9 || note == 11 ? 0 : note == 7 || note == 6 || note == 8 ? 1 : note == 4 || note == 3 || note == 5 ? 2 : 3;
        const bool trip = note == 9 || note == 6 || note == 3, dot = note == 11 || note == 8 || note == 5;
        gateRateRects = segmented (g, gateRateBox, rates, base, mc);
        if (trip || dot)
        {
            auto tr = gateRateRects[trip ? 4 : 5];
            g.setColour (mc.withAlpha (0.13f)); g.fillRoundedRectangle (tr, 8.0f);
            g.setColour (text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold)); g.drawText (trip ? "T" : "D", tr, Justification::centred, false);
        }
        row.removeFromLeft (16);
        gateValueRects.clear();
        const String names[] = { "ATK", "REL", "DEPTH" };
        const String vals[] = { String (plugin.gateAttackV.get(), 1) + " ms", String (roundToInt (plugin.gateReleaseV.get())) + " ms", String (roundToInt (plugin.gateDepthV.get() * 100.0f)) + " %" };
        const float vw = row.getWidth() / 3.0f;
        for (int i = 0; i < 3; ++i)
        {
            auto vr = row.removeFromLeft (vw);
            gateValueRects.add (vr);
            if (hoverOf (vr) > 0) { g.setColour (Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (vr, 7.0f); }
            g.setColour (faint); g.setFont (caps (8.5f, 0.16f));
            g.drawText (names[i], vr.withTrimmedLeft (6), Justification::centredLeft, false);
            g.setColour (text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (vals[i], vr.withTrimmedRight (6), Justification::centredRight, false);
        }
    }

    void paintAdvanced (Graphics& g, Colour mc)
    {
        MaxLook::cardFill (g, fullCentre, 18.0f);
        for (auto& k : advKnobs)
        {
            String v = k.param->getCurrentValueAsString();
            float f = k.param->getCurrentNormalisedValue();
            if (k.param == plugin.echoTime.get() && plugin.echoSyncV.get() > 0) { v = MaxVerbPlugin::noteNames()[plugin.echoSyncV.get()]; f = plugin.echoSyncV.get() / 13.0f; }
            const bool main = k.param == plugin.size.get() || k.param == plugin.decay.get();
            MaxLook::knob (g, k.area, k.label, v, f, main ? mc : Colour (0xffc9c9cd));
        }
    }

    void timerCallback() override
    {
        // light motion at 30 frames a second: colour, knobs, aura, the value label; the aura holds still while frozen
        const bool frozen = plugin.freeze->getCurrentValue() > 0.5f;
        if (! frozen) animT += 1.0 / 30.0;
        shownColour.step (modeColour (plugin.modeV.get()), 0.2f);
        const float sp = plugin.spaceMacro(), tn = plugin.toneV.get(), mx = plugin.mix->getCurrentNormalisedValue();
        const double now = Time::getMillisecondCounterHiRes();
        auto touched = [&] (float& last, float v, int which) { if (last >= 0 && std::abs (last - v) > 1.0e-4f) { bubbleOn = which; bubbleUntil = now + 700.0; } last = v; };
        touched (lastSpace, sp, 0); touched (lastTone, tn, 1); touched (lastMix, mx, 2);
        spaceS.step (sp, drag.what == Drag::space ? 0.7f : 0.3f); toneS.step (tn, drag.what == Drag::tone ? 0.7f : 0.3f); mixS.step (mx, 0.5f);
        spaceHover.step (! showAdvanced && mousePos.getDistanceFrom (spaceC) < spaceR + 14 ? 1.0f : 0.0f, 0.3f);
        toneHover.step (! showAdvanced && mousePos.getDistanceFrom (toneC) < smallR + 12 ? 1.0f : 0.0f, 0.3f);
        mixHover.step (! showAdvanced && mousePos.getDistanceFrom (mixC) < smallR + 12 ? 1.0f : 0.0f, 0.3f);
        spaceActive.step (drag.what == Drag::space ? 1.0f : 0.0f, drag.what == Drag::space ? 0.4f : 0.12f);
        toneActive.step (drag.what == Drag::tone ? 1.0f : 0.0f, drag.what == Drag::tone ? 0.4f : 0.12f);
        const bool mixTurn = drag.what == Drag::param && drag.p == plugin.mix.get();
        mixActive.step (mixTurn ? 1.0f : 0.0f, mixTurn ? 0.4f : 0.12f);
        bubbleAlpha.step (now < bubbleUntil || drag.what == Drag::space || drag.what == Drag::tone ? 1.0f : 0.0f, 0.25f);
        const float tailDb = Decibels::gainToDecibels (plugin.tailNow.load(), -80.0f);
        auraLevel.step (plugin.isEnabled() ? jlimit (0.0f, 1.0f, (tailDb + 54.0f) / 42.0f) : 0.0f, 0.12f);
        repaint();
        plugin.outPeak = plugin.outPeak.load() * 0.85f;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxVerbPlugin::createEditor() { return std::make_unique<MaxVerbEditor> (*this); }
