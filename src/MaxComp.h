#pragma once
#include "Common.h"
#include "MaxLook.h"
#include "MaxModule.h"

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
        void set (const Settings& s) { target = s; }
        History& history() { return hist; }
        std::atomic<float> grMeter { 0 }, inMeter { 0 }, outMeter { 0 }, thrMeter { 0 }, ratioMeter { 2 }, makeupMeter { 0 };

        void process (float* const* ch, int nch, int n)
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
            for (int i = 0; i < n; ++i)
            {
                const float xl = L[i], xr = R != nullptr ? R[i] : xl;
                amountNow += (s.amount - amountNow) * smooth;
                const float thr = thresholdDb (amountNow);
                // detector (stereo linked)
                const float dl = sc ? hpL.run (xl) : xl, dr = sc ? (R != nullptr ? hpR.run (xr) : dl) : xr;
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
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, num);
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
    void reset() override {}

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;
        core.set (settings());
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
    }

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
        edit.getUndoManager().beginNewTransaction (String ("Max Compressor Preset: ") + p.name);
        characterV = p.character; ratioModeV = p.ratioMode; scHzV = p.scHz;
        amount->setParameter (p.amount, sendNotification);
        output->setParameter (p.output, sendNotification);
        mix->setParameter (p.mix, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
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
// The window in the module look (design/module_comp.png, approved 2026-11-07): the voice's level and the gain
// reduction on the glass display, Amount (big), Output, Mix, Ratio and the sidechain high-pass as menus, Knee and
// Make-up lit buttons, the five characters below. Sky-blue accent.
class MaxCompEditor : public MaxModule::Editor
{
public:
    explicit MaxCompEditor (MaxCompPlugin& p) : Editor (p, "Comp", Colour (0xff00b8ff), 700, 392), plugin (p)
    {
        presetNames = [] { StringArray n; for (auto& q : MaxCompPlugin::presets()) n.add (q.name); return n; };
        loadPreset = [this] (int i) { plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); };
        addButton ({ 30, 70, 140, 34 }, [this]
        {
            const int r = plugin.ratioModeV.get();
            return r == 0 ? String ("Ratio auto") : "Ratio " + String (MagicComp::ratioValue (r), 0) + ":1";
        }, [] { return false; }, [this]
        {
            PopupMenu m;
            for (int i = 0; i < MagicComp::numRatios; ++i)
                m.addItem (i == 0 ? String ("Auto (follows Amount)") : String (MagicComp::ratioValue (i), 0) + " : 1", true, plugin.ratioModeV.get() == i,
                           [this, i] { plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor Ratio"); plugin.ratioModeV = i; });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
        }, "Ratio");
        addButton ({ 30, 126, 140, 28 }, [this]
        {
            const float hz = plugin.scHzV.get();
            return hz > 0 ? "SC HPF " + String (roundToInt (hz)) + " Hz" : String ("SC HPF off");
        }, [this] { return plugin.scHzV.get() > 0; }, [this]
        {
            PopupMenu m;
            for (float hz : { 0.0f, 60.0f, 100.0f, 150.0f, 250.0f })
                m.addItem (hz > 0 ? String (roundToInt (hz)) + " Hz" : String ("Off"), true, std::abs (plugin.scHzV.get() - hz) < 0.5f,
                           [this, hz] { plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor Sidechain"); plugin.scHzV = hz; });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
        });
        addButton ({ 530, 70, 66, 34 }, [] { return String ("Knee"); }, [this] { return plugin.softKneeV.get(); }, [this] { plugin.softKneeV = ! plugin.softKneeV.get(); });
        addButton ({ 604, 70, 66, 34 }, [] { return String ("Make-up"); }, [this] { return plugin.autoMakeupV.get(); }, [this] { plugin.autoMakeupV = ! plugin.autoMakeupV.get(); });
        addKnob (Rectangle<float> (88, 88).withCentre ({ 350, 214 }), plugin.amount.get(), "Amount", true);
        addKnob (Rectangle<float> (52, 52).withCentre ({ 130, 222 }), plugin.output.get(), "Output");
        addKnob (Rectangle<float> (52, 52).withCentre ({ 570, 222 }), plugin.mix.get(), "Mix");
        StringArray chars; for (int c = 0; c < MagicComp::numChars; ++c) chars.add (String (MagicComp::charName (c)).toUpperCase());
        addSegment ({ 110, 338, 480, 34 }, chars, [this] { return plugin.characterV.get(); }, [this] (int c) { plugin.characterV = c; });
        abSkip = { "presetName", "presetIndex" };
    }

private:
    MaxCompPlugin& plugin;
    Rectangle<float> display { 200, 56, 300, 100 };

    void paintDisplay (Graphics& g) override
    {
        using namespace MaxModule;
        auto& core = plugin.getCore();
        glass (g, display, accent);
        caps (g, "Gain reduction", Rectangle<float> (display.getX() + 16, display.getY() + 10, 150, 14), accent.withSaturation (0.45f).brighter (0.8f), 9.0f, Justification::centredLeft);
        caps (g, MaxModule::u8 ("\xe2\x88\x92") + String (core.grMeter.load(), 1) + " dB", Rectangle<float> (display.getRight() - 116, display.getY() + 10, 100, 14), text2(), 9.0f, Justification::centredRight);
        caps (g, String (MagicComp::charName (plugin.characterV.get())) + MaxModule::u8 (" \xc2\xb7 ") + String (MagicComp::charHint (plugin.characterV.get())),
              Rectangle<float> (display.getX() + 16, display.getBottom() - 18, display.getWidth() - 32, 12), text3(), 8.0f, Justification::centredLeft);
        // the level (grey) and the gain reduction from the top (accent), the last ~7 s
        auto& h = core.history();
        const int n = MagicComp::History::size, w = h.write.load (std::memory_order_acquire);
        const auto area = Rectangle<float> (display.getX() + 16, display.getY() + 30, display.getWidth() - 32, display.getHeight() - 52);
        Path lvl, gr;
        for (int i = 0; i < n; ++i)
        {
            const int k = (w + i) % n;
            const float x = area.getX() + area.getWidth() * (float) i / (float) (n - 1);
            const float yl = area.getBottom() - area.getHeight() * jlimit (0.0f, 1.0f, (h.level[(size_t) k] + 60.0f) / 60.0f);
            const float yg = area.getY() + area.getHeight() * jlimit (0.0f, 1.0f, h.gr[(size_t) k] / 20.0f);
            if (i == 0) { lvl.startNewSubPath (x, yl); gr.startNewSubPath (x, yg); } else { lvl.lineTo (x, yl); gr.lineTo (x, yg); }
        }
        g.setColour (Colour (0xffcfd2da).withAlpha (0.55f)); g.strokePath (lvl, PathStrokeType (1.2f));
        g.setColour (accent.withAlpha (0.35f)); g.strokePath (gr, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent.brighter (0.6f)); g.strokePath (gr, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxCompPlugin::createEditor() { return std::make_unique<MaxCompEditor> (*this); }
