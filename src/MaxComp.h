#pragma once
#include "Common.h"
#include "MaxLook.h"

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
// The window: AMOUNT on the left, the voice's level with the threshold on it and the gain reduction from the top in
// the middle, OUTPUT on the right; Ratio / Soft Knee / Auto Makeup above, the characters below, IN / OUT and Mix last.
class MaxCompEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxCompEditor (MaxCompPlugin& p) : plugin (p)
    {
        setSize (964, 564);
        constrainer.setMinimumSize (860, 520);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    static Colour accent() { return Colour (0xff5fd4f4); }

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
        panel = r.reduced (18).toFloat();
        auto p = panel.reduced (18, 14);
        header = p.removeFromTop (26);
        {
            auto h = header;
            makeupB = h.removeFromRight (112); h.removeFromRight (8);
            kneeB = h.removeFromRight (96); h.removeFromRight (8);
            ratioB = h.removeFromRight (140);
        }
        p.removeFromTop (16);
        bottom = p.removeFromBottom (24);
        p.removeFromBottom (12);
        auto chars = p.removeFromBottom (48);
        charRow = chars.removeFromTop (30).withSizeKeepingCentre (jmin (400.0f, chars.getWidth()), 30.0f);
        hintArea = chars;
        p.removeFromBottom (10);
        const float side = jmin (200.0f, p.getWidth() * 0.22f);
        auto left = p.removeFromLeft (side), right = p.removeFromRight (side);
        graph = p.reduced (14, 0);
        amountC = { left.getCentreX(), left.getCentreY() - 10.0f }; amountR = jmin (64.0f, left.getWidth() * 0.34f);
        outC = { right.getCentreX(), right.getCentreY() - 10.0f }; outR = amountR * 0.64f;
        {
            auto b = bottom;
            scB = b.removeFromLeft (90);
            const float w = b.getWidth();
            auto mixArea = b.removeFromRight (w * 0.22f);
            mixLabel = mixArea.removeFromLeft (34); { auto mb = mixArea.removeFromLeft (mixArea.getWidth() - 44); mixBar = mb.withSizeKeepingCentre (mb.getWidth(), 9.0f); }
            mixValue = mixArea;
            b.removeFromLeft (w * 0.05f);
            inMeterArea = b.removeFromLeft (b.getWidth() * 0.5f).reduced (12, 0);
            outMeterArea = b.reduced (12, 0);
        }
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        const auto ac = accent();
        const auto st = plugin.settings();
        auto& core = plugin.getCore();
        g.setGradientFill (ColourGradient (Colour (0xff12141b), 0, 0, Colour (0xff0c0d12), 0, (float) getHeight(), false));
        g.fillAll();

        // ---- top bar (the family's)
        g.setColour (Colour (line)); g.fillRect (top.withTop (top.getBottom() - 1));
        iconButton (g, prevB, Icon::prev, false, ac, hoverOf (prevB)); iconButton (g, nextB, Icon::next, false, ac, hoverOf (nextB));
        cardFill (g, presetB, 10.0f, Colour (0x0affffff));
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetB.reduced (12, 0), Justification::centredLeft, true);
        g.setColour (dim); g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")), presetB.reduced (10, 0), Justification::centredRight);
        g.setColour (Colour (0xffd8dce6)); g.setFont (caps (13.0f, 0.32f));
        g.drawText ("MAX COMPRESSOR", top, Justification::centred, false);
        cardFill (g, abB, 9.0f, Colour::fromFloatRGBA (1, 1, 1, 0.04f + 0.04f * hoverOf (abB)));
        g.setColour (Colour (0xff9aa0ae)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawText ((int) plugin.state.getProperty ("abSlot", 0) == 0 ? "A | b" : "a | B", abB, Justification::centred, false);
        iconButton (g, undoB, Icon::undo, false, ac, hoverOf (undoB));
        iconButton (g, redoB, Icon::redo, false, ac, hoverOf (redoB));
        iconButton (g, powerB, Icon::power, plugin.isEnabled(), ac, hoverOf (powerB));

        // ---- panel + header
        g.setColour (Colour (0xff0f1117)); g.fillRoundedRectangle (panel, 18.0f);
        g.setColour (Colour (0x0fffffff)); g.drawRoundedRectangle (panel.reduced (0.5f), 18.0f, 1.0f);
        {
            auto h = header;
            auto dot = h.removeFromLeft (14);
            g.setColour (ac.withAlpha (0.35f)); g.fillEllipse (Rectangle<float> (12, 12).withCentre (dot.getCentre()));
            g.setColour (ac); g.fillEllipse (Rectangle<float> (7, 7).withCentre (dot.getCentre()));
            h.removeFromLeft (6);
            g.setColour (Colour (0xffd6f3ff)); g.setFont (caps (10.5f, 0.3f));
            g.drawText ("MAX COMPRESSOR", h.removeFromLeft (150), Justification::centredLeft, false);
            g.setColour (faint); g.setFont (caps (8.0f, 0.3f));
            g.drawText ("DYNAMICS", h.removeFromLeft (90), Justification::centredLeft, false);
        }
        const int rm = st.ratioMode;
        chip (g, ratioB, rm == 0 ? "RATIO AUTO " + String (core.ratioMeter.load(), 1) + ":1" : "RATIO " + String (MagicComp::ratioValue (rm), 0) + ":1", rm != 0);
        chip (g, kneeB, "SOFT KNEE", st.softKnee);
        chip (g, makeupB, "AUTO MAKEUP", st.autoMakeup);

        paintGraph (g, ac);

        // ---- AMOUNT
        {
            const float a = amountS.v;
            ringKnob (g, amountC, amountR, a, ac, amountHover.v, amountActive.v, 3.0f);
            g.setColour (text); g.setFont (FontOptions (UI::fs (amountR * 0.42f), Font::plain));
            g.drawText (String (roundToInt (a * 100.0f)) + " %", Rectangle<float> (amountR * 2, amountR).withCentre (amountC), Justification::centred, false);
            g.setColour (Colour (0xffcfd6e2)); g.setFont (caps (9.5f, 0.3f));
            g.drawText ("AMOUNT", Rectangle<float> (160, 14).withCentre ({ amountC.x, amountC.y + amountR + 26 }), Justification::centred, false);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText ("threshold " + String (core.thrMeter.load(), 1) + " dB", Rectangle<float> (190, 14).withCentre ({ amountC.x, amountC.y + amountR + 44 }), Justification::centred, false);
        }
        // ---- OUTPUT
        {
            const float v = plugin.output->getCurrentNormalisedValue();
            ringKnob (g, outC, outR, v, Colour (0xffcfd6e2), outHover.v, outActive.v, 2.5f);
            g.setColour (text); g.setFont (FontOptions (UI::fs (15.0f)));
            const float db = plugin.output->getCurrentValue();
            g.drawText ((db > 0.05f ? "+" : "") + String (db, 1), Rectangle<float> (outR * 2, 20).withCentre (outC), Justification::centred, false);
            g.setColour (Colour (0xffcfd6e2)); g.setFont (caps (9.5f, 0.3f));
            g.drawText ("OUTPUT", Rectangle<float> (120, 14).withCentre ({ outC.x, outC.y + outR + 24 }), Justification::centred, false);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (st.autoMakeup ? "make-up +" + String (core.makeupMeter.load(), 1) + " dB" : String ("dB"), Rectangle<float> (160, 14).withCentre ({ outC.x, outC.y + outR + 42 }), Justification::centred, false);
        }
        // ---- characters
        {
            StringArray names; for (int c = 0; c < MagicComp::numChars; ++c) names.add (MagicComp::charName (c));
            charRects = segmented (g, charRow, names, st.character, ac);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (MagicComp::charHint (st.character), hintArea, Justification::centred, false);
        }
        // ---- bottom: sidechain, IN / OUT, mix
        {
            chip (g, scB, st.scHz > 0 ? "SC " + String (roundToInt (st.scHz)) + " Hz" : String ("SC OFF"), st.scHz > 0);
            auto meter = [&] (Rectangle<float> a, const char* lbl, float lin)
            {
                g.setColour (faint); g.setFont (caps (8.0f, 0.3f));
                g.drawText (lbl, a.removeFromLeft (34), Justification::centredLeft, false);
                auto bar = a.withSizeKeepingCentre (a.getWidth(), 5.0f);
                g.setColour (Colour (0xff1a1d26)); g.fillRoundedRectangle (bar, 2.5f);
                const float f = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (lin, -60.0f) + 60.0f) / 60.0f);
                g.setColour (lin > 0.89f ? Colour (0xffff5a4f) : Colour (0xff7fe3a6)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f), 2.5f);
            };
            meter (inMeterArea, "IN", core.inMeter.load());
            meter (outMeterArea, "OUT", core.outMeter.load());
            g.setColour (faint); g.setFont (caps (8.0f, 0.3f)); g.drawText ("MIX", mixLabel, Justification::centredLeft, false);
            g.setColour (Colour (0xff1a1d26)); g.fillRoundedRectangle (mixBar, 4.5f);
            g.setColour (ac.withAlpha (0.55f)); g.fillRoundedRectangle (mixBar.withWidth (jmax (9.0f, mixBar.getWidth() * plugin.mix->getCurrentValue())), 4.5f);
            g.setColour (dim); g.setFont (caps (8.0f, 0.2f));
            g.drawText (String (roundToInt (plugin.mix->getCurrentValue() * 100.0f)) + " %", mixValue, Justification::centredRight, false);
        }
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseExit (const MouseEvent&) override { mousePos = { -100, -100 }; }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        if (prevB.contains (pos) || nextB.contains (pos))
        {
            const int n = (int) MaxCompPlugin::presets().size();
            int i = (int) plugin.state.getProperty ("presetIndex", -1);
            i = ((i < 0 ? 0 : i) + (prevB.contains (pos) ? n - 1 : 1)) % n;
            plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); repaint(); return;
        }
        if (presetB.contains (pos))
        {
            PopupMenu m;
            const auto& ps = MaxCompPlugin::presets();
            for (int i = 0; i < (int) ps.size(); ++i) m.addItem (ps[(size_t) i].name, [this, i] { plugin.state.setProperty ("presetIndex", i, nullptr); plugin.loadPreset (i); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (abB.contains (pos)) { switchAB(); repaint(); return; }
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (ratioB.contains (pos))
        {
            PopupMenu m;
            for (int i = 0; i < MagicComp::numRatios; ++i)
                m.addItem (i == 0 ? String ("Auto (follows Amount)") : String (MagicComp::ratioValue (i), 0) + " : 1", true, plugin.ratioModeV.get() == i,
                           [this, i] { plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor Ratio"); plugin.ratioModeV = i; repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (kneeB.contains (pos)) { um.beginNewTransaction ("Max Compressor Knee"); plugin.softKneeV = ! plugin.softKneeV.get(); repaint(); return; }
        if (makeupB.contains (pos)) { um.beginNewTransaction ("Max Compressor Make-up"); plugin.autoMakeupV = ! plugin.autoMakeupV.get(); repaint(); return; }
        if (scB.contains (pos))
        {
            PopupMenu m;
            for (float hz : { 0.0f, 60.0f, 100.0f, 150.0f, 250.0f })
                m.addItem (hz > 0 ? String (roundToInt (hz)) + " Hz" : String ("Off"), true, std::abs (plugin.scHzV.get() - hz) < 0.5f,
                           [this, hz] { plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor Sidechain"); plugin.scHzV = hz; repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        for (int c = 0; c < charRects.size(); ++c)
            if (charRects[c].contains (pos)) { um.beginNewTransaction ("Max Compressor Character"); plugin.characterV = c; repaint(); return; }
        auto startDrag = [&] (te::AutomatableParameter* p)
        {
            um.beginNewTransaction ("Max Compressor " + p->getParameterName());
            drag.p = p; drag.startY = pos.y; drag.startX = pos.x; drag.start = p->getCurrentNormalisedValue();
            p->parameterChangeGestureBegin();
        };
        if (pos.getDistanceFrom (amountC) < amountR + 14) { startDrag (plugin.amount.get()); return; }
        if (pos.getDistanceFrom (outC) < outR + 14) { startDrag (plugin.output.get()); return; }
        if (mixBar.expanded (4, 8).contains (pos) || mixValue.contains (pos)) { startDrag (plugin.mix.get()); drag.horizontal = true; setMixFrom (pos.x); return; }
        // the threshold line can be dragged on the graph (it moves AMOUNT)
        if (graph.contains (pos) && std::abs (std::abs (pos.y - midOf()) - (midOf() - yOfDb (plugin.getCore().thrMeter.load()))) < 10.0f) { startDrag (plugin.amount.get()); drag.threshold = true; return; }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        if (drag.horizontal) { setMixFrom (e.position.x); repaint(); return; }
        if (drag.threshold)
        {
            const float db = dbOfY (e.position.y);
            drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, -db / 36.0f), sendNotification);
            repaint(); return;
        }
        const float dy = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f);
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + dy), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (drag.p != nullptr) drag.p->parameterChangeGestureEnd();
        drag = {};
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto reset = [] (te::AutomatableParameter* p) { if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification); };
        plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor Default");
        if (e.position.getDistanceFrom (amountC) < amountR + 14) reset (plugin.amount.get());
        else if (e.position.getDistanceFrom (outC) < outR + 14) reset (plugin.output.get());
        else if (mixBar.expanded (4, 8).contains (e.position)) reset (plugin.mix.get());
        repaint();
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        auto nudge = [step] (te::AutomatableParameter* p) { p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + step), sendNotification); };
        if (e.position.getDistanceFrom (amountC) < amountR + 14) nudge (plugin.amount.get());
        else if (e.position.getDistanceFrom (outC) < outR + 14) nudge (plugin.output.get());
        else if (mixBar.expanded (4, 8).contains (e.position)) nudge (plugin.mix.get());
        repaint();
    }

private:
    MaxCompPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> top;
    Rectangle<float> prevB, nextB, presetB, abB, undoB, redoB, powerB, panel, header, ratioB, kneeB, makeupB, graph, charRow, hintArea, bottom,
                     scB, inMeterArea, outMeterArea, mixLabel, mixBar, mixValue;
    Array<Rectangle<float>> charRects;
    Point<float> amountC, outC;
    float amountR = 60, outR = 40;
    Point<float> mousePos { -100, -100 };
    MaxLook::Smooth amountS, amountHover, amountActive, outHover, outActive, grShown;
    struct Drag { te::AutomatableParameter* p = nullptr; float startY = 0, startX = 0, start = 0; bool horizontal = false, threshold = false; } drag;
    float hoverOf (Rectangle<float> r) const { return r.contains (mousePos) ? 1.0f : 0.0f; }

    void timerCallback() override
    {
        amountS.step (plugin.amount->getCurrentValue(), drag.p == plugin.amount.get() ? 0.6f : 0.3f);
        amountHover.step (mousePos.getDistanceFrom (amountC) < amountR + 14 ? 1.0f : 0.0f, 0.3f);
        amountActive.step (drag.p == plugin.amount.get() ? 1.0f : 0.0f, drag.p == plugin.amount.get() ? 0.4f : 0.12f);
        outHover.step (mousePos.getDistanceFrom (outC) < outR + 14 ? 1.0f : 0.0f, 0.3f);
        outActive.step (drag.p == plugin.output.get() ? 1.0f : 0.0f, drag.p == plugin.output.get() ? 0.4f : 0.12f);
        grShown.step (plugin.getCore().grMeter.load(), 0.5f);
        auto& core = plugin.getCore();
        core.inMeter = core.inMeter.load() * 0.85f; core.outMeter = core.outMeter.load() * 0.85f;
        repaint();
    }

    void setMixFrom (float x)
    {
        plugin.mix->setParameter (jlimit (0.0f, 1.0f, (x - mixBar.getX()) / jmax (1.0f, mixBar.getWidth())), sendNotification);
    }
    float midOf() const { return graph.getCentreY() + 16.0f; }
    float halfH() const { return jmin (graph.getBottom() - 14.0f - midOf(), midOf() - graph.getY() - 64.0f); }
    float yOfDb (float db) const { return midOf() - halfH() * halfOf (db); }
    float dbOfY (float y) const { return -42.0f + 42.0f * std::pow (jlimit (0.0f, 1.0f, std::abs (midOf() - y) / jmax (1.0f, halfH())), 1.0f / 1.6f); }

    void chip (Graphics& g, Rectangle<float> r, const String& t, bool on)
    {
        const auto ac = accent();
        const float h = hoverOf (r);
        g.setColour (on ? ac.withAlpha (0.10f + 0.05f * h) : Colour::fromFloatRGBA (1, 1, 1, 0.03f + 0.03f * h)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (on ? ac.withAlpha (0.35f) : Colour (0x12ffffff)); g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
        g.setColour (on ? Colour (0xffcfefff) : MaxLook::dim); g.setFont (MaxLook::caps (8.5f, 0.25f));
        g.drawText (t, r, Justification::centred, false);
    }
    // a thin ring knob with a white dot at the tip; hover lifts it, turning grows the light
    static void ringKnob (Graphics& g, Point<float> c, float r, float frac, Colour col, float hover, float active, float thick)
    {
        const float a0 = MathConstants<float>::pi * 1.25f, a1 = MathConstants<float>::pi * 2.75f;
        const float an = a0 + (a1 - a0) * jlimit (0.0f, 1.0f, frac);
        g.setColour (Colour (0xff0c0e14)); g.fillEllipse (Rectangle<float> (r * 2, r * 2).withCentre (c));
        Path bgArc; bgArc.addCentredArc (c.x, c.y, r, r, 0, a0, a1, true);
        g.setColour (Colour (0xff1e222c).brighter (0.25f * hover)); g.strokePath (bgArc, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
        if (frac > 0.001f)
        {
            Path arc; arc.addCentredArc (c.x, c.y, r, r, 0, a0, an, true);
            for (int k = 3; k >= 1; --k)
            {
                g.setColour (col.withAlpha ((0.05f + 0.06f * active) * (float) (4 - k)));
                g.strokePath (arc, PathStrokeType (thick + (float) k * (3.0f + 2.0f * active), PathStrokeType::curved, PathStrokeType::rounded));
            }
            g.setColour (col); g.strokePath (arc, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const Point<float> tip (c.x + r * std::sin (an), c.y - r * std::cos (an));
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (7.0f + 2.0f * active, 7.0f + 2.0f * active).withCentre (tip));
    }

    // the graph: the voice as mirrored peak bars (as the waveforms in Max AI Studio): the incoming level dim behind,
    // what comes out bright in front, its tips over the threshold white; silence is a hairline; the threshold as two
    // dashed lines (dragged with the mouse), the gain reduction from the top
    float halfOf (float db) const { return std::pow (jlimit (0.0f, 1.0f, (db + 42.0f) / 42.0f), 1.6f); }
    void paintGraph (Graphics& g, Colour ac)
    {
        auto& core = plugin.getCore();
        auto& h = core.history();
        g.setColour (Colour (0xff0a0b10)); g.fillRoundedRectangle (graph, 14.0f);
        g.setColour (Colour (0x0fffffff)); g.drawRoundedRectangle (graph.reduced (0.5f), 14.0f, 1.0f);
        const float scaleW = 36.0f;
        auto plot = graph.withTrimmedRight (scaleW + 12.0f).reduced (12.0f, 0.0f);
        const float midY = midOf(), half = halfH();
        const float pitch = 4.0f, barW = 2.2f;
        const int cols = jmax (2, (int) (plot.getWidth() / pitch));
        const int w = h.write.load (std::memory_order_acquire);
        const int span = jmin (MagicComp::History::size - 1, (int) (cols * 1.2f));
        auto at = [&] (int back) { return (w - 1 - back + MagicComp::History::size * 2) % MagicComp::History::size; };
        const float thr = core.thrMeter.load(), tHalf = half * halfOf (thr);
        // the silence line
        g.setColour (ac.withAlpha (0.35f)); g.fillRect (plot.getX(), midY - 0.5f, plot.getWidth(), 1.0f);
        std::vector<float> grCol ((size_t) cols);
        for (int c = 0; c < cols; ++c)
        {
            const int back0 = (cols - 1 - c) * span / cols, back1 = jmax (back0, (cols - c) * span / cols - 1);
            float lv = -90.0f, gr = 0.0f;
            for (int b = back0; b <= back1; ++b) { lv = jmax (lv, h.level[(size_t) at (b)]); gr = jmax (gr, h.gr[(size_t) at (b)]); }
            grCol[(size_t) c] = gr;
            const float x = plot.getX() + c * pitch;
            const float hin = half * halfOf (lv), hout = half * halfOf (lv - gr + core.makeupMeter.load() * 0.0f);
            if (hin < 1.0f) continue;
            g.setColour (Colours::white.withAlpha (0.10f));                                   // what came in
            g.fillRoundedRectangle (x, midY - hin, barW, hin * 2.0f, barW * 0.5f);
            g.setColour (ac.withAlpha (0.9f));                                                 // what goes out
            g.fillRoundedRectangle (x, midY - hout, barW, hout * 2.0f, barW * 0.5f);
            if (hin > tHalf)                                                                   // the part being pulled down
            {
                g.setColour (Colours::white.withAlpha (0.85f));
                g.fillRoundedRectangle (x, midY - hin, barW, hin - tHalf, barW * 0.5f);
                g.fillRoundedRectangle (x, midY + tHalf, barW, hin - tHalf, barW * 0.5f);
            }
        }
        const float ty = midY - tHalf;
        // the threshold
        {
            Path dashed; const float dl[] = { 4.0f, 5.0f };
            for (float yy : { ty, midY + tHalf })
            {
                Path tl, d; tl.startNewSubPath (plot.getX(), yy); tl.lineTo (plot.getRight(), yy);
                PathStrokeType (1.0f).createDashedStroke (d, tl, dl, 2);
                dashed.addPath (d);
            }
            const bool hot = (std::abs (mousePos.y - ty) < 10.0f || std::abs (mousePos.y - (midY + tHalf)) < 10.0f) && graph.contains (mousePos);
            g.setColour (ac.withAlpha (hot ? 0.95f : 0.6f)); g.fillPath (dashed);
            auto tag = Rectangle<float> (plot.getRight() - 128.0f, jmax (graph.getY() + 4.0f, ty - 24.0f), 120.0f, 18.0f);
            g.setColour (Colour (0xd90a0b10)); g.fillRoundedRectangle (tag, 9.0f);
            g.setColour (ac.withAlpha (0.3f)); g.drawRoundedRectangle (tag.reduced (0.5f), 9.0f, 1.0f);
            g.setColour (ac.withAlpha (0.9f)); g.setFont (MaxLook::caps (8.0f, 0.25f));
            g.drawText ("THRESHOLD " + String (thr, 1), tag, Justification::centred, false);
        }
        // the gain reduction from the top: a glowing line over the same columns
        {
            auto grY = [&] (float gr) { return graph.getY() + 12.0f + gr * 7.0f; };
            Path gp, gf;
            for (int c = 0; c < cols; ++c)
            {
                const Point<float> p (plot.getX() + c * pitch + pitch * 0.5f, grY (grCol[(size_t) c]));
                if (c == 0) { gp.startNewSubPath (p); gf.startNewSubPath (p.x, graph.getY() + 12.0f); }
                else gp.lineTo (p);
                gf.lineTo (p);
            }
            gf.lineTo (plot.getX() + (cols - 1) * pitch + pitch * 0.5f, graph.getY() + 12.0f); gf.closeSubPath();
            g.setColour (ac.withAlpha (0.10f)); g.fillPath (gf);
            g.setColour (ac.withAlpha (0.25f)); g.strokePath (gp, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (ac); g.strokePath (gp, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        // the GR column at the right edge and the number
        const float grNow = grShown.v;
        auto col = Rectangle<float> (graph.getRight() - scaleW - 12.0f, graph.getY() + 14.0f, 6.0f, graph.getHeight() - 28.0f);
        g.setColour (Colour (0xff1a1d26)); g.fillRoundedRectangle (col, 3.0f);
        g.setColour (ac); g.fillRoundedRectangle (col.withHeight (jmin (col.getHeight(), grNow * 7.0f)), 3.0f);
        auto box = Rectangle<float> (graph.getX() + 10.0f, graph.getBottom() - 56.0f, 150.0f, 46.0f);
        g.setColour (Colour (0xe00a0b10)); g.fillRoundedRectangle (box, 10.0f);
        g.setColour (MaxLook::dim); g.setFont (MaxLook::caps (8.0f, 0.25f));
        g.drawText ("GAIN REDUCTION", box.reduced (10, 6).removeFromTop (12), Justification::centredLeft, false);
        g.setColour (ac); g.setFont (FontOptions (UI::fs (19.0f), Font::bold));
        g.drawText ((grNow > 0.05f ? "-" : "") + String (grNow, 1) + " dB", box.reduced (10, 4).removeFromBottom (24), Justification::centredLeft, false);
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
            plugin.edit.getUndoManager().beginNewTransaction ("Max Compressor A / B");
            for (auto& nv : obj->getProperties()) plugin.state.setProperty (nv.name, nv.value, plugin.getUndoManager());
            for (auto p : plugin.getAutomatableParameters()) p->updateFromAttachedValue();
        }
        plugin.state.setProperty ("abSlot", cur == 0 ? 1 : 0, nullptr);
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxCompPlugin::createEditor() { return std::make_unique<MaxCompEditor> (*this); }
