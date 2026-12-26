#pragma once
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "MaxFresh.h"

//==============================================================================
// Max Compressor: one AMOUNT that sets threshold, ratio and speed together, five characters measured in the Plugin Lab:
//   FET   - fast peak catching, bright, a little second harmonic (attack ~1.5 ms, release ~180 ms)
//   Opto  - smooth and slow: two-stage release (fast after short peaks, slow after long compression), soft wide knee
//   Tube  - vari-mu: the widest knee (the ratio grows with the level), slower, the most second harmonic
//   Bus   - glue: RMS detection, medium knee, auto release, clean with a trace of third harmonic while it works
//   Clean - transparent: no colour at all, soft knee, program-dependent release
// Signal: sidechain high-pass -> detector (peak or RMS, stereo linked) -> gain computer (knee) -> attack / release
// (plus a slow stage for the two-stage characters) -> gain -> the character's colour -> auto make-up -> output -> mix.
namespace MagicComp
{
    enum Character { fet, opto, tube, bus, clean };
    constexpr int numChars = 5;
    inline const char* charName (int c) { const char* n[] = { "FET", "Opto", "Tube", "Bus", "Clean" }; return n[jlimit (0, numChars - 1, c)]; }
    inline const char* charHint (int c) { const char* n[] = { "fast, bright, forward", "smooth, slow, warm", "thick, gentle drive", "glue for the whole mix", "transparent, exact" }; return n[jlimit (0, numChars - 1, c)]; }

    // the ratio choices (0 = Auto: follows AMOUNT)
    constexpr int numRatios = 8;
    inline float ratioValue (int i) { const float r[] = { 0.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 20.0f }; return r[jlimit (0, numRatios - 1, i)]; }

    struct Voicing
    {
        float attackMs, releaseMs;        // the fast stage
        float slowAttackMs, slowReleaseMs; // the slow stage (0 = none)
        float rmsMs;                       // 0 = peak detection
        float kneeDb, ratioScale;
        float h2, h3;                      // colour (at full AMOUNT, 0 dBFS)
    };
    inline Voicing voicingOf (int c)
    {
        switch (jlimit (0, numChars - 1, c))
        {
            case fet:   return { 1.5f, 180.0f,   0.0f,    0.0f, 0.0f,  4.0f, 1.25f, 0.9f, 0.15f };
            case opto:  return { 10.0f, 70.0f, 260.0f, 1400.0f, 8.0f, 10.0f, 0.85f, 0.4f, 0.40f };
            case tube:  return { 18.0f, 120.0f, 400.0f,  900.0f, 6.0f, 16.0f, 0.80f, 1.0f, 0.10f };
            case bus:   return { 20.0f, 100.0f, 300.0f,  600.0f, 5.0f,  4.0f, 1.00f, 0.05f, 0.25f };
            default:    return { 4.0f,  90.0f,  300.0f,  700.0f, 3.0f,  6.0f, 1.00f, 0.0f, 0.0f };
        }
    }

    struct Settings
    {
        int character = opto;
        float amount = 0.5f;          // 0..1
        int ratioMode = 0;            // 0 = Auto
        bool softKnee = true, autoMakeup = true;
        float scHz = 100.0f;          // sidechain high-pass, 0 = off
        float outputDb = 0.0f, mix = 1.0f;
    };
    inline float thresholdDb (float amount)  { return -36.0f * jlimit (0.0f, 1.0f, amount); }
    inline float ratioFor (const Settings& s)
    {
        const float r = ratioValue (s.ratioMode);
        return r > 0.0f ? r : jmax (1.0f, (1.5f + 6.5f * jlimit (0.0f, 1.0f, s.amount)) * voicingOf (s.character).ratioScale);
    }
    // the static curve: dB of gain reduction for a level (dB)
    inline float gainReduction (float levelDb, float thr, float ratio, float knee)
    {
        const float over = levelDb - thr, k = 1.0f - 1.0f / ratio;
        if (knee < 0.1f || 2.0f * over > knee) return over > 0.0f ? over * k : 0.0f;
        if (2.0f * over < -knee) return 0.0f;
        const float x = over + knee * 0.5f;
        return k * x * x / (2.0f * knee);
    }

    struct Filter    // 2nd-order high-pass (RBJ)
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void highPass (double f, double sr)
        {
            const double w0 = MathConstants<double>::twoPi * jlimit (10.0, sr * 0.45, f) / sr, cw = std::cos (w0), al = std::sin (w0) / (2 * 0.7071), a0 = 1 + al;
            b0 = (1 + cw) / 2 / a0; b1 = -(1 + cw) / a0; b2 = b0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
        }
        inline float run (float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
        void clear() { z1 = z2 = 0; }
    };

    // what the window draws: about 70 points a second of the input level and the gain reduction
    struct History
    {
        static constexpr int size = 512;
        std::array<float, size> level {}, gr {};
        std::atomic<int> write { 0 };
        History() { level.fill (-90.0f); gr.fill (0.0f); }
    };

    class Core
    {
    public:
        void prepare (double sampleRate)
        {
            sr = (float) sampleRate;
            perPoint = jmax (1, (int) (sr / 70.0f));
            reset();
            applySettings (true);
        }
        void reset()
        {
            for (auto* f : { &hpL, &hpR }) f->clear();
            ms = 0; grF = grS = 0; avgGr = 0; dcL = dcR = dcInL = dcInR = 0;
            pointLevel = -90.0f; pointGr = 0; pointCount = 0;
            makeupNow = 0; outNow = Decibels::decibelsToGain (target.outputDb); mixNow = target.mix; amountNow = target.amount;
        }
        // (2026-12-26, app5-17) Play: the make-up learned in the last pass is forgotten, as in a render; all of the state when nothing sounded
        void playStarts (bool silentBefore) { if (silentBefore) reset(); else avgGr = 0; }
        void set (const Settings& s) { target = s; }
        History& history() { return hist; }
        std::atomic<float> grMeter { 0 }, inMeter { 0 }, outMeter { 0 }, thrMeter { 0 }, ratioMeter { 2 }, makeupMeter { 0 };

