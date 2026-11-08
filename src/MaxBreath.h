#pragma once
// Max Breath (built-in plug-in): breaths in a vocal brought down while it plays. The work is maxdsp::BreathControl
// (standard C++, the same core goes into the V2 plug-in); this file is the Tracktion plug-in and its window
// (the approved mockup design/maxbreath_mock2.png: the app's dark greys, violet only where a breath is).
#include "Common.h"
#include "MaxLook.h"
#include "MaxModule.h"
#include "maxdsp/BreathControl.h"

class MaxBreathPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Breath"; }
    static const char* xmlTypeName;

    MaxBreathPlugin (te::PluginCreationInfo info) : Plugin (info)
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
        add (under, underV, "under", "Under the voice", { 15.0f, 50.0f, 0.5f }, 30.0f, [] (float v) { return String (v, 1) + " dB"; });
        // "maxCut" (the id old projects keep) is now Reduce: every breath goes down at least this much (2026-11-08: the
        // old meaning - only a cap - left most breaths as they were)
        add (maxCut, maxCutV, "maxCut", "Reduce", { 0.0f, 30.0f, 0.5f }, 12.0f, [] (float v) { return "-" + String (v, 1) + " dB"; });
        add (sensitivity, sensitivityV, "sensitivity", "Sensitivity", { 0.0f, 1.0f }, 0.5f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        listenV.referTo (state, "listen", um, false);
        learnV.referTo (state, "learn", um, true);
    }
    ~MaxBreathPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Breath"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    // the look-ahead: the host plays the track earlier by this much, so nothing is late
    double getLatencySeconds() override                 { return maxdsp::BreathControl::lookaheadSeconds; }
    double getTailLength() const override               { return maxdsp::BreathControl::lookaheadSeconds; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        core.set (settings());
        core.prepare (info.sampleRate, info.blockSizeSamples);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        ScopedNoDenormals noDenormals;
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        // the look-ahead is reported as latency even when bypassed, so bypassed the dry signal is just as late
        // (fed all the time, so switching is clean)
        const int L = core.latencySamples();
        for (auto& d : bypassLine) if ((int) d.size() != L) { d.assign ((size_t) jmax (1, L), 0.0f); bypassPos = 0; }
        if (! isEnabled())
        {
            int p = bypassPos;
            for (int i = 0; i < rc.bufferNumSamples; ++i, p = (p + 1) % (int) bypassLine[0].size())
                for (int c = 0; c < nch; ++c)
                {
                    auto& d = bypassLine[(size_t) c];
                    const float v = buf.getSample (c, rc.bufferStartSample + i);
                    buf.setSample (c, rc.bufferStartSample + i, d[(size_t) p]); d[(size_t) p] = v;
                }
            bypassPos = p;
            return;
        }
        {
            int p = bypassPos;
            for (int i = 0; i < rc.bufferNumSamples; ++i, p = (p + 1) % (int) bypassLine[0].size())
                for (int c = 0; c < nch; ++c) bypassLine[(size_t) c][(size_t) p] = buf.getSample (c, rc.bufferStartSample + i);
            bypassPos = p;
        }
        core.set (settings());
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, underV, maxCutV, sensitivityV, listenV, learnV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    maxdsp::BreathControl::Settings settings() const
    {
        maxdsp::BreathControl::Settings s;
        s.underDb = under->getCurrentValue();
        s.reduceDb = maxCut->getCurrentValue();
        s.sensitivity = sensitivity->getCurrentValue();
        s.listen = listenV.get();
        s.learn = learnV.get();
        return s;
    }

    struct Preset { const char* name; float under, maxCut, sensitivity; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Natural Vocal", 30.0f, 12.0f, 0.50f },
            { "Gentle",        24.0f,  6.0f, 0.40f },
            { "Clean Pop",     35.0f, 15.0f, 0.55f },
            { "Rap Tight",     40.0f, 20.0f, 0.60f },
            { "Podcast",       32.0f, 15.0f, 0.50f },
            { "Ballad Air",    20.0f,  4.0f, 0.45f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        edit.getUndoManager().beginNewTransaction (String ("Max Breath Preset: ") + p.name);
        under->setParameter (p.under, sendNotification);
        maxCut->setParameter (p.maxCut, sendNotification);
        sensitivity->setParameter (p.sensitivity, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
    }
    maxdsp::BreathControl& getCore() { return core; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr under, maxCut, sensitivity;
    CachedValue<float> underV, maxCutV, sensitivityV;
    CachedValue<bool> listenV, learnV;

private:
    maxdsp::BreathControl core;
    std::array<std::vector<float>, 2> bypassLine;
    int bypassPos = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxBreathPlugin)
};

inline const char* MaxBreathPlugin::xmlTypeName = "MaxBreath";


//==============================================================================
// The window in the module look (design/module_breath.png, approved 2026-11-07): Auto-learn, Listen, the breath map
// on the glass display, Under the voice (big), Reduce, Sensitivity. Violet accent.
class MaxBreathEditor : public MaxModule::Editor
{
public:
    explicit MaxBreathEditor (MaxBreathPlugin& p) : Editor (p, "Breath", Colour (0xff7a3cff), 700, 350), plugin (p)
    {
        presetNames = [] { StringArray n; for (auto& q : MaxBreathPlugin::presets()) n.add (q.name); return n; };
        loadPreset = [this] (int i) { plugin.loadPreset (i); };
        addButton ({ 30, 70, 140, 34 }, [this] { return String (plugin.learnV.get() ? "Auto-learn on" : "Auto-learn off"); }, [this] { return plugin.learnV.get(); },
                   [this] { plugin.learnV = ! plugin.learnV.get(); }, "Voice & room");
        addButton ({ 530, 70, 140, 34 }, [] { return String ("Listen"); }, [this] { return plugin.listenV.get(); },
                   [this] { plugin.listenV = ! plugin.listenV.get(); }, "Breaths only");
        auto& u = addKnob (Rectangle<float> (92, 92).withCentre ({ 350, 230 }), plugin.under.get(), "Under the voice", true);
        u.value = [this] { return String (roundToInt (plugin.under->getCurrentValue())) + " dB"; };
        auto& m = addKnob (Rectangle<float> (52, 52).withCentre ({ 130, 236 }), plugin.maxCut.get(), "Reduce");
        m.value = [this] { return MaxModule::u8 ("\xe2\x88\x92") + String (roundToInt (plugin.maxCut->getCurrentValue())) + " dB"; };
        addKnob (Rectangle<float> (52, 52).withCentre ({ 570, 236 }), plugin.sensitivity.get(), "Sensitivity");
    }

private:
    MaxBreathPlugin& plugin;
    Rectangle<float> display { 200, 56, 300, 100 };
    Rectangle<float> liveArea() const override { return display.expanded (4.0f); }

    void paintDisplay (Graphics& g) override
    {
        using namespace MaxModule;
        auto& core = plugin.getCore();
        glass (g, display, accent);
        const auto light = accent.withSaturation (0.45f).brighter (0.8f);
        caps (g, u8 ("Breath map \xc2\xb7 6 s"), Rectangle<float> (display.getX() + 16, display.getY() + 10, 150, 14), light, 9.0f, Justification::centredLeft);
        const int n = core.breathsFound.load();
        const String stat = core.learned.load() ? String (n) + (n == 1 ? " breath" : " breaths") + (n > 0 ? u8 (" \xc2\xb7 ") + dbText (core.avgCutDb.load()) + " dB" : String())
                                                 : String ("Learning the voice");
        caps (g, stat, Rectangle<float> (display.getRight() - 176, display.getY() + 10, 160, 14), text2(), 9.0f, Justification::centredRight);
        // the map: the last 6 s, newest on the right; violet = a breath (taken down)
        const auto area = Rectangle<float> (display.getX() + 16, display.getY() + 30, display.getWidth() - 32, display.getHeight() - 40);
        const int N = 600, H = maxdsp::BreathControl::historySize, pos = core.historyPos.load();
        auto ent = [&] (int i) { return (pos - N + i + H * 4) % H; };
        const float mid = area.getCentreY(), half = area.getHeight() * 0.5f;
        // capsules where a breath was
        int runStart = -1;
        for (int i = 0; i <= N; ++i)
        {
            const bool b = i < N && core.historyMask[ent (i)].load() > 0.5f;
            if (b && runStart < 0) runStart = i;
            if (! b && runStart >= 0)
            {
                const float x0 = area.getX() + area.getWidth() * (float) runStart / N, x1 = area.getX() + area.getWidth() * (float) i / N;
                g.setColour (accent.withAlpha (0.22f)); g.fillRoundedRectangle (Rectangle<float> (x0 - 2, area.getY() - 2, x1 - x0 + 4, area.getHeight() + 4), 6.0f);
                runStart = -1;
            }
        }
        for (float x = area.getX(); x < area.getRight() - 1.0f; x += 3.0f)
        {
            const int i0 = (int) ((x - area.getX()) / area.getWidth() * N), i1 = jmax (i0 + 1, (int) ((x + 3.0f - area.getX()) / area.getWidth() * N));
            float pk = -100.0f, mk = 0.0f;
            for (int i = i0; i < jmin (N, i1); ++i) { const int e = ent (i); pk = jmax (pk, core.historyPeak[e].load()); mk = jmax (mk, core.historyMask[e].load()); }
            const float a = half * jlimit (0.0f, 1.0f, (pk + 60.0f) / 60.0f);
            if (a < 0.5f) continue;
            g.setColour (mk > 0.5f ? light : Colour (0xffcfd2da).withAlpha (0.75f));
            g.fillRect (x, mid - a, 1.8f, a * 2.0f);
        }
    }
    static String dbText (float v)
    {
        if (std::abs (v) < 0.05f) return "0";
        return (v < 0 ? MaxModule::u8 ("\xe2\x88\x92") : String ("+")) + String (std::abs (v), 1);
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxBreathPlugin::createEditor() { return std::make_unique<MaxBreathEditor> (*this); }
