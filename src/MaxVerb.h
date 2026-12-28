#pragma once
#include "Common.h"
#include "MaxLook.h"
#include "MaxModule.h"
#include "maxdsp/Finite.h"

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

    // (2026-12-26, plugins-22) a length that moves without a click: the old and the new place are read together and
    // crossfaded over 50 ms; one asked for meanwhile is taken when that is done
    struct Moving
    {
        float from = 0, to = 0, w = 1.0f, step = 0;
        void want (float v, float sampleRate, bool now)
        {
            if (now) { from = to = v; w = 1.0f; }
            else if (w >= 1.0f && v != to) { from = to; to = v; w = 0; step = 1.0f / (0.05f * sampleRate); }
        }
        bool moving() const { return w < 1.0f; }
        void next() { if (w < 1.0f) w = jmin (1.0f, w + step); }
    };
    // a value that glides (20 ms) and then stands exactly on its target
    struct Glide
    {
        float now = 0; void set (float v) { now = v; }
        inline float to (float v, float k) { if (now != v) { now += (v - now) * k; if (std::abs (v - now) < 1.0e-5f * (1.0f + std::abs (v))) now = v; } return now; }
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
            start = true;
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
            apply (start);
            // LOW CUT and HIGH CUT move in steps of 32 samples (they stepped per block)
            const float hc = jmin (cur.highCut, character.highCut);
            if (start) { hcNow = hc; lcNow = cur.lowCut; cuts(); }
            const double beat0 = cur.beatPos;
            for (int at = 0; at < n;)
            {
                int m = n - at;
                if (std::abs (hcNow / hc - 1.0f) > 1.0e-3f || std::abs (lcNow / cur.lowCut - 1.0f) > 1.0e-3f)
                {
                    m = jmin (m, 32); const float k = 1.0f - std::exp (-(float) m / (0.02f * sr));
                    hcNow *= std::pow (hc / hcNow, k); lcNow *= std::pow (cur.lowCut / lcNow, k); cuts();
                }
                else if (hcNow != hc || lcNow != cur.lowCut) { hcNow = hc; lcNow = cur.lowCut; cuts(); }
                float* c[2] = { ch[0] + at, nch > 1 ? ch[1] + at : nullptr };
                cur.beatPos = beat0 + (cur.beatsPerSample > 0 ? cur.beatsPerSample : 2.0 / sr) * at;
                run (c, nch, m); at += m;
            }
            cur.beatPos = beat0;
        }

    private:
        void cuts()
        {
            cutL[0].pass (lcNow, sr, true); cutR[0].pass (lcNow, sr, true);
            cutL[1].pass (hcNow, sr, false); cutR[1].pass (hcNow, sr, false);
        }
        void run (float* const* ch, int nch, int n)
        {
            const auto& s = cur;
            const bool stereoIn = nch > 1;
            float* L = ch[0]; float* R = stereoIn ? ch[1] : ch[0];
            const float mix = jlimit (0.0f, 1.0f, s.mix);
            // the wet level: each character brought to the input's level at 100 % wet (measured with steady white
            // noise at the default settings - sendlevel hook: before this the wet came out 5.8 - 10.7 dB under the
            // input, so a send had to be about 8 dB higher than in other hosts for the same amount of reverb)
            static constexpr float makeupDb[numModes] = { 5.77f, 7.40f, 8.94f, 7.41f, 8.73f, 10.74f, 10.40f };
            const float makeup = Decibels::decibelsToGain (makeupDb[jlimit (0, numModes - 1, s.mode)]);
            const float dryTo = std::cos (mix * MathConstants<float>::halfPi), wetTo = std::sin (mix * MathConstants<float>::halfPi) * makeup;
            const float outTo = Decibels::decibelsToGain (s.outputDb);
            const float erTo = s.early * character.erLevel * 1.4f, tailTo = (1.0f - 0.6f * s.early);
            const float diffTo = jlimit (0.0f, 0.82f, s.diffusion * character.diffusion * 0.82f);
            const float modTo = s.freeze ? 0.0f : s.modDepth * character.mod * 0.0016f * sr;     // up to ~1.6 ms (x mode); none while frozen (lossless)
            if (std::exchange (start, false))
            { gDry.set (dryTo); gWet.set (wetTo); gOut.set (outTo); gEr.set (erTo); gTail.set (tailTo); gDiff.set (diffTo); gMod.set (modTo); gDuck.set (s.duckDb); gWidth.set (s.width); gEcho.set (s.echoLevel); }
            const float gk = 1.0f - std::exp (-1.0f / (0.02f * sr));
            const float modInc = MathConstants<float>::twoPi * jmax (0.05f, s.modRate) / sr;
            const float duckA = 1.0f - std::exp (-1.0f / (0.004f * sr)), duckR = 1.0f - std::exp (-1.0f / (jmax (20.0f, s.duckRelease) * 0.001f * sr));
            const bool echoOn = (s.echoLevel > 0.001f || gEcho.now > 0.001f) && echoLen.to > 1.0f;
            const float grit = character.grit;
            const float essA = 1.0f - std::exp (-1.0f / (0.002f * sr)), essR2 = 1.0f - std::exp (-1.0f / (0.06f * sr));
            const float shimmerAmt = (s.mode == shimmer && ! s.freeze) ? 0.32f : 0.0f;
            const float gA = 1.0f - std::exp (-1.0f / (jmax (0.2f, s.gateAttackMs) * 0.001f * sr)), gR = 1.0f - std::exp (-1.0f / (jmax (1.0f, s.gateReleaseMs) * 0.001f * sr));
            const double bps = s.beatsPerSample > 0 ? s.beatsPerSample : 2.0 / sr;
            double e = 0;
            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R[i];
                const float dryG = gDry.to (dryTo, gk), wetG = gWet.to (wetTo, gk), outG = gOut.to (outTo, gk), erG = gEr.to (erTo, gk), tailG = gTail.to (tailTo, gk),
                            diff = gDiff.to (diffTo, gk), modDepthS = gMod.to (modTo, gk), duckDb = gDuck.to (s.duckDb, gk), widthNow = gWidth.to (s.width, gk), echoLevel = gEcho.to (s.echoLevel, gk);
                preLen.next(); echoLen.next();
                const bool geo = geoW < 1.0f; if (geo) geoW = jmin (1.0f, geoW + geoStep);
                // duck: follow the dry level
                const float lvl = jmax (std::abs (inL), std::abs (inR));
                duckEnv += (lvl - duckEnv) * (lvl > duckEnv ? duckA : duckR);
                // pre-delay
                pre.push (0.5f * (inL + inR) * (s.freeze ? 0.0f : 1.0f));
                // (2026-11-14, review AE8: no jump once per block) a pre-delay change crossfades from the old place to the new
                float x = pre.readInt ((int) preLen.to);
                if (preLen.moving()) x = x * preLen.w + pre.readInt ((int) preLen.from) * (1.0f - preLen.w);
                // echo (before the space), ping-pong when bouncing
                float exL = 0, exR = 0;
                if (echoOn)
                {
                    float dl = echoL.read (echoLen.to), dr = echoR.read (echoLen.to);
                    if (echoLen.moving()) { dl = dl * echoLen.w + echoL.read (echoLen.from) * (1.0f - echoLen.w); dr = dr * echoLen.w + echoR.read (echoLen.from) * (1.0f - echoLen.w); }
                    const float fb = jlimit (0.0f, 0.95f, s.echoFeedback);
                    if (s.echoBounce) { echoL.push (x + dr * fb); echoR.push (dl * fb); }
                    else              { echoL.push (x + dl * fb); echoR.push (x + dr * fb); }
                    exL = dl * echoLevel; exR = dr * echoLevel;
                    x += 0.5f * (exL + exR);
                }
                else { echoL.push (0); echoR.push (0); }
                // input diffusion: 4 all-passes
                for (int a = 0; a < 4; ++a)
                {
                    float d = ap[(size_t) a].readInt (apLen[a]);
                    if (geo) d = d * geoW + ap[(size_t) a].readInt (apWas[a]) * (1.0f - geoW);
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
                        float v = er.readInt (tapPos[t]) * tapGain[t];
                        if (geo) v = v * geoW + er.readInt (tapWas[t]) * tapGain[t] * (1.0f - geoW);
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
                    if (geo) o[k] = o[k] * geoW + lines[(size_t) k].read (lenWas[k] + m) * (1.0f - geoW);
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
                const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * widthNow;
                wl = mid + side; wr = mid - side;
                // duck
                float duck = 1.0f;
                if (duckDb < -0.05f)
                {
                    const float k = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (duckEnv, -100.0f) + 40.0f) / 30.0f);
                    duck = Decibels::decibelsToGain (duckDb * k);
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

        static constexpr int numTaps = 12;
        bool start = true; float hcNow = 14000.0f, lcNow = 80.0f;
        Glide gDry, gWet, gOut, gEr, gTail, gDiff, gMod, gDuck, gWidth, gEcho;
        Moving preLen, echoLen;
        float geoW = 1.0f, geoStep = 0, lenWas[numLines] {}; int apWas[4] {}, tapWas[numTaps] {};     // SPACE moving: the lengths it comes from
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
            auto t = target;
            if (! force && geoW < 1.0f) { t.size = cur.size; t.mode = cur.mode; }        // (the last move first)
            const bool geometry = force || t.mode != cur.mode || std::abs (t.size - cur.size) > 1.0e-4f;
            const bool decayChanged = geometry || t.freeze != cur.freeze || t.decay != cur.decay || t.bassMult != cur.bassMult || t.damping != cur.damping || t.trebleMult != cur.trebleMult;
            const bool toneChanged = force || t.lowCut != cur.lowCut || t.highCut != cur.highCut || t.mode != cur.mode;
            cur = t;
            if (geometry)
            {
                character = characterOf (cur.mode);
                for (int k = 0; k < numLines; ++k) lenWas[k] = len[k];
                for (int a = 0; a < 4; ++a) apWas[a] = apLen[a];
                for (int tp = 0; tp < numTaps; ++tp) tapWas[tp] = tapPos[tp];
                geoW = force ? 1.0f : 0.0f; geoStep = 1.0f / (0.05f * sr);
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
            }
            preSamples = jlimit (0, pre.mask - 4, (int) (cur.predelayMs * 0.001f * sr));
            preLen.want ((float) preSamples, sr, force); echoLen.want (cur.echoMs * 0.001f * sr, sr, force);
        }
    };
}