        // key: another track's signal for the detector (2026-12-26, plugins-42: external side chain); null = its own input
        void process (float* const* ch, int nch, int n, const float* keyL = nullptr, const float* keyR = nullptr)
        {
            applySettings (false);
            const auto& s = cur;
            const auto v = voicingOf (s.character);
            float* L = ch[0]; float* R = nch > 1 ? ch[1] : nullptr;
            const float aF = coef (v.attackMs), rF = coef (v.releaseMs);
            const bool slow = v.slowAttackMs > 0.0f;
            const float aS = slow ? coef (v.slowAttackMs) : 0.0f, rS = slow ? coef (v.slowReleaseMs) : 0.0f;
            const float rmsK = v.rmsMs > 0.0f ? coef (v.rmsMs) : 1.0f;
            const float knee = s.softKnee ? v.kneeDb : 1.0f;
            const float ratio = ratioFor (s);
            const float avgK = coef (1500.0f), smooth = coef (30.0f);
            const float outT = Decibels::decibelsToGain (s.outputDb);
            const bool sc = s.scHz > 0.0f;
            float inPk = 0, outPk = 0;
            if (! std::isfinite (ms) || ! std::isfinite (grF) || ! std::isfinite (grS) || ! std::isfinite (avgGr)) reset();
            for (int i = 0; i < n; ++i)
            {
                // a sample that is not a number counts as silence (it would stay in the detector for good)
                if (! std::isfinite (L[i])) L[i] = 0.0f;
                if (R != nullptr && ! std::isfinite (R[i])) R[i] = 0.0f;
                const float xl = L[i], xr = R != nullptr ? R[i] : xl;
                amountNow += (s.amount - amountNow) * smooth;
                const float thr = thresholdDb (amountNow);
                // detector (stereo linked)
                const bool keyed = keyL != nullptr;
                const float kl = keyed ? (std::isfinite (keyL[i]) ? keyL[i] : 0.0f) : xl, kr = keyed ? (keyR != nullptr && std::isfinite (keyR[i]) ? keyR[i] : kl) : xr;
                const float dl = sc ? hpL.run (kl) : kl, dr = sc ? (R != nullptr || keyed ? hpR.run (kr) : dl) : kr;
                const float det = jmax (std::abs (dl), std::abs (dr));
                float lvl;
                if (v.rmsMs > 0.0f) { ms += (det * det - ms) * rmsK; lvl = std::sqrt (ms) * 1.4142f; }
                else lvl = det;
                const float lvlDb = 20.0f * std::log10 (lvl + 1.0e-9f);
                const float g = gainReduction (lvlDb, thr, ratio, knee);
                grF += (g - grF) * (g > grF ? aF : rF);
                if (slow) grS += (g - grS) * (g > grS ? aS : rS);
                const float gr = slow ? jmax (grF, grS) : grF;
                // auto make-up: back about 3/4 of the average reduction, slowly (only while there is sound)
                if (lvlDb > -50.0f) avgGr += (gr - avgGr) * avgK;
                const float mk = s.autoMakeup ? avgGr * 0.75f : 0.0f;
                makeupNow += (mk - makeupNow) * smooth;
                outNow += (outT - outNow) * smooth;
                mixNow += (s.mix - mixNow) * smooth;
                const float gain = Decibels::decibelsToGain (makeupNow - gr);
                // colour: the character's harmonics, more as it works harder
                const float drive = jmin (1.0f, 0.25f + gr / 10.0f) * (0.4f + 0.6f * amountNow);
                const float a2 = v.h2 * 0.12f * drive, a3 = v.h3 * 0.08f * drive;
                auto colour = [&] (float x, float& dc, float& dcIn)
                {
                    float y = x + a2 * x * x - a3 * x * x * x;
                    // DC from the even harmonic out (one-pole high-pass at ~5 Hz)
                    const float out = y - dcIn + 0.9993f * dc; dcIn = y; dc = out;
                    return out;
                };
                const float cl = (a2 > 0.0f || a3 > 0.0f) ? colour (xl * Decibels::decibelsToGain (-gr), dcL, dcInL) * Decibels::decibelsToGain (makeupNow) : xl * gain;
                const float wl = cl * outNow;
                L[i] = xl + (wl - xl) * mixNow;
                if (R != nullptr)
                {
                    const float cr = (a2 > 0.0f || a3 > 0.0f) ? colour (xr * Decibels::decibelsToGain (-gr), dcR, dcInR) * Decibels::decibelsToGain (makeupNow) : xr * gain;
                    R[i] = xr + (cr * outNow - xr) * mixNow;
                }
                inPk = jmax (inPk, std::abs (xl), std::abs (xr));
                outPk = jmax (outPk, std::abs (L[i]), R != nullptr ? std::abs (R[i]) : 0.0f);
                // the history for the window
                pointLevel = jmax (pointLevel, 20.0f * std::log10 (jmax (std::abs (xl), std::abs (xr)) + 1.0e-9f));
                pointGr = jmax (pointGr, gr);
                if (++pointCount >= perPoint)
                {
                    const int w = hist.write.load (std::memory_order_relaxed);
                    hist.level[(size_t) w] = pointLevel; hist.gr[(size_t) w] = pointGr;
                    hist.write.store ((w + 1) % History::size, std::memory_order_release);
                    pointLevel = -90.0f; pointGr = 0; pointCount = 0;
                }
                lastGr = gr;
            }
            if (! std::isfinite (lastGr) || ! std::isfinite (outPk))
            {
                reset(); lastGr = 0; outPk = 0;
                for (int i = 0; i < n; ++i) { L[i] = 0.0f; if (R != nullptr) R[i] = 0.0f; }
            }
            grMeter = lastGr; thrMeter = thresholdDb (amountNow); ratioMeter = ratio; makeupMeter = makeupNow;
            inMeter = jmax (inPk, inMeter.load() * 0.92f); outMeter = jmax (outPk, outMeter.load() * 0.92f);
        }

    private:
        float sr = 44100.0f;
        Settings target, cur;
        Filter hpL, hpR;
        float ms = 0, grF = 0, grS = 0, avgGr = 0, lastGr = 0, dcL = 0, dcR = 0, dcInL = 0, dcInR = 0;
        float makeupNow = 0, outNow = 1, mixNow = 1, amountNow = 0.5f;
        float pointLevel = -90.0f, pointGr = 0; int pointCount = 0, perPoint = 630;
        float lastScHz = -1.0f;
        History hist;
        float coef (float msTime) const { return 1.0f - std::exp (-1.0f / (jmax (0.05f, msTime) * 0.001f * sr)); }
        void applySettings (bool force)
        {
            cur = target;
            if (force || cur.scHz != lastScHz)
            {
                lastScHz = cur.scHz;
                if (cur.scHz > 0.0f) { hpL.highPass (cur.scHz, sr); hpR.highPass (cur.scHz, sr); }
            }
        }
    };
}

