#pragma once
// Max Breath (built-in plug-in): breaths in a vocal brought down while it plays. The work is mspitch::BreathControl
// (standard C++, the same core goes into the V2 plug-in); this file is the Tracktion plug-in and a first simple
// window (the designed one comes later, after its mockup).
#include "Common.h"
#include "mspitch/dsp/BreathControl.h"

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
        add (maxCut, maxCutV, "maxCut", "Max cut", { 0.0f, 30.0f, 0.5f }, 24.0f, [] (float v) { return "-" + String (v, 1) + " dB"; });
        add (sensitivity, sensitivityV, "sensitivity", "Sensitivity", { 0.0f, 1.0f }, 0.5f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        listenV.referTo (state, "listen", um, false);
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
    double getLatencySeconds() override                 { return mspitch::BreathControl::lookaheadSeconds; }
    double getTailLength() const override               { return mspitch::BreathControl::lookaheadSeconds; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        core.set (settings());
        core.prepare (info.sampleRate, info.blockSizeSamples);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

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
        te::copyPropertiesToCachedValues (v, underV, maxCutV, sensitivityV, listenV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    mspitch::BreathControl::Settings settings() const
    {
        mspitch::BreathControl::Settings s;
        s.underDb = under->getCurrentValue();
        s.maxCutDb = maxCut->getCurrentValue();
        s.sensitivity = sensitivity->getCurrentValue();
        s.listen = listenV.get();
        return s;
    }
    mspitch::BreathControl& getCore() { return core; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr under, maxCut, sensitivity;
    CachedValue<float> underV, maxCutV, sensitivityV;
    CachedValue<bool> listenV;

private:
    mspitch::BreathControl core;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxBreathPlugin)
};

inline const char* MaxBreathPlugin::xmlTypeName = "MaxBreath";

//==============================================================================
// A first window: three knobs, Listen, and the last 4 s of what it did (dB taken off, violet where a breath was).
class MaxBreathEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxBreathEditor (MaxBreathPlugin& p) : plugin (p)
    {
        auto knob = [&] (Slider& s, te::AutomatableParameter::Ptr par)
        {
            s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle (Slider::TextBoxBelow, false, 90, 20);
            const auto r = par->getValueRange();
            s.setRange (r.getStart(), r.getEnd(), 0.0);
            s.setValue (par->getCurrentValue(), dontSendNotification);
            s.textFromValueFunction = [par] (double v) { return par->valueToString ((float) v); };
            s.valueFromTextFunction = [] (const String& t) { return (double) t.retainCharacters ("0123456789.").getFloatValue(); };
            s.updateText();
            s.setColour (Slider::rotarySliderFillColourId, accent());
            s.setColour (Slider::rotarySliderOutlineColourId, Colour (0xff2a2f4a));
            s.setColour (Slider::thumbColourId, Colours::white);
            s.setColour (Slider::textBoxTextColourId, Colours::white.withAlpha (0.9f));
            s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            s.onDragStart = [par] { par->parameterChangeGestureBegin(); };
            s.onDragEnd = [par] { par->parameterChangeGestureEnd(); };
            s.onValueChange = [par, &s] { par->setParameter ((float) s.getValue(), sendNotification); };
            s.setDoubleClickReturnValue (true, par->getDefaultValue().value_or (par->getCurrentValue()));
            addAndMakeVisible (s);
        };
        knob (underK, plugin.under);
        knob (maxCutK, plugin.maxCut);
        knob (sensK, plugin.sensitivity);
        listenB.setClickingTogglesState (true);
        listenB.setToggleState (plugin.listenV.get(), dontSendNotification);
        listenB.setColour (TextButton::buttonOnColourId, accent());
        listenB.setColour (TextButton::buttonColourId, Colour (0xff1c2036));
        listenB.setTooltip ("Hear only what it takes for a breath");
        listenB.onClick = [this] { plugin.listenV = listenB.getToggleState(); };
        addAndMakeVisible (listenB);
        constrainer.setMinimumSize (440, 300);
        setSize (560, 330);
        startTimerHz (30);
    }

    static Colour accent() { return Colour (0xff9d7bff); }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        r.removeFromTop (28);
        graph = r.removeFromTop (130).toFloat();
        r.removeFromTop (12);
        auto row = r;
        listenB.setBounds (row.removeFromRight (96).withSizeKeepingCentre (96, 30));
        row.removeFromRight (8);
        const int w = row.getWidth() / 3;
        underK.setBounds (row.removeFromLeft (w).withTrimmedTop (16));
        maxCutK.setBounds (row.removeFromLeft (w).withTrimmedTop (16));
        sensK.setBounds (row.withTrimmedTop (16));
        knobLabels = { underK.getBounds(), maxCutK.getBounds(), sensK.getBounds() };
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff0d1120));
        g.setColour (Colours::white);
        g.setFont (FontOptions (16.0f, Font::bold));
        g.drawText ("Max Breath", 16, 10, 200, 22, Justification::centredLeft);
        auto& c = plugin.getCore();
        g.setFont (FontOptions (12.0f));
        g.setColour (Colours::white.withAlpha (0.6f));
        g.drawText ("Breaths found: " + String (c.breathsFound.load()) + "    Voice: "
                        + (c.voiceDb.load() > -99.0f ? String (c.voiceDb.load(), 1) + " dB" : String ("listening...")),
                    getWidth() - 336, 10, 320, 22, Justification::centredRight);

        // the last 4 s: 0 dB at the top, -30 dB at the bottom
        g.setColour (Colour (0xff151a2e)); g.fillRoundedRectangle (graph, 6.0f);
        g.setColour (Colours::white.withAlpha (0.08f));
        for (int db : { -6, -12, -18, -24 })
        {
            const float y = graph.getY() + graph.getHeight() * (float) -db / 30.0f;
            g.drawHorizontalLine ((int) y, graph.getX() + 4, graph.getRight() - 4);
        }
        const int n = mspitch::BreathControl::historySize, pos = c.historyPos.load();
        Path p; p.startNewSubPath (graph.getX(), graph.getY());
        for (int i = 0; i < n; ++i)
        {
            const float v = jlimit (-30.0f, 0.0f, c.history[(pos + i) % n].load());
            p.lineTo (graph.getX() + graph.getWidth() * (float) i / (float) (n - 1), graph.getY() + graph.getHeight() * -v / 30.0f);
        }
        p.lineTo (graph.getRight(), graph.getY()); p.closeSubPath();
        g.setColour (accent().withAlpha (0.35f)); g.fillPath (p);
        g.setColour (accent()); g.strokePath (p, PathStrokeType (1.5f));
        g.setColour (Colours::white.withAlpha (0.45f));
        g.drawText ("dB taken off breaths (last 4 s)", graph.reduced (8, 4), Justification::bottomLeft);

        g.setColour (Colours::white.withAlpha (0.7f));
        const char* names[] = { "Under the voice", "Max cut", "Sensitivity" };
        for (int i = 0; i < 3; ++i)
            g.drawText (names[i], knobLabels[(size_t) i].withHeight (16).translated (0, -16), Justification::centred);
    }

private:
    MaxBreathPlugin& plugin;
    Slider underK, maxCutK, sensK;
    TextButton listenB { "Listen" };
    Rectangle<float> graph;
    std::array<Rectangle<int>, 3> knobLabels;
    ComponentBoundsConstrainer constrainer;

    void timerCallback() override
    {
        auto sync = [] (Slider& s, te::AutomatableParameter::Ptr par)
        {
            if (! s.isMouseButtonDown() && std::abs (s.getValue() - par->getCurrentValue()) > 1e-4)
                s.setValue (par->getCurrentValue(), dontSendNotification);
        };
        sync (underK, plugin.under); sync (maxCutK, plugin.maxCut); sync (sensK, plugin.sensitivity);
        if (listenB.getToggleState() != plugin.listenV.get()) listenB.setToggleState (plugin.listenV.get(), dontSendNotification);
        repaint();
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxBreathPlugin::createEditor() { return std::make_unique<MaxBreathEditor> (*this); }