//==============================================================================
class MaxVerbPlugin : public te::Plugin, private Timer
{
public:
    static const char* getPluginName() { return "Max Verb"; }
    static const char* xmlTypeName;

    MaxVerbPlugin (te::PluginCreationInfo info) : Plugin (info), madeNew (info.isNewPlugin)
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

        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            // (2026-12-26, plugins-14) what is typed means what is shown: "25 %", "1.2 kHz", "1.5 s"
            const auto t = toS (r.start); std::function<float (const String&)> read = MaxType::number;
            if (String (id) == "duck") read = [] (const String& s) { return -30.0f * std::abs (MaxType::percent (s)); };
            else if (t.endsWith ("%")) read = MaxType::percent; else if (t.endsWith ("Hz")) read = MaxType::hertz; else if (t.endsWith ("ms")) read = MaxType::millis;
            else if (t == "Off") read = MaxType::steps (2, toS);
            p = addParam (id, name, r, toS, read);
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
        // (2026-11-14, review AE10) a new Max Verb on a return (send bus) is all wet: the dry signal already reaches the
        // mix from the sending tracks, so the 25 % default there added dry a second time. Only once, only when the
        // mix was never set (a saved project or a moved plug-in keeps its own mix).
        if (std::exchange (madeNew, false) && MessageManager::existsAndIsCurrentThread() && ! state.hasProperty ("mix"))
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (getOwnerTrack()))
                for (auto* p : t->pluginList)
                    if (dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr)
                    {
                        // (2026-11-21, seen in the engine check: the state said 100 % while the parameter - what is
                        // played - stayed at 25 % until the project was opened again; both are set now)
                        state.setProperty ("mix", 1.0f, nullptr);
                        mix->setParameter (1.0f, dontSendNotification);
                        break;
                    }
        }
        core.set (settings());
        core.prepare (info.sampleRate, jmax (512, info.blockSizeSamples));
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }
    bool madeNew = false;          // made just now (not loaded from a project): the bus default may apply once

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;                  // (long decaying tails: no slow denormal maths)
        // (2026-12-24) the tempo and the beat at the place that plays (it was the cursor's tempo, and seconds x tempo: wrong
        // after a tempo change, and a render differed from playback)
        const auto at = rc.editTime.getStart();
        auto& ts = edit.tempoSequence.getInternalSequence();        // (app9-1: the finished sequence only, no waiting on the audio thread)
        bpmNow = ts.getBpmAt (at);
        auto s = settings();
        s.playing = rc.isPlaying;
        const double bpb = bpm() / 60.0;
        s.beatPos = ts.toBeats (at).inBeats() * 4.0 / jmax (1, ts.getTimeSignatureAt (at).denominator);        // quarters
        s.beatsPerSample = bpb / jmax (1.0, sampleRate);
        core.set (s);
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        maxdsp::silenceBadSamples (ch, nch, rc.bufferNumSamples);            // (2026-12-26, app6-1)
        core.process (ch, nch, rc.bufferNumSamples);
        if (! maxdsp::goodOrSilent (ch, nch, rc.bufferNumSamples)) core.reset();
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
        MaxUndo::begin (*this, String ("Max Verb Preset: ") + p.name);
        modeV = p.mode;
        // (2026-12-26, plugins-21) a preset is the whole sound: what it does not name goes to its default
        for (auto* q : { freeze.get(), echoLevel.get(), output.get(), duckRelease.get(), echoTime.get(), echoFeedback.get() }) if (auto d = q->getDefaultValue()) q->setParameter (*d, sendNotification);
        gateOnV = false; cleanTailV = false; predelaySyncV = 0; toneV = 0.5f; echoSyncV = 0; echoBounceV = true;      // (app6-9: the echo, heard as soon as it is turned up)
        te::AutomatableParameter* prm[] = { mix.get(), predelay.get(), size.get(), decay.get(), diffusion.get(), early.get(), lowCut.get(), highCut.get(),
                                            bassMult.get(), damping.get(), trebleMult.get(), modDepth.get(), modRate.get(), width.get(), duck.get() };
        for (int k = 0; k < 15; ++k) prm[k]->setParameter (p.v[k], sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, getUndoManager());
        MaxPresets::mark (*this);
    }