//==============================================================================
class MaxCompPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Compressor"; }
    static const char* xmlTypeName;

    MaxCompPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();

        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, r.end <= 1.0f ? MaxType::percent : MaxType::number);       // (2026-12-26, plugins-14)
            p->attachToCurrentValue (v);
        };
        add (amount, amountV, "amount", "Amount", { 0.0f, 1.0f }, 0.5f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        add (output, outputV, "output", "Output", { -18.0f, 18.0f }, 0.0f, [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; });
        add (mix, mixV, "mix", "Mix", { 0.0f, 1.0f }, 1.0f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        characterV.referTo (state, "character", um, (int) MagicComp::opto);
        ratioModeV.referTo (state, "ratioMode", um, 0);
        softKneeV.referTo (state, "softKnee", um, true);
        autoMakeupV.referTo (state, "autoMakeup", um, true);
        scHzV.referTo (state, "scHz", um, 100.0f);
        keySource = getSidechainSourceID().isValid();
    }
    ~MaxCompPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Comp"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        core.set (settings());
        core.prepare (info.sampleRate);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }       // (transport jumps: no detector or make-up state carried over)

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;
        core.set (settings());
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        if (rc.isPlaying && ! wasPlaying) core.playStarts (silentBefore);
        wasPlaying = rc.isPlaying;
        silentBefore = buf.getMagnitude (rc.bufferStartSample, rc.bufferNumSamples) < 1.0e-5f;
        const bool keyed = keySource.load() && buf.getNumChannels() > 2;
        core.process (ch, nch, rc.bufferNumSamples, keyed ? buf.getReadPointer (2, rc.bufferStartSample) : nullptr,
                      keyed && buf.getNumChannels() > 3 ? buf.getReadPointer (3, rc.bufferStartSample) : nullptr);
    }
    // (2026-12-26, plugins-42) two more inputs: the window's side-chain chip chooses the track that drives the reduction
    void getChannelNames (StringArray* ins, StringArray* outs) override
    {
        getLeftRightChannelNames (ins, outs);
        if (ins != nullptr) { ins->add ("Side Chain L"); ins->add ("Side Chain R"); }
    }
    std::atomic<bool> keySource { false };
    bool wasPlaying = false, silentBefore = true;       // (audio thread)
    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    { te::Plugin::valueTreePropertyChanged (v, i); if (v == state && i == te::IDs::sidechainSourceID) keySource = te::EditItemID::fromVar (state[i]).isValid(); }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, amountV, outputV, mixV, scHzV);
        te::copyPropertiesToCachedValues (v, characterV, ratioModeV, softKneeV, autoMakeupV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    MagicComp::Settings settings() const
    {
        MagicComp::Settings s;
        s.character = jlimit (0, MagicComp::numChars - 1, characterV.get());
        s.amount = amount->getCurrentValue();
        s.outputDb = output->getCurrentValue();
        s.mix = mix->getCurrentValue();
        s.ratioMode = jlimit (0, MagicComp::numRatios - 1, ratioModeV.get());
        s.softKnee = softKneeV.get();
        s.autoMakeup = autoMakeupV.get();
        s.scHz = scHzV.get();
        return s;
    }
    MagicComp::Core& getCore() { return core; }

    // presets: name, character, amount, ratio mode, output, mix, sidechain
    struct Preset { const char* name; int character; float amount; int ratioMode; float output, mix, scHz; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Vocal Magic",     MagicComp::opto,  0.54f, 0, 0.0f, 1.0f, 100.0f },
            { "Rap Upfront",     MagicComp::fet,   0.62f, 0, 0.0f, 1.0f, 120.0f },
            { "Warm Vocal",      MagicComp::tube,  0.45f, 0, 0.0f, 1.0f, 100.0f },
            { "Mix Glue",        MagicComp::bus,   0.30f, 3, 0.0f, 1.0f, 60.0f },
            { "Transparent",     MagicComp::clean, 0.40f, 0, 0.0f, 1.0f, 80.0f },
            { "Smash Parallel",  MagicComp::fet,   0.90f, 7, 0.0f, 0.4f, 0.0f },
            { "Smooth Leveler",  MagicComp::opto,  0.70f, 2, 0.0f, 1.0f, 150.0f },
            { "Drum Bus Punch",  MagicComp::bus,   0.45f, 3, 0.0f, 0.7f, 100.0f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        MaxUndo::begin (*this, String ("Max Compressor Preset: ") + p.name);
        characterV = p.character; ratioModeV = p.ratioMode; scHzV = p.scHz;
        softKneeV = true; autoMakeupV = true;                          // (2026-12-26, plugins-21: a preset is the whole sound)
        amount->setParameter (p.amount, sendNotification);
        output->setParameter (p.output, sendNotification);
        mix->setParameter (p.mix, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr amount, output, mix;
    CachedValue<float> amountV, outputV, mixV, scHzV;
    CachedValue<int> characterV, ratioModeV;
    CachedValue<bool> softKneeV, autoMakeupV;

private:
    MagicComp::Core core;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxCompPlugin)
};
inline const char* MaxCompPlugin::xmlTypeName = "MaxCompressor";

//==============================================================================
// The Max Comp window: the hardware look (design/real_comp.png, approved 2026-11-07 23:03 - "knobs even more natural").
// A black brushed rack plate; the gain reduction on a cream meter lit warm from inside; Amount (bakelite), Output,
// Mix and the sidechain high-pass (spun aluminium); the character on a five-position rotary switch; Ratio, Knee and
// Make-up on bat toggles; the preset on a small warm-lit window (as the meter).
class MaxCompEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxCompEditor (MaxCompPlugin& p) : plugin (p)
    {
        setSize (760, 392);
        startTimerHz (60);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        if (plate.isNull()) buildPlate();
        g.drawImage (plate, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        const Colour ink (0xffc9ccd1), dim (0xff8a8f97);

        // the meter: its needle, then the shroud and the glass over it
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (meter.toNearestInt());
            const float d = meterAngle (needle.pos);
            const auto tip = meterPoint (meterR - 2, d);
            g.setColour (Colour (0xff3a2205).withAlpha (0.3f)); g.drawLine (pivot.x + 3, pivot.y + 4, tip.x + 3, tip.y + 5, 2.4f);
            g.setColour (Colour (0xff0d0905)); g.drawLine (pivot.x, pivot.y, tip.x, tip.y, 1.4f);
        }
        g.drawImage (glassImg, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        label (g, MaxHW::u8 ("\xe2\x88\x92") + String (shownGr, 1) + " dB", { 330, 188, 100, 14 }, dim, 8.0f, 0.1f);

        // knobs
        knobAt (g, KnobKind::bakelite, amountC, 46, knobAngle (plugin.amount->getCurrentNormalisedValue()));
        knobAt (g, KnobKind::aluminium, outputC, 25, knobAngle (plugin.output->getCurrentNormalisedValue()));
        knobAt (g, KnobKind::aluminium, mixC, 25, knobAngle (plugin.mix->getCurrentNormalisedValue()));
        knobAt (g, KnobKind::aluminium, scC, 17, knobAngle ((float) scIndex() / 4.0f));
        knobAt (g, KnobKind::bakelite, charC, 26, charAngle (plugin.characterV.get()));
        for (int i = 0; i < MagicComp::numChars; ++i)
        {
            const float a = degreesToRadians (charAngle (i));
            const bool on = i == plugin.characterV.get();
            labelAt (g, String (MagicComp::charName (i)).toUpperCase(), { charC.x + 52 * std::cos (a), charC.y + 52 * std::sin (a) }, on ? Colours::white : ink.withAlpha (0.7f), 8.0f, 0.18f);
        }

        // toggles: Ratio (Auto / the chosen ratio), Knee, Make-up
        const bool autoRatio = plugin.ratioModeV.get() == 0;
        toggleReal (g, ratioC, autoRatio);
        toggleReal (g, kneeC, plugin.softKneeV.get());
        toggleReal (g, makeupC, plugin.autoMakeupV.get());
        auto tLabels = [&] (Point<float> c, const String& up, const String& down, bool isUp, const String& name)
        {
            labelAt (g, up, c.translated (0, -33), isUp ? Colours::white : dim, 7.5f, 0.16f);
            labelAt (g, down, c.translated (0, 37), isUp ? dim : Colours::white, 7.5f, 0.16f);
            labelAt (g, name, c.translated (0, 53), dim, 7.5f, 0.26f);
        };
        tLabels (ratioC, "AUTO", String (MagicComp::ratioValue (manualRatio()), 0) + " : 1", autoRatio, "RATIO");
        tLabels (kneeC, "SOFT", "HARD", plugin.softKneeV.get(), "KNEE");
        tLabels (makeupC, "AUTO", "OFF", plugin.autoMakeupV.get(), "MAKE-UP");

        // the preset display, A | B, undo, redo, power
        {
            // a recessed smoked window lit warm from behind, like the meter
            g.setGradientFill (ColourGradient (Colour (0xff050505), 0, presetR.getY(), Colour (0xff3a3d42), 0, presetR.getBottom(), false));
            g.fillRoundedRectangle (presetR.expanded (2), 3);
            const auto w = presetR.reduced (1);
            ColourGradient bg (Colour (0xff22242a), w.getCentreX(), w.getCentreY() + 4, Colour (0xff08090b), w.getRight(), w.getCentreY(), true);   // (review DS3: no amber)
            g.setGradientFill (bg); g.fillRoundedRectangle (w, 2);
            g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (w.withHeight (3));
            const Colour cream (0xfff6e7c8);
            g.setFont (font (9.5f, true, 0.14f));
            g.setColour (Colours::white.withAlpha (0.14f));
            for (auto d : { Point<float> (-0.8f, 0), Point<float> (0.8f, 0), Point<float> (0, -0.8f), Point<float> (0, 0.8f) })
                g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()).toUpperCase(), presetR.reduced (24, 0).translated (d.x, d.y), Justification::centred, true);
            g.setColour (cream.withAlpha (0.55f));
            g.drawText (MaxHW::u8 ("\xe2\x97\x82"), presetR.withWidth (24), Justification::centred, false);
            g.drawText (MaxHW::u8 ("\xe2\x96\xb8"), presetR.withTrimmedLeft (presetR.getWidth() - 24), Justification::centred, false);
            g.setColour (cream);
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), w.getX(), w.getY(), Colours::transparentWhite, w.getX() + w.getWidth() * 0.5f, w.getBottom(), false));
            g.fillRoundedRectangle (w, 2);
            g.setColour (cream);
            g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()).toUpperCase(), presetR.reduced (24, 0), Justification::centred, true);
        }
        const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
        label (g, "A", aR, slotB ? Colour (0xff5d6168) : Colour (0xffe8eaed), 8.0f, 0.1f);
        label (g, "B", bR, slotB ? Colour (0xffe8eaed) : Colour (0xff5d6168), 8.0f, 0.1f);
        auto undoInk = [&] (bool redo, Rectangle<float> r) { return ! MaxUndo::isMine (plugin, redo) ? Colour (0xff3a3d42) : r.contains (mousePos) ? ink : Colour (0xff8a8e96); };
        label (g, "UNDO", undoR, undoInk (false, undoR), 7.0f, 0.2f);
        label (g, "REDO", redoR, undoInk (true, redoR), 7.0f, 0.2f);
        ledReal (g, powerC, plugin.isEnabled(), 4.5f);
        if (drag.what == Drag::param && drag.p != nullptr)            // (2026-12-26, plugins-41: this look prints no values)
            MaxLook::bubble (g, (drag.p == plugin.amount.get() ? amountC.translated (0, -72) : drag.p == plugin.output.get() ? outputC.translated (0, -46) : mixC.translated (0, -46)), drag.p->getCurrentValueAsString(), 1.0f);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        const int nPresets = (int) MaxCompPlugin::presets().size();
        if (presetR.contains (pos))
        {
            const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
            if (pos.x < presetR.getX() + 24 || pos.x > presetR.getRight() - 24)
                loadPreset (((cur < 0 ? 0 : cur) + (pos.x < presetR.getCentreX() ? nPresets - 1 : 1)) % nPresets);
            else
            {
                PopupMenu m;
                for (int i = 0; i < nPresets; ++i) m.addItem (MaxCompPlugin::presets()[(size_t) i].name, true, i == cur, [this, i] { loadPreset (i); });
                MaxPresets::addTo (m, plugin, *this);
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }
            return;
        }
        if (aR.expanded (4).contains (pos) || bR.expanded (4).contains (pos))
        {
            const bool wantB = bR.expanded (4).contains (pos);
            if (wantB != ((int) plugin.state.getProperty ("abSlot", 0) == 1)) switchAB();
            repaint(); return;
        }
        if (undoR.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 14) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }

        // toggles (the ratio's lower label opens the ratio choices)
        if (Rectangle<float> (60, 18).withCentre (ratioC.translated (0, 37)).contains (pos) || (e.mods.isPopupMenu() && toggleArea (ratioC).contains (pos)))
        {
            PopupMenu m;
            for (int i = 1; i < MagicComp::numRatios; ++i)
                m.addItem (String (MagicComp::ratioValue (i), 0) + " : 1", true, manualRatio() == i, [this, i]
                {
                    MaxUndo::begin (plugin, "Max Compressor Ratio");
                    plugin.state.setProperty ("ratioManual", i, plugin.getUndoManager());
                    plugin.ratioModeV = i;
                });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (toggleArea (ratioC).contains (pos))
        {
            MaxUndo::begin (plugin, "Max Compressor Ratio");
            plugin.ratioModeV = plugin.ratioModeV.get() == 0 ? manualRatio() : 0;
            repaint(); return;
        }
        if (toggleArea (kneeC).contains (pos))   { MaxUndo::begin (plugin, "Max Compressor Knee");    plugin.softKneeV = ! plugin.softKneeV.get(); repaint(); return; }
        if (toggleArea (makeupC).contains (pos)) { MaxUndo::begin (plugin, "Max Compressor Make-Up"); plugin.autoMakeupV = ! plugin.autoMakeupV.get(); repaint(); return; }

        // the character: a click on its name, or turning the switch
        for (int i = 0; i < MagicComp::numChars; ++i)
        {
            const float a = degreesToRadians (charAngle (i));
            if (Rectangle<float> (56, 16).withCentre ({ charC.x + 52 * std::cos (a), charC.y + 52 * std::sin (a) }).contains (pos))
            { MaxUndo::begin (plugin, "Max Compressor Character"); plugin.characterV = i; repaint(); return; }
        }
        // right-click on the plate: back to the new look
        if (e.mods.isPopupMenu() && paramAt (pos) == nullptr)
        {
            PopupMenu m;
            te::Plugin::Ptr pp (&plugin);
            m.addItem ("Use the new look", [pp] { Settings::get().setValue ("maxcomp.classic", false); MessageManager::callAsync ([pp] { pp->hideWindowForShutdown(); pp->showWindowExplicitly(); }); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (e.mods.isCommandDown()) { if (auto* p = paramAt (pos)) MaxType::open (*this, plugin, p, pos, "Max Compressor " + p->getParameterName()); return; }
        MaxUndo::begin (plugin, "Max Compressor");
        drag.startY = pos.y;
        if      (pos.getDistanceFrom (amountC) < 58) { drag.p = plugin.amount.get(); }
        else if (pos.getDistanceFrom (outputC) < 34) { drag.p = plugin.output.get(); }
        else if (pos.getDistanceFrom (mixC) < 34)    { drag.p = plugin.mix.get(); }
        else if (pos.getDistanceFrom (scC) < 26)     { drag.what = Drag::sc; drag.start = (float) scIndex(); return; }
        else if (pos.getDistanceFrom (charC) < 36)   { drag.what = Drag::character; drag.start = (float) plugin.characterV.get(); return; }
        if (drag.p != nullptr) { drag.what = Drag::param; drag.start = drag.p->getCurrentNormalisedValue(); drag.p->parameterChangeGestureBegin(); }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        const float dy = FineDrag::up (e) * 0.005f;
        if (drag.what == Drag::param && drag.p != nullptr) drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + dy), sendNotification);
        else if (drag.what == Drag::sc) setScIndex (jlimit (0, 4, roundToInt (drag.start + (drag.startY - e.position.y) / 24.0f)));
        else if (drag.what == Drag::character) plugin.characterV = jlimit (0, MagicComp::numChars - 1, roundToInt (drag.start + (drag.startY - e.position.y) / 24.0f));
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (drag.what == Drag::param && drag.p != nullptr) drag.p->parameterChangeGestureEnd();
        drag = {};
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto* p = paramAt (e.position);
        if (p == nullptr) return;
        MaxUndo::begin (plugin, "Max Compressor Default");
        if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if ((w.deltaY == 0.0f && w.deltaX == 0.0f) || w.isInertial) return;       // (2026-12-26, control-18: no turning on by momentum)
        static Wheel::Steps notch;                                                // (a switch: one place a notch, not one per tiny move of a trackpad)
        const int notches = paramAt (e.position) == nullptr ? notch.turn (w) : 0;
        if (paramAt (e.position) == nullptr && notches == 0) return;
        const float step = Wheel::turn (w) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        const void* target = paramAt (e.position) != nullptr ? (const void*) paramAt (e.position) : e.position.getDistanceFrom (scC) < 26 ? (const void*) &scC : (const void*) &charC;
        MaxWheel::step (plugin, target, "Max Comp");
        if (auto* p = paramAt (e.position)) p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + step), sendNotification);
        else if (e.position.getDistanceFrom (scC) < 26) setScIndex (jlimit (0, 4, scIndex() + notches));
        else if (e.position.getDistanceFrom (charC) < 36) plugin.characterV = jlimit (0, MagicComp::numChars - 1, plugin.characterV.get() + notches);
        repaint();
    }

