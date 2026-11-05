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
    enum Mode { room, chamber, hall, plate, vintage, cosmic };
    constexpr int numModes = 6, numLines = 8;
    inline const char* modeName (int m) { const char* n[] = { "Room", "Chamber", "Hall", "Plate", "Vintage", "Cosmic" }; return n[jlimit (0, numModes - 1, m)]; }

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
    };

    // the character of each mode: line lengths, early-reflection pattern, colour
    struct Character { float lineScale, erScale, erLevel, diffusion, mod, grit, highCut; };
    inline Character characterOf (int m)
    {
        switch (m)
        {
            case room:    return { 0.45f, 0.45f, 1.00f, 0.70f, 0.6f, 0.0f, 16000.0f };
            case chamber: return { 0.70f, 0.70f, 0.75f, 0.80f, 0.8f, 0.0f, 15000.0f };
            case plate:   return { 0.55f, 0.00f, 0.00f, 0.95f, 1.0f, 0.0f, 18000.0f };
            case vintage: return { 0.85f, 0.60f, 0.50f, 0.85f, 2.2f, 0.6f, 7500.0f };
            case cosmic:  return { 1.60f, 1.40f, 0.30f, 0.90f, 3.0f, 0.0f, 16000.0f };
            default:      return { 1.00f, 1.00f, 0.55f, 0.85f, 1.0f, 0.0f, 16000.0f };   // hall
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
            const float a = buf[(size_t) (i0 & mask)], b = buf[(size_t) ((i0 - 1) & mask)];
            return a + (b - a) * f;
        }
        inline float readInt (int delay) const { return buf[(size_t) ((w - 1 - delay) & mask)]; }
    };

    struct OnePole { float z = 0; inline float lp (float x, float a) { z += a * (x - z); return z; } };

    // shelving loss filter for one line: DC gain gd (bass), Nyquist gain gn (treble), turning over at fc
    struct Loss
    {
        float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
        void set (float gd, float gn, float fc, float sr)
        {
            const float p = std::exp (-MathConstants<float>::twoPi * jlimit (200.0f, sr * 0.45f, fc) / sr);
            a1 = -p;
            const float s = gd * (1.0f + a1), d = gn * (1.0f - a1);
            b0 = 0.5f * (s + d); b1 = 0.5f * (s - d);
        }
        inline float run (float x) { const float y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
        void clear() { x1 = y1 = 0; }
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
        }
        void set (const Settings& s) { target = s; }
        float duckNow() const { return duckGainDb; }
        float tailLevel() const { return tailRms; }

        void process (float* const* ch, int nch, int n)
        {
            apply (false);
            const auto& s = cur;
            const bool stereoIn = nch > 1;
            float* L = ch[0]; float* R = stereoIn ? ch[1] : ch[0];
            const float mix = jlimit (0.0f, 1.0f, s.mix);
            const float dryG = std::cos (mix * MathConstants<float>::halfPi), wetG = std::sin (mix * MathConstants<float>::halfPi);
            const float outG = Decibels::decibelsToGain (s.outputDb);
            const float erG = s.early * character.erLevel * 1.4f, tailG = (1.0f - 0.6f * s.early);
            const float diff = jlimit (0.0f, 0.82f, s.diffusion * character.diffusion * 0.82f);
            const float modDepthS = s.freeze ? 0.0f : s.modDepth * character.mod * 0.0016f * sr;     // up to ~1.6 ms (x mode); none while frozen (lossless)
            const float modInc = MathConstants<float>::twoPi * jmax (0.05f, s.modRate) / sr;
            const float duckA = 1.0f - std::exp (-1.0f / (0.004f * sr)), duckR = 1.0f - std::exp (-1.0f / (jmax (20.0f, s.duckRelease) * 0.001f * sr));
            const float echoD = s.echoMs * 0.001f * sr;
            const bool echoOn = s.echoLevel > 0.001f && echoD > 1.0f;
            const float grit = character.grit;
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
                    if (grit > 0.0f) v = std::tanh (v * (1.0f + grit)) / (1.0f + grit * 0.6f);
                    lines[(size_t) k].push (v + (s.freeze ? 0.0f : x * inGain[k]));
                    tL += o[k] * outL[k]; tR += o[k] * outR[k];
                }
                tL *= tailG * 0.35f; tR *= tailG * 0.35f;
                float wl = tL + erL + exL * 0.6f, wr = tR + erR + exR * 0.6f;
                // tone: low / high cut on the wet
                wl = cutL[1].run (cutL[0].run (wl)); wr = cutR[1].run (cutR[0].run (wr));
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
                    loss[(size_t) k].set (gd, gn, cur.damping, sr);
                }
            }
            if (toneChanged)
            {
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
        add (duck, duckV, "duck", "Duck", { -30.0f, 0.0f }, 0.0f, db);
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
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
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
        core.set (settings());
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
        tailNow = core.tailLevel();
        duckNow = core.duckNow();
        float pk = 0;
        for (int c = 0; c < nch; ++c) for (int i = 0; i < rc.bufferNumSamples; ++i) pk = jmax (pk, std::abs (ch[c][i]));
        outPeak = jmax (pk, outPeak.load() * 0.9f);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, mixV, predelayV, sizeV, decayV, diffusionV, earlyV, lowCutV, highCutV, bassMultV, dampingV, trebleMultV);
        te::copyPropertiesToCachedValues (v, modDepthV, modRateV, widthV, duckV, duckReleaseV, echoTimeV, echoFeedbackV, echoLevelV, freezeV, outputV);
        te::copyPropertiesToCachedValues (v, modeV, echoBounceV, predelaySyncV, echoSyncV);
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
        return s;
    }
    double getSampleRate() const { return sampleRate; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr mix, predelay, size, decay, diffusion, early, lowCut, highCut, bassMult, damping, trebleMult,
                                  modDepth, modRate, width, duck, duckRelease, echoTime, echoFeedback, echoLevel, freeze, output;
    CachedValue<float> mixV, predelayV, sizeV, decayV, diffusionV, earlyV, lowCutV, highCutV, bassMultV, dampingV, trebleMultV,
                       modDepthV, modRateV, widthV, duckV, duckReleaseV, echoTimeV, echoFeedbackV, echoLevelV, freezeV, outputV;
    CachedValue<int> modeV, predelaySyncV, echoSyncV;
    CachedValue<bool> echoBounceV;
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
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxVerbPlugin)
};
inline const char* MaxVerbPlugin::xmlTypeName = "MaxVerb";