private:
    MaxVerb::Core core;
    double sampleRate = 44100.0;
    std::atomic<double> bpmNow { 120.0 };

    // the tempo for synced pre-delay / echo, read on the message thread
    void timerCallback() override
    {
        if (! state.getRoot().hasType (te::IDs::EDIT)) return;       // (2026-12-26, app7-11: its song is gone)
        auto& tr = edit.getTransport();
        if (! edit.isRendering()) bpmNow = edit.tempoSequence.getTempoAt (tr.getPosition()).getBpm();
        parseGateLevels();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxVerbPlugin)
};
inline const char* MaxVerbPlugin::xmlTypeName = "MaxVerb";


//==============================================================================
// The Max Verb window in the module look (design/module_verb.png, approved 2026-11-07): Freeze / Clean (the tail),
// Echo / Gate (motion), the decay on the glass display (the gate's 8 steps when the gate is on), Tone, Mix, Space (big),
// Pre-delay, Width, the seven characters below. "More" shows every control as a small knob. Green accent.
class MaxVerbEditor : public MaxModule::Editor
{
public:
    explicit MaxVerbEditor (MaxVerbPlugin& p) : Editor (p, "Verb", Colour (0xff00d68f), 700, 392), plugin (p)
    {
        presetNames = [] { StringArray n; for (auto& q : MaxVerbPlugin::presets()) n.add (q.name); return n; };
        loadPreset = [this] (int i) { plugin.loadPreset (i); };
        auto main = [this] { return ! advanced; };
        auto adv = [this] { return advanced; };

        addButton ({ 452, 15, 72, 26 }, [this] { return String (advanced ? "Back" : "More"); }, [this] { return advanced; }, [this] { advanced = ! advanced; });
        addButton ({ 31, 71, 65, 33 }, [] { return String ("Freeze"); }, [this] { return plugin.freeze->getCurrentValue() > 0.5f; },
                   [this] { plugin.freeze->setParameter (plugin.freeze->getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); }).shown = main;
        addButton ({ 105, 71, 65, 33 }, [] { return String ("Clean"); }, [this] { return plugin.cleanTailV.get(); },
                   [this] { plugin.cleanTailV = ! plugin.cleanTailV.get(); }).shown = main;
        addButton (echoR, [] { return String ("Echo"); }, [this] { return plugin.echoLevel->getCurrentValue() > 0.001f; }, [this]
        {
            const bool on = plugin.echoLevel->getCurrentValue() > 0.001f;
            plugin.echoLevel->setParameter (on ? 0.0f : 0.3f, sendNotification);
            if (! on && plugin.echoSyncV.get() == 0) plugin.echoSyncV = 7;
        }).shown = main;
        addButton (gateR, [] { return String ("Gate"); }, [this] { return plugin.gateOnV.get(); }, [this] { plugin.gateOnV = ! plugin.gateOnV.get(); }).shown = main;

        // the main page
        auto& tone = addKnob (Rectangle<float> (52, 52).withCentre ({ 111, 215 }), nullptr, "Tone");
        tone.frac = [this] { return plugin.toneV.get(); };
        tone.setFrac = [this] (float v) { plugin.setTone (v); };
        tone.value = [this] { return MaxVerbPlugin::toneName (plugin.toneV.get()); };
        tone.shown = main;
        addKnob (Rectangle<float> (52, 52).withCentre ({ 197, 215 }), plugin.mix.get(), "Mix").shown = main;
        auto& space = addKnob (Rectangle<float> (88, 88).withCentre ({ 351, 215 }), nullptr, "Space", true);
        space.frac = [this] { return plugin.spaceMacro(); };
        space.setFrac = [this] (float v) { plugin.setSpace (v); };
        space.value = [this]
        {
            const float d = plugin.decay->getCurrentValue();
            return String (MaxVerb::modeName (plugin.modeV.get())) + MaxModule::u8 (" \xc2\xb7 ")
                 + (plugin.freeze->getCurrentValue() > 0.5f ? MaxModule::u8 ("\xe2\x88\x9e") : String (d, d < 10 ? 1 : 0) + " s");
        };
        space.typed = [this] (const String& t) { plugin.decay->setParameter (MaxType::number (t), sendNotification); };        // the decay, in seconds
        space.shown = main;
        auto& pre = addKnob (Rectangle<float> (52, 52).withCentre ({ 505, 215 }), plugin.predelay.get(), "Pre-delay");
        syncedKnob (pre, plugin.predelay.get(), plugin.predelaySyncV);
        pre.shown = main;
        addKnob (Rectangle<float> (52, 52).withCentre ({ 591, 215 }), plugin.width.get(), "Width").shown = main;

        // the "More" page: every control
        struct K { const char* l; te::AutomatableParameter* p; };
        const K ks[] = { { "Size", plugin.size.get() }, { "Decay", plugin.decay.get() }, { "Diffusion", plugin.diffusion.get() }, { "Early", plugin.early.get() },
                         { "Low cut", plugin.lowCut.get() }, { "High cut", plugin.highCut.get() }, { "Bass", plugin.bassMult.get() },
                         { "Treble", plugin.trebleMult.get() }, { "Damp freq", plugin.damping.get() }, { "Mod depth", plugin.modDepth.get() }, { "Mod rate", plugin.modRate.get() },
                         { "Duck", nullptr }, { "Duck rel.", plugin.duckRelease.get() }, { "Output", plugin.output.get() },
                         { "Echo time", plugin.echoTime.get() }, { "Echo fb", plugin.echoFeedback.get() }, { "Echo level", plugin.echoLevel.get() },
                         { "Gate atk", nullptr }, { "Gate rel", nullptr }, { "Gate depth", nullptr } };
        for (int i = 0; i < 20; ++i)
        {
            const int row = i < 7 ? 0 : i < 14 ? 1 : 2, col = i < 7 ? i : i < 14 ? i - 7 : i - 14, cols = row < 2 ? 7 : 6;
            const float cx = 350.0f + ((float) col - (float) (cols - 1) * 0.5f) * 96.0f, cy = 80.0f + 92.0f * (float) row;
            auto& k = addKnob (Rectangle<float> (30, 30).withCentre ({ cx, cy }), ks[i].p, ks[i].l);
            k.shown = adv;
            const String l (ks[i].l);
            if (l == "Duck")
            {
                k.param = plugin.duck.get();
                k.frac = [this] { return jlimit (0.0f, 1.0f, -plugin.duck->getCurrentValue() / 30.0f); };
                k.setFrac = [this] (float v) { plugin.duck->setParameter (-30.0f * v, sendNotification); };      // (2026-12-26, plugins-24: its release has its own knob)
                k.value = [this] { const float v = -plugin.duck->getCurrentValue() / 30.0f; return v > 0.005f ? String (roundToInt (v * 100.0f)) + " %" : String ("Off"); };
            }
            else if (l == "Echo time") syncedKnob (k, plugin.echoTime.get(), plugin.echoSyncV);
            else if (l == "Gate atk")
            {
                k.frac = [this] { return std::log (plugin.gateAttackV.get() / 0.2f) / std::log (250.0f); };
                k.setFrac = [this] (float v) { plugin.gateAttackV = 0.2f * std::pow (250.0f, v); };
                k.value = [this] { return String (plugin.gateAttackV.get(), 1) + " ms"; };
                k.reset = [this] { plugin.gateAttackV = 2.0f; }; k.typed = [this] (const String& t) { plugin.gateAttackV = jlimit (0.2f, 50.0f, MaxType::millis (t)); };
            }
            else if (l == "Gate rel")
            {
                k.frac = [this] { return std::log (plugin.gateReleaseV.get() / 5.0f) / std::log (100.0f); };
                k.setFrac = [this] (float v) { plugin.gateReleaseV = 5.0f * std::pow (100.0f, v); };
                k.value = [this] { return String (roundToInt (plugin.gateReleaseV.get())) + " ms"; };
                k.reset = [this] { plugin.gateReleaseV = 60.0f; }; k.typed = [this] (const String& t) { plugin.gateReleaseV = jlimit (5.0f, 500.0f, MaxType::millis (t)); };
            }
            else if (l == "Gate depth")
            {
                k.frac = [this] { return plugin.gateDepthV.get(); };
                k.setFrac = [this] (float v) { plugin.gateDepthV = v; };
                k.value = [this] { return String (roundToInt (plugin.gateDepthV.get() * 100.0f)) + " %"; };
                k.reset = [this] { plugin.gateDepthV = 1.0f; }; k.typed = [this] (const String& t) { plugin.gateDepthV = jlimit (0.0f, 1.0f, MaxType::percent (t)); };
            }
        }

        StringArray modes; for (int m = 0; m < MaxVerb::numModes; ++m) modes.add (String (MaxVerb::modeName (m)).toUpperCase());
        advanced = (bool) plugin.state.getProperty ("shotMore", false);      // screenshots only
        plugin.state.removeProperty ("shotMore", nullptr);
        addSegment ({ 41, 339, 619, 33 }, modes, [this] { return plugin.modeV.get(); }, [this] (int m) { if (m != plugin.modeV.get()) plugin.setMode (m); });
    }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        // the arrow side of Echo / Gate (or a right-click on them): their settings
        if (! advanced && (echoR.contains (pos) || gateR.contains (pos)))
        {
            const bool echo = echoR.contains (pos);
            if (e.mods.isPopupMenu() || pos.x > (echo ? echoR : gateR).getRight() - 20) { if (echo) showEchoMenu(); else showGateMenu(); return; }
        }
        if (e.mods.isPopupMenu() && ! advanced)
            if (auto* k = knobAt (pos); k != nullptr && k->label == "Pre-delay") { showSyncMenu (plugin.predelaySyncV, "Pre-Delay"); return; }
        if (e.mods.isPopupMenu() && advanced)
            if (auto* k = knobAt (pos); k != nullptr && k->label == "Echo time") { showSyncMenu (plugin.echoSyncV, "Echo Time"); return; }
        Editor::mouseDown (e);
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* k = knobAt (e.position))
        {
            if (k->label == "Space") { MaxUndo::begin (plugin, "Max Verb Default"); plugin.setSpace (0.5f); return; }
            if (k->label == "Tone")  { MaxUndo::begin (plugin, "Max Verb Default"); plugin.setTone (0.5f); return; }
        }
        Editor::mouseDoubleClick (e);
    }