private:
    MaxCompPlugin& plugin;
    Image plate, glassImg;
    MaxHW::Needle needle;
    float shownGr = 0;
    int64 stateHash = 0; int hashTick = 0;
    Point<float> mousePos { -100, -100 };
    const Point<float> amountC { 130, 166 }, outputC { 640, 140 }, mixC { 640, 262 }, scC { 520, 272 }, charC { 380, 272 },
                       ratioC { 70, 306 }, kneeC { 130, 306 }, makeupC { 190, 306 }, powerC { 700, 44 };
    const Rectangle<float> meter { 262, 30, 236, 146 }, presetR { 520, 32, 150, 26 }, aR { 523, 64, 10, 12 }, bR { 534, 64, 10, 12 },
                           undoR { 564, 64, 30, 12 }, redoR { 598, 64, 30, 12 };
    const float meterR = 128;
    Point<float> pivot { 380, 198 };
    struct Drag { enum What { none, param, sc, character } what = none; te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; } drag;

    static float charAngle (int i)  { return -210.0f + 60.0f * (float) jlimit (0, MagicComp::numChars - 1, i); }
    static float meterAngle (float gr) { return 134.0f - 88.0f * std::log (1.0f + jlimit (0.0f, 20.0f, gr)) / std::log (21.0f); }   // degrees, y up
    Point<float> meterPoint (float r, float deg) const { const float a = degreesToRadians (deg); return { pivot.x + r * std::cos (a), pivot.y - r * std::sin (a) }; }
    static Rectangle<float> toggleArea (Point<float> c) { return Rectangle<float> (40, 64).withCentre (c); }
    int manualRatio() const { return jlimit (1, MagicComp::numRatios - 1, plugin.ratioModeV.get() > 0 ? plugin.ratioModeV.get() : (int) plugin.state.getProperty ("ratioManual", 3)); }
    static constexpr float scSteps[5] = { 0.0f, 60.0f, 100.0f, 150.0f, 250.0f };
    int scIndex() const { int best = 0; for (int i = 1; i < 5; ++i) if (std::abs (plugin.scHzV.get() - scSteps[i]) < std::abs (plugin.scHzV.get() - scSteps[best])) best = i; return best; }
    void setScIndex (int i) { plugin.scHzV = scSteps[jlimit (0, 4, i)]; }
    te::AutomatableParameter* paramAt (Point<float> p)
    {
        if (p.getDistanceFrom (amountC) < 58) return plugin.amount.get();
        if (p.getDistanceFrom (outputC) < 34) return plugin.output.get();
        if (p.getDistanceFrom (mixC) < 34)    return plugin.mix.get();
        return nullptr;
    }
    void loadPreset (int i)
    {
        plugin.loadPreset (i);
        plugin.state.setProperty ("presetIndex", i, nullptr);
        repaint();
    }
    void switchAB() { MaxAB::switchTo (plugin, (int) plugin.state.getProperty ("abSlot", 0) == 0 ? 1 : 0); }

    void timerCallback() override
    {
        const float gr = plugin.isEnabled() ? jmax (0.0f, plugin.getCore().grMeter.load()) : 0.0f;
        // everything else (knobs, switches, the power LED, the preset) only when the plugin's state changed:
        // turned here, by automation, undo, a preset or A/B
        if (++hashTick % 6 == 0)            // (review DS4: the whole state hashed 60 times a second; 10 is plenty)
        {
            int64 h = plugin.isEnabled() ? 1 : 0;
            for (auto* p : plugin.getAutomatableParameters()) h = h * 31 + (int64) std::llround (p->getCurrentValue() * 10000.0f);
            h = h * 31 + (int64) UI::treeHash (plugin.state) + (MaxUndo::isMine (plugin, false) ? 2 : 0) + (MaxUndo::isMine (plugin, true) ? 4 : 0) + (MaxPresets::changed (plugin) ? 8 : 0);
            if (h != stateHash) { stateHash = h; repaint(); }
        }
        const float before = needle.pos, shownBefore = shownGr;
        needle.step (gr, 1.0f / 60.0f);
        needle.pos = jlimit (-0.3f, 21.0f, needle.pos);
        shownGr += (gr - shownGr) * 0.15f;
        // only the meter (and its read-out under it) is drawn again, and only when the needle moved
        // (the whole 760 x 392 editor was repainted 60 times a second, at rest too)
        if (std::abs (needle.pos - before) > 0.002f || std::abs (shownGr - shownBefore) > 0.01f || std::abs (needle.vel) > 0.001f)
            repaint (meter.expanded (6.0f, 28.0f).getSmallestIntegerContainer());
    }

    // the static plate (with scales, labels and the meter face) and the meter's shroud + glass, drawn once
    void buildPlate()
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        plate = Image (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        glassImg = Image (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        const Colour ink (0xffc9ccd1), dim (0xff8a8f97);
        {
            Graphics g (plate);
            g.addTransform (AffineTransform::scale (imgScale));
            const auto r = Rectangle<float> (0, 0, (float) W, (float) H);
            brushed (g, r, Colour (0xff2b2e33), Colour (0xff17181b), 0.10f);
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillRect (r.withHeight (1.5f));
            g.setColour (Colours::black.withAlpha (0.6f)); g.fillRect (r.withTop (r.getBottom() - 2));
            g.setColour (Colours::black.withAlpha (0.18f)); g.fillRect (r.withWidth (38)); g.fillRect (r.withTrimmedLeft (r.getWidth() - 38));
            for (auto c : { Point<float> (19, 30), Point<float> (19, (float) H - 30), Point<float> (741, 30), Point<float> (741, (float) H - 30) }) screw (g, c);
            // name
            g.setFont (font (15, false, 0.4f)); g.setColour (Colour (0xffe8eaed));
            g.drawText ("MAX", Rectangle<float> (62, 32, 60, 20), Justification::centredLeft, false);
            label (g, "COMP", { 118, 32, 100, 20 }, Colour (0xffe8eaed), 15, 0.4f, Justification::centredLeft);
            label (g, "VOCAL LEVELLING AMPLIFIER", { 63, 56, 220, 10 }, Colour (0xff7d828a), 7, 0.3f, Justification::centredLeft);
            label (g, "POWER", Rectangle<float> (60, 10).withCentre (powerC.translated (0, 18)), dim, 6.5f, 0.24f);
            // scales and names
            scale (g, amountC, 46, 11, { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" }, ink);
            labelAt (g, "AMOUNT", amountC.translated (0, 84), ink, 9, 0.3f);
            scale (g, outputC, 25, 13, { "-18", "", "", "-9", "", "", "0", "", "", "+9", "", "", "+18" }, ink);
            labelAt (g, "OUTPUT", outputC.translated (0, 55), ink, 8, 0.28f);
            scale (g, mixC, 25, 11, { "0", "", "", "", "", "50", "", "", "", "", "100" }, ink);
            labelAt (g, "MIX", mixC.translated (0, 55), ink, 8, 0.28f);
            scale (g, scC, 17, 5, { "OFF", "60", "100", "150", "250" }, ink);
            labelAt (g, "SC HPF", scC.translated (0, 45), ink, 8, 0.28f);
            for (int i = 0; i < MagicComp::numChars; ++i)
            {
                const float a = degreesToRadians (charAngle (i));
                g.setColour (ink); g.drawLine (charC.x + 30 * std::cos (a), charC.y + 30 * std::sin (a), charC.x + 36 * std::cos (a), charC.y + 36 * std::sin (a), 1.2f);
            }
            labelAt (g, "CHARACTER", charC.translated (0, 61), ink, 8.5f, 0.32f);

            // the meter: bezel, the warm face, the scale
            softShadow (g, meter.expanded (10), 0.35f, 6);
            g.setGradientFill (ColourGradient (Colour (0xff050505), 0, meter.getY() - 10, Colour (0xff4a4d52), 0, meter.getBottom() + 10, false));
            g.fillRoundedRectangle (meter.expanded (10), 8);
            g.setColour (Colour (0xff6a6e74).withAlpha (0.5f)); g.drawRoundedRectangle (meter.expanded (10), 8, 1);
            g.setColour (Colours::black); g.fillRoundedRectangle (meter.expanded (2), 5);
            for (auto c : { meter.getTopLeft().translated (-3, -3), meter.getTopRight().translated (3, -3), meter.getBottomLeft().translated (-3, 3), meter.getBottomRight().translated (3, 3) }) screw (g, c, 3.2f);
            {
                Graphics::ScopedSaveState ss (g);
                Path clip; clip.addRoundedRectangle (meter, 4); g.reduceClipRegion (clip);
                ColourGradient warm (Colour (0xfffff1c9), meter.getCentreX(), meter.getY() + meter.getHeight() * 0.92f, Colour (0xff7a4f1c), meter.getCentreX(), meter.getY() - meter.getHeight() * 0.05f, true);
                warm.addColour (0.35, Colour (0xffffd98a)); warm.addColour (0.7, Colour (0xffe9b25a));
                g.setGradientFill (warm); g.fillRect (meter);
                grain (g, meter, 0.05f);
                const Colour ink2 (0xff2a1d0c), red (0xffb3121f);
                auto arc = [&] (float r, float d0, float d1, Colour c, float w)
                {
                    Path p; p.addCentredArc (pivot.x, pivot.y, r, r, 0, degreesToRadians (90.0f - d0), degreesToRadians (90.0f - d1), true);
                    g.setColour (c); g.strokePath (p, PathStrokeType (w));
                };
                arc (meterR, 134, 46, ink2, 1.1f);
                arc (meterR - 12, 134, 46, ink2.withAlpha (0.6f), 0.5f);
                arc (meterR + 1, meterAngle (10), 46, red, 5.0f);
                const float majors[] = { 0, 1, 2, 3, 4, 5, 7, 10, 15, 20 };
                for (float v = 0; v <= 20.01f; v += (v < 5 ? 0.5f : v < 10 ? 1.0f : 2.5f))
                {
                    const bool M = std::find (std::begin (majors), std::end (majors), v) != std::end (majors);
                    const auto a = meterPoint (meterR, meterAngle (v)), b = meterPoint (meterR - (M ? 12.0f : 6.0f), meterAngle (v));
                    g.setColour (v >= 10 ? red : ink2); g.drawLine (a.x, a.y, b.x, b.y, M ? 1.4f : 0.7f);
                }
                for (float v : majors)
                {
                    const auto p = meterPoint (meterR + 13, meterAngle (v));
                    g.setColour (v >= 10 ? red : ink2); g.setFont (font (10, false, 0));
                    g.drawText (String ((int) v), Rectangle<float> (30, 14).withCentre (p), Justification::centred, false);
                }
                label (g, "GAIN  REDUCTION", Rectangle<float> (200, 12).withCentre ({ meter.getCentreX(), meter.getY() + 95 }), ink2, 7.5f, 0.34f);
                label (g, MaxHW::u8 ("\xe2\x80\x94 dB \xe2\x80\x94"), Rectangle<float> (100, 12).withCentre ({ meter.getCentreX(), meter.getY() + 107 }), ink2, 7, 0.1f, Justification::centred, false);
                label (g, "MAX", { meter.getX() + 12, meter.getY() + 10, 40, 10 }, ink2, 7, 0.28f, Justification::centredLeft);
                label (g, "GR", { meter.getRight() - 52, meter.getY() + 10, 40, 10 }, ink2, 7, 0.28f, Justification::centredRight);
                ColourGradient vig (Colours::transparentBlack, meter.getCentreX(), meter.getY() + meter.getHeight() * 0.55f, Colours::black.withAlpha (0.55f), meter.getRight() + 20, meter.getY() + meter.getHeight() * 0.55f, true);
                vig.addColour (0.55, Colours::transparentBlack);
                g.setGradientFill (vig); g.fillRect (meter);
            }
            // the warm light falling on the plate under the meter
            g.setGradientFill (ColourGradient (Colour (0xffffb84d).withAlpha (0.10f), meter.getCentreX(), meter.getBottom() + 16, Colours::transparentBlack, meter.getCentreX() + meter.getWidth() * 0.42f, meter.getBottom() + 16, true));
            g.fillEllipse (Rectangle<float> (meter.getWidth() * 0.84f, 16).withCentre ({ meter.getCentreX(), meter.getBottom() + 16 }));
        }
        {
            Graphics g (glassImg);
            g.addTransform (AffineTransform::scale (imgScale));
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addRoundedRectangle (meter, 4); g.reduceClipRegion (clip);
            // the shroud over the pivot
            Path sh;
            sh.startNewSubPath (meter.getX(), meter.getBottom() - 14);
            sh.quadraticTo (meter.getCentreX(), meter.getBottom() - 40, meter.getRight(), meter.getBottom() - 14);
            sh.lineTo (meter.getRight(), meter.getBottom()); sh.lineTo (meter.getX(), meter.getBottom()); sh.closeSubPath();
            g.setColour (Colour (0xff121214)); g.fillPath (sh);
            Path edge; edge.startNewSubPath (meter.getX(), meter.getBottom() - 14); edge.quadraticTo (meter.getCentreX(), meter.getBottom() - 40, meter.getRight(), meter.getBottom() - 14);
            g.setColour (Colours::white.withAlpha (0.12f)); g.strokePath (edge, PathStrokeType (1));
            label (g, "MAX STUDIO", Rectangle<float> (120, 10).withCentre ({ meter.getCentreX(), meter.getBottom() - 6 }), Colour (0xff6a6e74), 6, 0.4f);
            // the glass: a diagonal reflection, a shadow under the top of the bezel
            ColourGradient gl (Colours::white.withAlpha (0.35f), meter.getX(), meter.getY(), Colours::white.withAlpha (0.0f), meter.getX() + meter.getWidth() * 0.6f, meter.getBottom(), false);
            gl.addColour (0.3, Colours::white.withAlpha (0.06f)); gl.addColour (0.31, Colours::transparentWhite);
            g.setGradientFill (gl); g.fillRect (meter);
            g.setColour (Colours::black.withAlpha (0.35f)); g.fillRect (meter.withHeight (5));
        }
    }
};

//==============================================================================
// The Max Comp window in the look of Max Glow and Max Breath (design/maxcomp_fresh_characters.png, approved
// 2026-11-08 21:58): the night display shows the last 7 s - what comes in (grey), what goes out (the white line), the
// gain reduction hanging from the top - with the threshold, the reduction now and the levels in and out; the character
// keys on the left. The colour follows the character (user, 21:56): FET red, Opto blue, Tube magenta, Bus green, Clean
// cyan. Below: Output, Amount, Mix; Power and Auto Gain (make-up); Ratio, Knee and the sidechain high-pass on pills.
// (The hardware window above stays: "Classic look" in the bar's corner, remembered.)
class MaxCompFreshEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxCompFreshEditor (MaxCompPlugin& p) : plugin (p) { shown = jmax (0.0f, p.getCore().grMeter.load()); setSize (720, 456); startTimerHz (30); }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    struct Look { Colour acc, deep, mid; const char* hint; };
    static Look lookOf (int c)
    {
        switch (jlimit (0, MagicComp::numChars - 1, c))
        {
            case MagicComp::fet:  return { Colour (0xffff3d2e), Colour (0xff3a0d0a), Colour (0xff1c0605), "FAST  \xc2\xb7  BRIGHT  \xc2\xb7  FORWARD" };
            case MagicComp::opto: return { Colour (0xff1f6bff), Colour (0xff0f2050), Colour (0xff08102a), "SMOOTH  \xc2\xb7  SLOW  \xc2\xb7  WARM" };
            case MagicComp::tube: return { Colour (0xffe0249f), Colour (0xff3b0a2e), Colour (0xff1c0516), "THICK  \xc2\xb7  GENTLE DRIVE" };
            case MagicComp::bus:  return { Colour (0xff00c853), Colour (0xff063a1d), Colour (0xff03190d), "GLUE FOR THE WHOLE MIX" };
            default:              return { Colour (0xff00b8d4), Colour (0xff05323a), Colour (0xff02171b), "TRANSPARENT  \xc2\xb7  EXACT" };
        }
    }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        const int ch = plugin.characterV.get();
        const auto L = lookOf (ch);
        if (back.isNull() || backChar != ch) { back = buildBack (ch); backChar = ch; bar.lampCol = L.acc; }
        g.drawImage (back, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        bar.paint (g, mousePos, plugin.isEnabled(), MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Vocal Magic").toString()), (int) plugin.state.getProperty ("abSlot", 0) == 1, &plugin);
        g.setFont (font (7.5f, true, 0.3f)); g.setColour (classicR.contains (mousePos) ? Colour (0xffe8e8ec) : Colour (0xff8a8b93));
        g.drawText ("CLASSIC LOOK", classicR, Justification::centredRight, false);
        // the character keys
        for (int i = 0; i < MagicComp::numChars; ++i)
            MaxFresh::pill (g, charR (i), String (MagicComp::charName (i)).toUpperCase(), i == ch, L.acc, charR (i).contains (mousePos));
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff6a7290));
        g.drawText ("CHARACTER", charR (MagicComp::numChars - 1).translated (0, 22).withHeight (10), Justification::centred, false);
        paintDisplay (g, L.acc);
        // the knobs
        for (auto& k : knobs()) MaxFresh::knob (g, k.c, k.r, k.p->getCurrentNormalisedValue(), k.value(), k.name, k.unit, L.acc);
        // Power, Auto Gain
        MaxFresh::roundKey (g, powerKey, keyR, plugin.isEnabled(), L.acc);
        MaxFresh::powerIcon (g, powerKey, plugin.isEnabled() ? L.acc : Colour (0xffa3a9c2));
        MaxFresh::roundKey (g, autoKey, keyR, plugin.autoMakeupV.get(), L.acc);
        g.setFont (font (9.5f, true, 0.1f)); g.setColour (plugin.autoMakeupV.get() ? L.acc : Colour (0xffa3a9c2));
        g.drawText ("AG", Rectangle<float> (30, 14).withCentre (autoKey), Justification::centred, false);
        // the pills: Ratio, Knee, the sidechain high-pass
        const String ratio = plugin.ratioModeV.get() == 0 ? String ("AUTO") : String (MagicComp::ratioValue (plugin.ratioModeV.get()), 0) + " : 1";
        const String sc = plugin.scHzV.get() <= 0.0f ? String ("OFF") : String (roundToInt (plugin.scHzV.get())) + " Hz";
        optPill (g, optR (0), "RATIO", ratio, L.acc);
        optPill (g, optR (1), "KNEE", plugin.softKneeV.get() ? "SOFT" : "HARD", L.acc);
        optPill (g, optR (2), "SC HPF", sc, L.acc);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        if (classicR.contains (pos)) { Settings::get().setValue ("maxcomp.classic", true); reopen(); return; }
        if (bar.click (*this, plugin, pos)) { repaint(); return; }
        for (int i = 0; i < MagicComp::numChars; ++i)
            if (charR (i).expanded (2).contains (pos)) { MaxUndo::begin (plugin, "Max Compressor Character"); plugin.characterV = i; repaint(); return; }
        if (pos.getDistanceFrom (powerKey) < keyR + 4) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (pos.getDistanceFrom (autoKey) < keyR + 4) { MaxUndo::begin (plugin, "Max Compressor Make-Up"); plugin.autoMakeupV = ! plugin.autoMakeupV.get(); repaint(); return; }
        if (optR (0).contains (pos))
        {
            PopupMenu m;
            m.addItem ("Auto (follows Amount)", true, plugin.ratioModeV.get() == 0, [this] { MaxUndo::begin (plugin, "Max Compressor Ratio"); plugin.ratioModeV = 0; repaint(); });
            for (int i = 1; i < MagicComp::numRatios; ++i)
                m.addItem (String (MagicComp::ratioValue (i), 0) + " : 1", true, plugin.ratioModeV.get() == i, [this, i]
                { MaxUndo::begin (plugin, "Max Compressor Ratio"); plugin.state.setProperty ("ratioManual", i, plugin.getUndoManager()); plugin.ratioModeV = i; repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (optR (1).contains (pos)) { MaxUndo::begin (plugin, "Max Compressor Knee"); plugin.softKneeV = ! plugin.softKneeV.get(); repaint(); return; }
        if (optR (2).contains (pos))
        {
            PopupMenu m;
            for (float hz : { 0.0f, 60.0f, 100.0f, 150.0f, 250.0f })
                m.addItem (hz <= 0 ? String ("Off") : String (roundToInt (hz)) + " Hz", true, std::abs (plugin.scHzV.get() - hz) < 1.0f, [this, hz]
                { MaxUndo::begin (plugin, "Max Compressor Sidechain HPF"); plugin.scHzV = hz; repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (auto* p = paramAt (pos))
        {
            if (e.mods.isCommandDown()) { MaxType::open (*this, plugin, p, pos, "Max Compressor " + p->getParameterName()); return; }
            MaxUndo::begin (plugin, "Max Compressor");
            drag.p = p; drag.startY = pos.y; drag.start = p->getCurrentNormalisedValue();
            p->parameterChangeGestureBegin();
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + FineDrag::up (e) * 0.005f), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag.p != nullptr) drag.p->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* p = paramAt (e.position))
        {
            MaxUndo::begin (plugin, "Max Compressor Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position); p != nullptr && ! w.isInertial)       // (2026-12-26, control-18: no turning on by momentum)
            MaxWheel::step (plugin, p, "Max Compressor " + p->getParameterName()),
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + Wheel::turn (w) * (e.mods.isShiftDown() ? 0.02f : 0.08f)), sendNotification);
    }

private:
    MaxCompPlugin& plugin;
    Image back; int backChar = -1;
    Point<float> mousePos { -100, -100 };
    MaxFresh::TopBar bar;
    const Rectangle<float> display { 0, 30, 720, 196 }, deck { 0, 226, 720, 230 }, classicR { 570, 8, 110, 14 };
    static constexpr float px0 = 150, px1 = 540, pyTop = 92, pyBot = 210, dbRange = 60;
    const Point<float> powerKey { 54, 386 }, autoKey { 666, 386 };
    static constexpr float keyR = 19.0f;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; } drag;
    struct K { Point<float> c; float r; te::AutomatableParameter* p; String name, unit; std::function<String()> value; String lo, hi; };

    static Rectangle<float> charR (int i) { return { 22, 88.0f + 22.0f * (float) i, 86, 18 }; }
    static Rectangle<float> optR (int i)  { const float w[3] = { 92, 86, 110 }, x[3] = { 247, 347, 441 }; return { x[i], 416, w[i], 22 }; }
    static void optPill (Graphics& g, Rectangle<float> r, const String& name, const String& value, Colour acc)
    {
        using namespace MaxHW;
        g.setColour (Colours::white.withAlpha (0.55f)); g.fillRoundedRectangle (r, 11.0f);
        g.setColour (Colour (0xff7882b4).withAlpha (0.25f)); g.drawRoundedRectangle (r.reduced (0.5f), 11.0f, 1.0f);
        g.setFont (font (8.0f, true, 0.2f));
        const float nw = GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 10.0f;
        const float vw = GlyphArrangement::getStringWidth (g.getCurrentFont(), value);
        const float x0 = r.getCentreX() - (nw + vw) * 0.5f;
        g.setColour (Colour (0xff7c86a8)); g.drawText (name, Rectangle<float> (x0, r.getY(), nw, r.getHeight()), Justification::centredLeft, false);
        g.setColour (acc); g.drawText (value, Rectangle<float> (x0 + nw, r.getY(), vw + 4, r.getHeight()), Justification::centredLeft, false);
    }
    static String dbText (float v, int dec)
    {
        const String mag = dec == 0 ? String (roundToInt (std::abs (v))) : String (std::abs (v), dec);
        if (std::abs (v) < (dec == 0 ? 0.5f : 0.05f)) return dec == 0 ? String ("0") : String ("0.0");
        return (v < 0 ? MaxHW::u8 ("\xe2\x88\x92") : String ("+")) + mag;
    }
    std::vector<K> knobs() const
    {
        const float y = 322;
        auto* o = plugin.output.get(); auto* a = plugin.amount.get(); auto* m = plugin.mix.get();
        return { { { 205, y + 4 }, 42, o, "OUTPUT", "dB", [o] { return dbText (o->getCurrentValue(), 1); }, MaxHW::u8 ("\xe2\x88\x92" "18"), "+18" },
                 { { 360, y }, 62, a, "AMOUNT", "%", [a] { return String (roundToInt (a->getCurrentValue() * 100.0f)); }, "0", "100" },
                 { { 515, y + 4 }, 42, m, "MIX", "%", [m] { return String (roundToInt (m->getCurrentValue() * 100.0f)); }, "0", "100" } };
    }
    te::AutomatableParameter* paramAt (Point<float> p) const
    {
        for (auto& k : knobs()) if (p.getDistanceFrom (k.c) < k.r + 8) return k.p;
        return nullptr;
    }
    static float dbY (float db) { return pyTop + (pyBot - pyTop) * jlimit (0.0f, 1.0f, -db / dbRange); }

    void paintDisplay (Graphics& g, Colour acc)
    {
        using namespace MaxHW;
        auto& core = plugin.getCore();
        auto& h = core.history();
        const int Hn = (int) h.level.size(), w = h.write.load (std::memory_order_acquire);
        const int cols = (int) ((px1 - px0) / 2.0f);
        std::vector<float> in ((size_t) cols + 1), gr ((size_t) cols + 1);
        for (int c = 0; c <= cols; ++c)
        {
            const int i0 = c * Hn / (cols + 1), i1 = jmax (i0 + 1, (c + 1) * Hn / (cols + 1));
            float lv = -120, gm = 0;
            for (int i = i0; i < i1; ++i) { const int e = (w + i) % Hn; lv = jmax (lv, h.level[(size_t) e]); gm = jmax (gm, h.gr[(size_t) e]); }
            in[(size_t) c] = jmax (-dbRange, lv); gr[(size_t) c] = gm;
        }
        auto X = [] (int c) { return px0 + 2.0f * (float) c; };
        const float mk = core.makeupMeter.load();
        // what comes in
        {
            Path p; p.startNewSubPath (X (0), pyBot);
            for (int c = 0; c <= cols; ++c) p.lineTo (X (c), dbY (in[(size_t) c]));
            p.lineTo (X (cols), pyBot); p.closeSubPath();
            g.setGradientFill (ColourGradient (Colour (0xffd8e2f5).withAlpha (0.5f), 0, pyTop, Colour (0xffd8e2f5).withAlpha (0.04f), 0, pyBot, false));
            g.fillPath (p);
        }
        // what goes out (minus the reduction, plus the make-up)
        {
            Path o; o.startNewSubPath (X (0), dbY (in[0] - gr[0] + mk));
            for (int c = 1; c <= cols; ++c) o.lineTo (X (c), dbY (in[(size_t) c] - gr[(size_t) c] + mk));
            g.setColour (Colour (0xfff0f5ff).withAlpha (0.85f)); g.strokePath (o, PathStrokeType (1.0f));
        }
        // the reduction, hanging from the top (3.2 px a dB)
        {
            Path p; p.startNewSubPath (X (0), pyTop - 6);
            for (int c = 0; c <= cols; ++c) p.lineTo (X (c), pyTop - 6 + jmin (30.0f, gr[(size_t) c]) * 3.2f);
            p.lineTo (X (cols), pyTop - 6); p.closeSubPath();
            g.setGradientFill (ColourGradient (acc.withAlpha (0.95f), 0, pyTop - 6, acc.withAlpha (0.25f), 0, pyTop + 60, false));
            g.fillPath (p);
        }
        // the threshold
        {
            const float t = core.thrMeter.load();
            Path l; l.startNewSubPath (px0, dbY (t)); l.lineTo (px1, dbY (t));
            Path d; const float dl[] = { 4.0f, 4.0f }; PathStrokeType (1.0f).createDashedStroke (d, l, dl, 2);
            g.setColour (acc); g.fillPath (d);
            g.setFont (font (7.5f, true, 0.25f));
            g.drawText ("THR " + dbText (t, 0), Rectangle<float> (px1 + 8, dbY (t) - 6, 60, 12), Justification::centredLeft, false);
        }
        // the reduction now, the levels in and out
        const float grNow = plugin.isEnabled() ? shown : 0.0f;
        g.setColour (Colour (0xfff2f4ff)); g.setFont (FontOptions (34.0f).withStyle ("Light"));
        g.drawText (grNow > 0.05f ? MaxHW::u8 ("\xe2\x88\x92") + String (grNow, 1) : String ("0.0"), Rectangle<float> (560, 98, 140, 40), Justification::centredRight, false);
        g.setFont (font (7.5f, true, 0.45f)); g.setColour (Colour (0xff8a93b8));
        g.drawText ("GAIN REDUCTION dB", Rectangle<float> (540, 140, 160, 10), Justification::centredRight, false);
        auto lvl = [] (float lin) { return lin > 1.0e-5f ? (lin > 1.0f ? String ("+") : lin == 1.0f ? String() : MaxHW::u8 ("\xe2\x88\x92")) + String (std::abs (Decibels::gainToDecibels (lin)), 1) : String ("-"); };
        g.setColour (Colour (0xff6f7898));
        g.drawText ("IN " + lvl (core.inMeter.load()) + MaxHW::u8 ("  \xc2\xb7  ") + "OUT " + lvl (core.outMeter.load()), Rectangle<float> (540, 158, 160, 10), Justification::centredRight, false);
    }

    Image buildBack (int ch) const
    {
        using namespace MaxHW;
        const auto L = lookOf (ch);
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        MaxFresh::paintBar (g, W);
        MaxFresh::paintDisplay (g, display, L.deep, L.mid);
        MaxFresh::title (g, display, "M A X   C O M P", u8 (L.hint), L.acc.interpolatedWith (Colours::white, 0.35f).withAlpha (0.85f));
        g.setFont (FontOptions (9.5f));
        for (float db : { 0.0f, -20.0f, -40.0f })
        {
            g.setColour (Colour (0xff96b4ff).withAlpha (0.08f)); g.fillRect (px0, dbY (db), px1 - px0, 1.0f);
            g.setColour (Colour (0xff56689a));
            g.drawText (db == 0 ? String ("0") : u8 ("\xe2\x88\x92") + String ((int) -db), Rectangle<float> (px0 - 36, dbY (db) - 6, 30, 12), Justification::centredRight, false);
        }
        MaxFresh::paintDeck (g, deck, Colour (0xffebe9f6), Colour (0xffdcd9ee));
        g.setFont (FontOptions (9.0f)); g.setColour (Colour (0xff918db2));
        for (auto& k : knobs())
        {
            const float yy = k.c.y + k.r + 8;
            g.drawText (k.lo, Rectangle<float> (40, 12).withCentre ({ k.c.x - k.r * 0.85f, yy }), Justification::centred, false);
            g.drawText (k.hi, Rectangle<float> (40, 12).withCentre ({ k.c.x + k.r * 0.85f, yy }), Justification::centred, false);
        }
        MaxFresh::keyCaption (g, powerKey, keyR, "POWER");
        MaxFresh::keyCaption (g, autoKey, keyR, "AUTO GAIN");
        return img;
    }

    void reopen()
    {
        // the window is made again with the other look (the plugin's window shows its editor)
        te::Plugin::Ptr p (&plugin);
        MessageManager::callAsync ([p] { p->hideWindowForShutdown(); p->showWindowExplicitly(); });
    }

    int lastWrite = -1; int64 stateHash = 0; int hashTick = 0; float shown = 0;
    void timerCallback() override
    {
        auto& core = plugin.getCore();
        const float gr = jmax (0.0f, core.grMeter.load());
        shown += (gr - shown) * 0.25f;
        if (++hashTick % 3 == 0)            // (review DS4: 10 times a second, not 30)
        {
            int64 hh = plugin.isEnabled() ? 1 : 0;
            for (auto* p : plugin.getAutomatableParameters()) hh = hh * 31 + (int64) std::llround (p->getCurrentValue() * 10000.0f);
            hh = hh * 31 + (int64) UI::treeHash (plugin.state) + (MaxUndo::isMine (plugin, false) ? 2 : 0) + (MaxUndo::isMine (plugin, true) ? 4 : 0) + (MaxPresets::changed (plugin) ? 8 : 0);
            if (hh != stateHash) { stateHash = hh; repaint(); return; }
        }
        const int w = core.history().write.load();
        if (w != lastWrite) { lastWrite = w; repaint (display.toNearestInt()); }
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxCompPlugin::createEditor()
{
    // the new look (design/maxcomp_fresh_characters.png) unless the classic hardware one was chosen
    if (Settings::get().getBoolValue ("maxcomp.classic", false)) return std::make_unique<MaxCompEditor> (*this);
    return std::make_unique<MaxCompFreshEditor> (*this);
}