//==============================================================================
// The Max Verb window (the Max Studio 2026 look): the space drawn on top (pre-delay, early reflections, how the lows /
// mids / highs die away, the echoes, the live tail), the six characters, then cards of ring knobs: SPACE, TONE, OUTPUT,
// MOTION, DUCK, ECHO.
class MaxVerbEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxVerbEditor (MaxVerbPlugin& p) : plugin (p)
    {
        setSize (1084, 650);
        constrainer.setMinimumSize (1000, 620);
        history.fill (0.0f);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    static Colour modeColour (int m)
    {
        const uint32 c[] = { 0xffffd23f, 0xffff9a4a, 0xff38b6ff, 0xffdcdce2, 0xffff5a6e, 0xff9b7bff };
        return Colour (c[(size_t) jlimit (0, 5, m)]);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        top = r.removeFromTop (52);
        auto t = top.reduced (16, 11).toFloat();
        prevB = t.removeFromLeft (30); t.removeFromLeft (8);
        presetB = t.removeFromLeft (170); t.removeFromLeft (8);
        nextB = t.removeFromLeft (30);
        powerB = t.removeFromRight (30); t.removeFromRight (8);
        redoB = t.removeFromRight (30); t.removeFromRight (6);
        undoB = t.removeFromRight (30);
        r.removeFromTop (14);
        r = r.reduced (18, 0).withTrimmedBottom (16);
        display = r.removeFromTop (186).toFloat();
        r.removeFromTop (12);
        auto modeRow = r.removeFromTop (36).toFloat();
        freezeB = modeRow.removeFromRight (110);
        modeRow.removeFromRight (10);
        modeBox = modeRow;
        r.removeFromTop (12);
        const int rowH = (r.getHeight() - 12) / 2;
        auto row1 = r.removeFromTop (rowH); r.removeFromTop (12);
        auto row2 = r;
        cards.clear(); knobs.clear();
        kw = 62;
        auto card = [this] (Rectangle<int>& row, const String& title, int nKnobs, int extraW = 0, bool last = false)
        {
            const int w = last ? row.getWidth() : nKnobs * kw + (nKnobs - 1) * 10 + 36 + extraW;
            auto c = row.removeFromLeft (w).toFloat();
            if (! last) row.removeFromLeft (12);
            cards.push_back ({ c, title });
            return c;
        };
        auto place = [this] (Rectangle<float> c, std::initializer_list<std::pair<const char*, te::AutomatableParameter*>> ks, Colour col)
        {
            auto in = c.reduced (18, 12); in.removeFromTop (28);
            for (auto& k : ks) { knobs.push_back ({ in.removeFromLeft ((float) kw).withHeight ((float) kw + 34), k.first, k.second, col }); in.removeFromLeft (10); }
            return in;
        };
        const Colour neutral (0xffe8e8ea), tone (0xffc9c9cd);
        auto space = card (row1, "SPACE", 5);
        place (space, { { "SIZE", plugin.size.get() }, { "DECAY", plugin.decay.get() }, { "PRE-DELAY", plugin.predelay.get() }, { "DIFFUSION", plugin.diffusion.get() }, { "EARLY", plugin.early.get() } }, Colour());
        auto toneC = card (row1, "TONE", 5);
        place (toneC, { { "LOW CUT", plugin.lowCut.get() }, { "HIGH CUT", plugin.highCut.get() }, { "BASS", plugin.bassMult.get() }, { "DAMP FREQ", plugin.damping.get() }, { "TREBLE", plugin.trebleMult.get() } }, tone);
        auto outC = card (row1, "OUTPUT", 2, 0, true);
        auto rest = place (outC, { { "MIX", plugin.mix.get() }, { "OUTPUT", plugin.output.get() } }, neutral);
        meterArea = rest.withTrimmedLeft (10).withWidth (24.0f).withHeight (70.0f);
        auto motion = card (row2, "MOTION", 3);
        place (motion, { { "DEPTH", plugin.modDepth.get() }, { "RATE", plugin.modRate.get() }, { "WIDTH", plugin.width.get() } }, tone);
        auto duckC = card (row2, "DUCK", 2, 120);
        auto duckRest = place (duckC, { { "AMOUNT", plugin.duck.get() }, { "RELEASE", plugin.duckRelease.get() } }, neutral);
        duckMeter = duckRest.withTrimmedLeft (10).withSizeKeepingCentre (jmin (110.0f, duckRest.getWidth() - 10.0f), 50.0f).withY (duckRest.getY() + 8.0f);
        auto echoC = card (row2, "ECHO", 3, 0, true);
        auto echoRest = place (echoC, { { "TIME", plugin.echoTime.get() }, { "FEEDBACK", plugin.echoFeedback.get() }, { "LEVEL", plugin.echoLevel.get() } }, neutral);
        bounceB = echoRest.withTrimmedLeft (10).withHeight (26.0f).withWidth (jmin (130.0f, echoRest.getWidth() - 10.0f));
        echoSyncB = bounceB.translated (0, 34.0f);
        preSyncB = Rectangle<float> (space.getRight() - 18 - 70, space.getY() + 10, 70, 22);
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        g.fillAll (bg);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.045f), getWidth() * 0.18f, -40.0f, Colours::transparentWhite, getWidth() * 0.18f, 380.0f, true));
        g.fillRect (getLocalBounds());
        const auto st = plugin.settings();
        const auto mc = modeColour (st.mode);

        // ---- top bar
        g.setColour (Colour (line)); g.fillRect (top.withTop (top.getBottom() - 1));
        icon (g, prevB, "<"); icon (g, nextB, ">");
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
        icon (g, undoB, String (juce::CharPointer_UTF8 ("\xe2\x86\xb6")));
        icon (g, redoB, String (juce::CharPointer_UTF8 ("\xe2\x86\xb7")));
        icon (g, powerB, String (juce::CharPointer_UTF8 ("\xe2\x8f\xbb")), plugin.isEnabled());

        // ---- the space
        drawSpace (g, st, mc);

        // ---- modes + freeze
        {
            StringArray names; for (int m = 0; m < MaxVerb::numModes; ++m) names.add (MaxVerb::modeName (m));
            modeRects = segmented (g, modeBox, names, st.mode, mc);
            const bool fz = st.freeze;
            cardFill (g, freezeB, 10.0f, fz ? Colour (0x1a9fd8ff) : Colour (0x0affffff));
            if (fz) { g.setColour (Colour (0xff9fd8ff).withAlpha (0.6f)); g.drawRoundedRectangle (freezeB.reduced (0.5f), 10.0f, 1.0f); }
            g.setColour (fz ? Colour (0xffcdeeff) : dim); g.setFont (FontOptions (UI::fs (12.0f), fz ? Font::bold : Font::plain));
            g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x9d\x84  Freeze")), freezeB, Justification::centred, false);
        }

        // ---- cards
        for (auto& c : cards)
        {
            cardFill (g, c.area, 18.0f);
            g.setColour (Colour (0xffd0d0d4)); g.setFont (caps (11.0f));
            g.drawText (c.title, c.area.reduced (18, 12).removeFromTop (22), Justification::centredLeft, false);
        }
        for (auto& k : knobs)
        {
            auto col = k.colour.isTransparent() ? mc : k.colour;
            String val = k.param->getCurrentValueAsString();
            float frac = k.param->getCurrentNormalisedValue();
            if (k.param == plugin.predelay.get() && plugin.predelaySyncV.get() > 0) { val = MaxVerbPlugin::noteNames()[plugin.predelaySyncV.get()]; frac = plugin.predelaySyncV.get() / 13.0f; }
            if (k.param == plugin.echoTime.get() && plugin.echoSyncV.get() > 0) { val = MaxVerbPlugin::noteNames()[plugin.echoSyncV.get()]; frac = plugin.echoSyncV.get() / 13.0f; }
            const bool enabled = ! ((k.param == plugin.echoTime.get() || k.param == plugin.echoFeedback.get()) && st.echoLevel < 0.001f)
                              && ! (k.param == plugin.duckRelease.get() && st.duckDb > -0.05f);
            knob (g, k.area, k.label, val, frac, col, enabled);
        }
        // pre-delay sync chip
        chip (g, preSyncB, plugin.predelaySyncV.get() > 0 ? "SYNC" : "MS", plugin.predelaySyncV.get() > 0);
        chip (g, bounceB, "PING-PONG", st.echoBounce);
        chip (g, echoSyncB, plugin.echoSyncV.get() > 0 ? "TEMPO SYNC" : "FREE TIME", plugin.echoSyncV.get() > 0);
        // duck meter
        {
            auto dm = duckMeter;
            g.setColour (faint); g.setFont (caps (8.5f, 0.18f));
            g.drawText ("DUCKING NOW", dm.removeFromTop (14), Justification::centredLeft, false);
            auto bar = dm.removeFromTop (14).withSizeKeepingCentre (dm.getWidth(), 8.0f);
            g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (bar, 4.0f);
            const float d = plugin.duckNow.load();
            const float frac = st.duckDb < -0.05f ? jlimit (0.0f, 1.0f, d / st.duckDb) : 0.0f;
            g.setColour (mc); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 4.0f);
            g.setColour (text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (String (d, 1) + " dB", dm.removeFromTop (20), Justification::centredLeft, false);
        }
        // output meter
        {
            auto m = meterArea;
            g.setColour (Colour (0xff1e1e20)); g.fillRoundedRectangle (m.withWidth (9.0f), 4.0f);
            const float db = Decibels::gainToDecibels (plugin.outPeak.load(), -60.0f);
            const float h = m.getHeight() * jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setGradientFill (ColourGradient (Colour (0xff4fe07a), 0, m.getBottom(), Colour (0xffff5a6e), 0, m.getY(), false));
            g.fillRoundedRectangle (m.withWidth (9.0f).withTop (m.getBottom() - h), 4.0f);
        }
    }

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
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        for (int m = 0; m < modeRects.size(); ++m) if (modeRects[m].contains (pos)) { um.beginNewTransaction ("Max Verb Mode"); plugin.modeV = m; repaint(); return; }
        if (freezeB.contains (pos)) { um.beginNewTransaction ("Max Verb Freeze"); plugin.freeze->setParameter (plugin.freeze->getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); repaint(); return; }
        if (preSyncB.contains (pos)) { um.beginNewTransaction ("Max Verb Pre-Delay Sync"); plugin.predelaySyncV = plugin.predelaySyncV.get() > 0 ? 0 : 4; repaint(); return; }
        if (bounceB.contains (pos)) { um.beginNewTransaction ("Max Verb Ping-Pong"); plugin.echoBounceV = ! plugin.echoBounceV.get(); repaint(); return; }
        if (echoSyncB.contains (pos)) { um.beginNewTransaction ("Max Verb Echo Sync"); plugin.echoSyncV = plugin.echoSyncV.get() > 0 ? 0 : 7; repaint(); return; }
        for (auto& k : knobs)
            if (k.area.withHeight (k.area.getWidth()).contains (pos))
            {
                um.beginNewTransaction ("Max Verb");
                drag.k = &k; drag.startY = pos.y; drag.startNorm = k.param->getCurrentNormalisedValue();
                drag.startNote = k.param == plugin.predelay.get() ? plugin.predelaySyncV.get() : (k.param == plugin.echoTime.get() ? plugin.echoSyncV.get() : 0);
                k.param->parameterChangeGestureBegin();
                return;
            }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (drag.k == nullptr) return;
        const float dy = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f);
        auto* p = drag.k->param;
        if (drag.startNote > 0)
        {
            auto& cv = p == plugin.predelay.get() ? plugin.predelaySyncV : plugin.echoSyncV;
            cv = jlimit (1, 13, drag.startNote + (int) std::round (dy * 13.0f));
        }
        else p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + dy), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag.k) drag.k->param->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        for (auto& k : knobs)
            if (k.area.withHeight (k.area.getWidth()).contains (e.position))
            {
                plugin.edit.getUndoManager().beginNewTransaction ("Max Verb Default");
                if (auto d = k.param->getDefaultValue()) k.param->setParameter (*d, sendNotification);
                repaint(); return;
            }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        for (auto& k : knobs)
            if (k.area.withHeight (k.area.getWidth()).contains (e.position))
            {
                const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
                k.param->setNormalisedParameter (jlimit (0.0f, 1.0f, k.param->getCurrentNormalisedValue() + step), sendNotification);
                repaint(); return;
            }
    }