private:
    MaxVerbPlugin& plugin;
    bool advanced = false;
    Rectangle<float> display { 201, 57, 299, 99 }, echoR { 531, 71, 65, 33 }, gateR { 605, 71, 65, 33 };
    Rectangle<float> liveArea() const override { return display.expanded (4.0f); }
    Rectangle<float> gateRateR, gateRandomR;
    Array<Rectangle<float>> gateSteps;
    bool draggingSteps = false;

    // a time knob that can follow the tempo: synced, it steps through the note values
    void syncedKnob (Knob& k, te::AutomatableParameter* p, CachedValue<int>& sync)
    {
        auto* s = &sync;
        k.frac = [p, s] { return s->get() > 0 ? (float) s->get() / 13.0f : p->getCurrentNormalisedValue(); };
        k.setFrac = [p, s] (float v) { if (s->get() > 0) *s = jlimit (1, 13, roundToInt (v * 13.0f)); else p->setNormalisedParameter (v, sendNotification); };
        k.value = [p, s] { return s->get() > 0 ? MaxVerbPlugin::noteNames()[s->get()] : p->getCurrentValueAsString(); };
        k.typed = [p, s] (const String& t) { if (const int i = MaxVerbPlugin::noteNames().indexOf (t.trim()); i > 0) *s = i; else { *s = 0; p->setParameter (MaxType::millis (t), sendNotification); } };
    }
    void showSyncMenu (CachedValue<int>& sync, const String& what)
    {
        PopupMenu m;
        auto* s = &sync;
        const auto& names = MaxVerbPlugin::noteNames();
        for (int i = 0; i < names.size(); ++i)
            m.addItem (i == 0 ? String ("Milliseconds") : names[i], true, s->get() == i,
                       [this, s, i, what] { MaxUndo::begin (plugin, "Max Verb " + what); *s = i; });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void showEchoMenu()
    {
        PopupMenu m, times, fb;
        const auto& names = MaxVerbPlugin::noteNames();
        for (int i = 1; i < names.size(); ++i)
            times.addItem (names[i], true, plugin.echoSyncV.get() == i, [this, i]
            {
                MaxUndo::begin (plugin, "Max Verb Echo Time");
                plugin.echoSyncV = i;
                if (plugin.echoLevel->getCurrentValue() < 0.001f) plugin.echoLevel->setParameter (0.3f, sendNotification);
            });
        m.addSubMenu ("Time", times);
        m.addItem ("Ping-Pong", true, plugin.echoBounceV.get(), [this] { MaxUndo::begin (plugin, "Max Verb Ping-Pong"); plugin.echoBounceV = ! plugin.echoBounceV.get(); });
        for (int k : { 15, 30, 45, 60, 75 })
            fb.addItem (String (k) + " %", true, std::abs (plugin.echoFeedback->getCurrentValue() * 100.0f - (float) k) < 3.0f,
                        [this, k] { MaxUndo::begin (plugin, "Max Verb Echo Feedback"); plugin.echoFeedback->setParameter ((float) k / 100.0f, sendNotification); });
        m.addSubMenu ("Feedback", fb);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void showGateMenu()
    {
        PopupMenu m;
        const auto& names = MaxVerbPlugin::noteNames();
        for (int i = 1; i < names.size(); ++i)
            m.addItem (names[i], true, plugin.gateNoteV.get() == i, [this, i]
            {
                MaxUndo::begin (plugin, "Max Verb Gate Rate");
                plugin.gateNoteV = i;
                plugin.gateOnV = true;
            });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    bool mouseDownExtra (const MouseEvent& e) override
    {
        if (advanced || ! plugin.gateOnV.get() || ! display.contains (e.position)) return false;
        if (gateRateR.contains (e.position)) { showGateMenu(); return true; }
        if (gateRandomR.contains (e.position))
        {
            MaxUndo::begin (plugin, "Max Verb Gate Random");
            Random rnd;
            for (int i = 0; i < 8; ++i) { const float r = rnd.nextFloat(); plugin.setGateLevel (i, r < 0.2f ? 0.0f : r < 0.45f ? 0.35f : r < 0.65f ? 0.6f : 1.0f); }
            plugin.setGateLevel (0, 1.0f);          // the downbeat stays
            return true;
        }
        MaxUndo::begin (plugin, "Max Verb Gate Step");
        draggingSteps = true; setStepFrom (e.position);
        return true;
    }
    void mouseDragExtra (const MouseEvent& e) override { if (draggingSteps) setStepFrom (e.position); }
    void mouseUpExtra (const MouseEvent&) override     { draggingSteps = false; }
    void setStepFrom (Point<float> pos)
    {
        for (int i = 0; i < gateSteps.size(); ++i)
        {
            auto r = gateSteps[i];
            if (pos.x >= r.getX() - 3 && pos.x <= r.getRight() + 3)
            {
                float v = jlimit (0.0f, 1.0f, (r.getBottom() - pos.y) / r.getHeight());
                if (v < 0.06f) v = 0.0f; else if (v > 0.94f) v = 1.0f;
                plugin.setGateLevel (i, v);
            }
        }
    }

    void paintDisplay (Graphics& g) override
    {
        using namespace MaxModule;
        if (advanced) return;
        glass (g, display, accent);
        const auto light = accent.withSaturation (0.55f).brighter (0.7f);
        const auto st = plugin.settings();
        const auto area = Rectangle<float> (display.getX() + 16, display.getY() + 32, display.getWidth() - 32, display.getHeight() - 44);
        if (plugin.gateOnV.get())
        {
            // the gate: 8 steps, drag to set their levels; the rate and Random in the header
            const String rate = MaxVerbPlugin::noteNames()[jlimit (1, 13, plugin.gateNoteV.get())];
            caps (g, u8 ("Gate \xc2\xb7 ") + rate + u8 (" \xe2\x96\xbe"), Rectangle<float> (display.getX() + 16, display.getY() + 10, 150, 14), light, 9.0f, Justification::centredLeft);
            gateRateR = Rectangle<float> (display.getX() + 10, display.getY() + 6, 110, 22);
            gateRandomR = Rectangle<float> (display.getRight() - 90, display.getY() + 6, 80, 22);
            caps (g, "Random", gateRandomR.withTrimmedRight (6), gateRandomR.contains (mousePos) ? text() : text2(), 9.0f, Justification::centredRight);
            gateSteps.clear();
            const float sw = (area.getWidth() - 7.0f * 6.0f) / 8.0f;
            const int now = plugin.gateStepNow.load();
            for (int i = 0; i < 8; ++i)
            {
                auto sr = Rectangle<float> (area.getX() + (float) i * (sw + 6.0f), area.getY(), sw, area.getHeight());
                gateSteps.add (sr);
                g.setColour (Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (sr, 4.0f);
                const float v = plugin.gateLevels[(size_t) i];
                const bool hot = i == now && plugin.isEnabled();
                if (v > 0.01f)
                {
                    auto f = sr.withTop (sr.getBottom() - sr.getHeight() * v);
                    if (hot) { g.setColour (accent.withAlpha (0.3f)); g.fillRoundedRectangle (f.expanded (2), 5.0f); }
                    g.setColour (accent.withAlpha (hot ? 1.0f : 0.7f)); g.fillRoundedRectangle (f, 4.0f);
                }
            }
            return;
        }
        // the decay: the envelope of the tail from the pre-delay and decay time (a picture of the settings, drawn)
        const bool frozen = st.freeze;
        const String head = frozen ? u8 ("Frozen \xc2\xb7 Pre ") + String (roundToInt (st.predelayMs)) + " ms"
                                   : "Decay " + String (st.decay, st.decay < 10 ? 1 : 0) + u8 (" s \xc2\xb7 Pre ") + String (roundToInt (st.predelayMs)) + " ms";
        caps (g, head, Rectangle<float> (display.getX() + 16, display.getY() + 10, display.getWidth() - 32, 14), light, 9.0f, Justification::centredLeft);
        const float T = frozen ? 3.0f : jmax (0.5f, st.decay * 0.9f + st.predelayMs * 0.001f);
        Path p; p.startNewSubPath (area.getX(), area.getBottom());
        const int n = 140;
        for (int i = 0; i <= n; ++i)
        {
            const float t = T * (float) i / (float) n, x = area.getX() + area.getWidth() * (float) i / (float) n;
            const float tp = t - st.predelayMs * 0.001f;
            float a = tp < 0 ? 0.0f : frozen ? 0.7f : std::pow (10.0f, -3.0f * tp / jmax (0.1f, st.decay)) * jmin (1.0f, tp / 0.02f);
            const uint32 h = (uint32) i * 2654435761u;
            a *= 0.75f + 0.25f * (float) ((h >> 8) & 1023) / 1023.0f;
            p.lineTo (x, area.getBottom() - area.getHeight() * a);
        }
        Path fill (p); fill.lineTo (area.getRight(), area.getBottom()); fill.closeSubPath();
        g.setColour (accent.withAlpha (0.16f)); g.fillPath (fill);
        g.setColour (light); g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        // the tail right now, a thin bar on the right edge
        const float tailDb = Decibels::gainToDecibels (plugin.tailNow.load(), -60.0f);
        const float tf = jlimit (0.0f, 1.0f, (tailDb + 60.0f) / 60.0f);
        g.setColour (accent.withAlpha (0.8f)); g.fillRoundedRectangle (Rectangle<float> (display.getRight() - 9, area.getBottom() - area.getHeight() * tf, 3, area.getHeight() * tf), 1.5f);
    }

    void paintOver (Graphics& g) override
    {
        using namespace MaxModule;
        if (advanced) return;
        caps (g, "Tail", Rectangle<float> (31, 111, 139, 14), text2());
        caps (g, "Motion", Rectangle<float> (531, 111, 139, 14), text2());
        for (auto r : { echoR, gateR })
        {
            g.setColour (text3()); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText (u8 ("\xe2\x96\xbe"), r.withTrimmedLeft (r.getWidth() - 14), Justification::centredLeft, false);
        }
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxVerbPlugin::createEditor() { return std::make_unique<MaxVerbEditor> (*this); }