private:
    MaxVerbPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> top;
    Rectangle<float> prevB, nextB, presetB, undoB, redoB, powerB, display, modeBox, freezeB, meterArea, duckMeter, bounceB, echoSyncB, preSyncB;
    Array<Rectangle<float>> modeRects;
    struct Card { Rectangle<float> area; String title; };
    struct Knob { Rectangle<float> area; const char* label; te::AutomatableParameter* param; Colour colour; };
    std::vector<Card> cards;
    std::vector<Knob> knobs;
    struct Drag { Knob* k = nullptr; float startY = 0, startNorm = 0; int startNote = 0; } drag;
    std::array<float, 180> history;
    int kw = 62;
    int64 lastHash = 0;

    void icon (Graphics& g, Rectangle<float> r, const String& glyph, bool lit = false)
    {
        MaxLook::cardFill (g, r, 10.0f, lit ? Colour (0x1affffff) : Colour (0x0affffff));
        if (lit) { g.setColour (Colours::white.withAlpha (0.3f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f); }
        g.setColour (lit ? Colours::white : MaxLook::dim); g.setFont (FontOptions (UI::fs (13.0f)));
        g.drawText (glyph, r, Justification::centred, false);
    }
    void chip (Graphics& g, Rectangle<float> r, const String& t, bool on)
    {
        MaxLook::cardFill (g, r, 8.0f, on ? Colour (0x16ffffff) : Colour (0x08ffffff));
        g.setColour (on ? MaxLook::text : MaxLook::faint); g.setFont (MaxLook::caps (8.5f, 0.14f));
        g.drawText (t, r, Justification::centred, false);
    }

    // the space: time across, level down; pre-delay, early reflections, the decay of lows / mids / highs, echoes, the live tail
    void drawSpace (Graphics& g, const MaxVerb::Settings& st, Colour mc)
    {
        using namespace MaxLook;
        auto d = display;
        g.setGradientFill (ColourGradient (Colour (0xff0d0d0e), 0, d.getY(), Colour (0xff080809), 0, d.getBottom(), false));
        g.fillRoundedRectangle (d, 18.0f);
        g.setColour (Colour (line)); g.drawRoundedRectangle (d.reduced (0.5f), 18.0f, 1.0f);
        Graphics::ScopedSaveState ss (g);
        Path clip; clip.addRoundedRectangle (d, 18.0f); g.reduceClipRegion (clip);
        auto in = d.reduced (18, 16);
        auto info = in.removeFromRight (170);
        in.removeFromRight (12);
        const float span = jlimit (1.0f, 32.0f, st.freeze ? 8.0f : st.decay * jmax (1.0f, st.bassMult) * 1.15f + st.predelayMs * 0.001f);
        auto tx = [&] (float sec) { return in.getX() + in.getWidth() * sec / span; };
        auto ly = [&] (float db) { return in.getY() + in.getHeight() * jlimit (0.0f, 1.0f, -db / 60.0f); };
        // grid
        g.setFont (FontOptions (UI::fs (10.0f)));
        for (int k = 0; k <= 6; ++k)
        {
            const float sec = span * k / 6.0f;
            g.setColour (Colours::white.withAlpha (0.035f)); g.fillRect (tx (sec), in.getY(), 1.0f, in.getHeight());
            g.setColour (faint); g.drawText (String (sec, sec < 10 ? 1 : 0) + " s", Rectangle<float> (tx (sec) + 4, in.getBottom() - 12, 40, 12), Justification::centredLeft);
        }
        for (int db = -12; db >= -48; db -= 12) { g.setColour (Colours::white.withAlpha (0.03f)); g.fillRect (in.getX(), ly ((float) db), in.getWidth(), 1.0f); }
        // live tail (scrolling history) behind
        {
            Path h; h.startNewSubPath (in.getX(), in.getBottom());
            for (int i = 0; i < (int) history.size(); ++i)
            {
                const float x = in.getX() + in.getWidth() * (float) i / (float) (history.size() - 1);
                h.lineTo (x, ly (jmax (-60.0f, Decibels::gainToDecibels (history[(size_t) i], -60.0f))));
            }
            h.lineTo (in.getRight(), in.getBottom()); h.closeSubPath();
            g.setGradientFill (ColourGradient (mc.withAlpha (0.16f), 0, in.getY(), mc.withAlpha (0.0f), 0, in.getBottom(), false));
            g.fillPath (h);
        }
        // pre-delay gap
        const float pd = st.predelayMs * 0.001f;
        g.setColour (Colours::white.withAlpha (0.04f)); g.fillRect (Rectangle<float> (in.getX(), in.getY(), tx (pd) - in.getX(), in.getHeight()));
        // early reflections: spikes
        if (st.early > 0.01f && MaxVerb::characterOf (st.mode).erLevel > 0)
        {
            const auto ch = MaxVerb::characterOf (st.mode);
            const float erMax = (0.012f + 0.09f * st.size) * ch.erScale;
            const float shape[] = { 0.07f, 0.11f, 0.16f, 0.21f, 0.29f, 0.34f, 0.43f, 0.52f, 0.61f, 0.73f, 0.86f, 1.0f };
            for (int t = 0; t < 12; ++t)
            {
                const float x = tx (pd + erMax * shape[t]);
                const float lvl = -6.0f - 18.0f * shape[t] + 10.0f * (1.0f - st.early);
                g.setColour (mc.withAlpha (0.8f)); g.fillRect (x, ly (lvl), 1.5f, in.getBottom() - ly (lvl));
            }
        }
        // echoes
        if (st.echoLevel > 0.001f && st.echoMs > 1)
        {
            float lvl = Decibels::gainToDecibels (st.echoLevel), t = pd + st.echoMs * 0.001f;
            for (int k = 0; k < 24 && t < span && lvl > -60.0f; ++k)
            {
                const float x = tx (t);
                g.setColour (Colours::white.withAlpha (0.55f)); g.fillRect (x - 1.0f, ly (lvl), 3.0f, in.getBottom() - ly (lvl));
                t += st.echoMs * 0.001f; lvl += Decibels::gainToDecibels (jmax (0.001f, st.echoFeedback));
            }
        }
        // decay lines: lows (bass x), mids, highs (treble x)
        auto decayLine = [&] (float rt, Colour c, float thick, const String& label)
        {
            Path p;
            const float start = -8.0f;
            p.startNewSubPath (tx (pd), ly (start));
            const float tEnd = st.freeze ? span : jmin (span, pd + rt * (60.0f + start) / 60.0f);
            p.lineTo (tx (tEnd), ly (st.freeze ? start : -60.0f));
            g.setColour (c.withAlpha (0.18f)); g.strokePath (p, PathStrokeType (thick + 6.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (c); g.strokePath (p, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
            (void) label;
        };
        decayLine (st.decay * st.bassMult, Colour (0xffff9a4a), 1.6f, "LOW");
        decayLine (st.decay * st.trebleMult, Colour (0xff38b6ff), 1.6f, "HIGH");
        decayLine (st.decay, Colour (0xfff4f4f6), 2.4f, "MID");
        // the numbers on the right
        {
            auto r = info;
            g.setColour (mc); g.setFont (caps (10.0f, 0.18f));
            g.drawText (String (MaxVerb::modeName (st.mode)).toUpperCase() + (st.freeze ? String (juce::CharPointer_UTF8 (" \xc2\xb7 FROZEN")) : String()), r.removeFromTop (16), Justification::centredLeft, false);
            r.removeFromTop (6);
            g.setColour (text); g.setFont (FontOptions (UI::fs (30.0f)));
            g.drawText (st.freeze ? String (juce::CharPointer_UTF8 ("\xe2\x88\x9e")) : String (st.decay, st.decay < 10 ? 2 : 1) + " s", r.removeFromTop (38), Justification::centredLeft, false);
            g.setColour (faint); g.setFont (caps (8.5f, 0.18f));
            g.drawText ("DECAY (RT60)", r.removeFromTop (14), Justification::centredLeft, false);
            r.removeFromTop (10);
            auto row = [&] (Colour c, const String& name, const String& v)
            {
                auto rr = r.removeFromTop (18);
                g.setColour (c); g.fillRoundedRectangle (rr.removeFromLeft (14).withSizeKeepingCentre (14, 3), 1.5f);
                rr.removeFromLeft (8);
                g.setColour (dim); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (name, rr, Justification::centredLeft, false);
                g.setColour (text); g.drawText (v, rr, Justification::centredRight, false);
            };
            row (Colour (0xffff9a4a), "Lows", String (st.decay * st.bassMult, 2) + " s");
            row (Colour (0xfff4f4f6), "Mids", String (st.decay, 2) + " s");
            row (Colour (0xff38b6ff), "Highs", String (st.decay * st.trebleMult, 2) + " s");
            row (Colours::white.withAlpha (0.3f), "Pre-delay", plugin.predelaySyncV.get() > 0 ? MaxVerbPlugin::noteNames()[plugin.predelaySyncV.get()] : String (roundToInt (st.predelayMs)) + " ms");
        }
    }

    void timerCallback() override
    {
        std::rotate (history.begin(), history.begin() + 1, history.end());
        history.back() = plugin.tailNow.load();
        int64 h = plugin.modeV.get() * 7 + plugin.predelaySyncV.get() * 31 + plugin.echoSyncV.get() * 131 + (plugin.echoBounceV.get() ? 1 : 0) + (plugin.isEnabled() ? 3 : 0);
        for (auto p : plugin.getAutomatableParameters()) h = h * 31 + (int64) (p->getCurrentValue() * 1000.0f);
        h = h * 31 + (int64) (plugin.duckNow.load() * 10.0f) + (int64) (plugin.outPeak.load() * 300.0f);
        bool tail = false; for (auto v : history) tail = tail || v > 1.0e-4f;
        if (h != lastHash || tail) repaint();
        lastHash = h;
        plugin.outPeak = plugin.outPeak.load() * 0.85f;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxVerbPlugin::createEditor() { return std::make_unique<MaxVerbEditor> (*this); }
