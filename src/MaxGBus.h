#pragma once
// Max G-Bus (built-in plug-in): a console-style stereo bus compressor. The sound is maxdsp::GBus, fitted to Plugin Lab
// measurements of the reference (every knob across its range; docs/gbus.md: voice null median -27.7 dB over 57 settings).
// Its 32 factory settings were read from the reference's panels (maxdsp/GBusPresets.h). The window is our own drawing in
// the console style (design/max_gbus.png, approved 2026-11-10 "Bo'ladi"): no other maker's name, logo or artwork.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "maxdsp/GBus.h"
#include "maxdsp/GBusPresets.h"

class MaxGBusPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max G-Bus"; }
    static const char* xmlTypeName;

    MaxGBusPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        std::function<float (const String&)> num = MaxType::number;
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, r.interval == 1.0f ? MaxType::steps (roundToInt (r.end - r.start) + 1, toS) : num);   // (2026-12-26, plugins-14)
            p->attachToCurrentValue (v);
        };
        auto db = [] (float v) { return (v > 0.05f ? "+" : "") + String (v, 1) + " dB"; };
        add (threshold, thresholdV, "threshold", "Threshold", { -15.0f, 15.0f }, 0.0f, db);
        add (makeup, makeupV, "makeup", "Make-Up", { 0.0f, 15.0f }, 3.1f, db);
        add (attack, attackV, "attack", "Attack", { 0.0f, 5.0f, 1.0f }, 2.0f, [] (float v)
             { return String (maxdsp::GBus::attackSteps[(size_t) jlimit (0, 5, roundToInt (v))], 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " ms"; });
        add (release, releaseV, "release", "Release", { 0.0f, 4.0f, 1.0f }, 4.0f, [] (float v)
             { const int i = jlimit (0, 4, roundToInt (v)); return i == 4 ? String ("Auto") : String (maxdsp::GBus::releaseSteps[(size_t) i], 1) + " s"; });
        add (ratio, ratioV, "ratio", "Ratio", { 0.0f, 2.0f, 1.0f }, 0.0f, [] (float v)
             { return String ((int) maxdsp::GBus::ratioSteps[(size_t) jlimit (0, 2, roundToInt (v))]) + ":1"; });
        NormalisableRange<float> rate (1.0f, 60.0f); rate.setSkewForCentre (10.0f);
        add (fadeRate, fadeRateV, "fadeRate", "Fade Rate", rate, 24.8f, [] (float v) { return String (v, v < 10 ? 1 : 0) + " s"; });
        inV.referTo (state, "in", um, true);
        fadeV.referTo (state, "fadeOut", um, false);
        // (2026-12-26, plugins-42) AUTO FADE and IN can be automated
        auto onOff = [] (float v) { return String (v > 0.5f ? "On" : "Off"); };
        fade = addParam ("fadeOut", "Auto Fade", { 0.0f, 1.0f, 1.0f }, onOff, MaxType::steps (2, onOff)); fade->attachToCurrentValue (fadeV);
        in = addParam ("in", "In", { 0.0f, 1.0f, 1.0f }, onOff, MaxType::steps (2, onOff)); in->attachToCurrentValue (inV);
    }
    ~MaxGBusPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "G-Bus"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override { sr = info.sampleRate; monoBuf.setSize (1, jmax (1024, info.blockSizeSamples)); comp.prepare (sr); lastKnobs = {}; known = false; sound4 = MaxState::version (state) >= 4; }
    void deinitialise() override {}
    void reset() override { comp.reset(); }

    maxdsp::GBus::Knobs knobs() const
    {
        maxdsp::GBus::Knobs k;
        k.thresholdDb = threshold->getCurrentValue();
        k.makeupDb = makeup->getCurrentValue();
        k.attack = jlimit (0, 5, roundToInt (attack->getCurrentValue()));
        k.release = jlimit (0, 4, roundToInt (release->getCurrentValue()));
        k.ratio = jlimit (0, 2, roundToInt (ratio->getCurrentValue()));
        k.fadeSeconds = fadeRate->getCurrentValue();
        // (a render starts at full level: a fade that was only pressed belongs to the moment it was pressed, an automated one to the song)
        k.fadeOut = fade->getCurrentValue() > 0.5f && (! rendering || fade->isAutomationActive());
        k.in = in->getCurrentValue() > 0.5f;
        return k;
    }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) { grShown = 0.0f; return; }
        ScopedNoDenormals noDenormals; rendering = rc.isRendering;
        processRange (*rc.destBuffer, rc.bufferStartSample, rc.bufferNumSamples);
    }
    void preview (AudioBuffer<float>& b, double rate)
    {
        if (std::abs (rate - sr) > 0.5) { sr = rate; comp.prepare (sr); known = false; }
        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i));
    }
    void processRange (AudioBuffer<float>& buf, int start, int n)
    {
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0 || n <= 0) return;
        const auto k = knobs();
        comp.setSoftIn (sound4 || ! in->isAutomationActive());      // (app6-8; a project from before with a drawn curve on IN keeps what it had)
        if (! known || ! same (k, lastKnobs)) { comp.setKnobs (k); lastKnobs = k; known = true; }
        float* ch[2] = { buf.getWritePointer (0, start), nch > 1 ? buf.getWritePointer (1, start) : nullptr };
        if (nch == 1)
        {
            // a mono track: the same signal on both sides of the stereo-linked detector
            if (monoBuf.getNumSamples() < n) monoBuf.setSize (1, n, false, false, true);
            monoBuf.copyFrom (0, 0, buf, 0, start, n);
            float* two[2] = { buf.getWritePointer (0, start), monoBuf.getWritePointer (0) };
            comp.process (two, 2, n);
        }
        else comp.process (ch, 2, n);
        grShown = k.in ? comp.grDb.load() : 0.0f;               // (2026-12-26, plugins-35)
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, thresholdV, makeupV, attackV, releaseV, ratioV, fadeRateV);
        te::copyPropertiesToCachedValues (v, inV, fadeV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    static int numPresets() { return (int) maxdsp::gbusPresets().size(); }
    void loadPreset (int i)
    {
        if (i < 0 || i >= numPresets()) return;
        const auto& p = maxdsp::gbusPresets()[(size_t) i];
        MaxUndo::begin (*this, String ("Max G-Bus Preset: ") + p.name);
        threshold->setParameter ((float) p.thresholdDb, sendNotification);
        makeup->setParameter ((float) p.makeupDb, sendNotification);
        attack->setParameter ((float) p.attack, sendNotification);
        release->setParameter ((float) p.release, sendNotification);
        ratio->setParameter ((float) p.ratio, sendNotification);
        fade->setParameter (0.0f, sendNotification); in->setParameter (1.0f, sendNotification);       // (2026-12-26, app6-9) a preset is heard
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, getUndoManager());
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr threshold, makeup, attack, release, ratio, fadeRate, fade, in;
    bool rendering = false;
    CachedValue<float> thresholdV, makeupV, attackV, releaseV, ratioV, fadeRateV;
    CachedValue<bool> inV, fadeV;
    std::atomic<float> grShown { 0.0f };       // gain reduction, dB (>= 0), for the meter

private:
    static bool same (const maxdsp::GBus::Knobs& a, const maxdsp::GBus::Knobs& b)
    {
        return a.thresholdDb == b.thresholdDb && a.makeupDb == b.makeupDb && a.attack == b.attack && a.release == b.release
            && a.ratio == b.ratio && a.fadeSeconds == b.fadeSeconds && a.fadeOut == b.fadeOut && a.in == b.in;
    }
    maxdsp::GBus comp;
    maxdsp::GBus::Knobs lastKnobs;
    bool known = false, sound4 = true;
    AudioBuffer<float> monoBuf;
    double sr = 48000.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxGBusPlugin)
};

inline const char* MaxGBusPlugin::xmlTypeName = "MaxGBus";

//==============================================================================
// The Max G-Bus window (design/max_gbus.png): a grained grey console panel lit from the upper left, a raised meter
// housing with a recessed black face and glass (gain reduction 0..20 dB), knurled grey knobs with soft shadows, the
// frame line, IN lit warm, AUTO FADE unlit until pressed. A slim bar on top for the presets, A/B-free (undo works).
class MaxGBusEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGBusEditor (MaxGBusPlugin& p) : plugin (p)
    {
        setSize (W, H);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    static constexpr int W = 440, H = 712, barH = 30;
    static constexpr float S = 440.0f / 660.0f;          // the mockup's panel (660 px wide) to the window

    // a mockup coordinate (panel px) on the window
    static Point<float> at (float x, float y) { return { x * S, barH + y * S }; }

    struct KnobSpec { const char* label; float x, y; int param; float a0, a1; };    // a0..a1: the pointer's sweep (deg, 0 = right, clockwise)
    // mockup positions; sweeps as the knob scales are drawn
    const std::array<KnobSpec, 6>& knobs() const
    {
        static const std::array<KnobSpec, 6> k { {
            { "THRESHOLD",  177, 409, 0, 135, 405 },
            { "MAKE-UP",    422, 409, 1, 135, 405 },
            { "ATTACK - mS", 178, 562, 2, 150, 390 },
            { "RELEASE - S", 422, 562, 3, 165, 375 },
            { "RATIO",      177, 727, 4, 225, 315 },
            { "RATE - S",   179, 932, 5, 135, 405 },
        } };
        return k;
    }
    te::AutomatableParameter* paramOf (int i) const
    {
        switch (i)
        {
            case 0: return plugin.threshold.get(); case 1: return plugin.makeup.get(); case 2: return plugin.attack.get();
            case 3: return plugin.release.get();   case 4: return plugin.ratio.get();  default: return plugin.fadeRate.get();
        }
    }
    static int stepsOf (int i) { return i == 2 ? 6 : i == 3 ? 5 : i == 4 ? 3 : 0; }
    static float knobR() { return 31.0f * S; }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        if (back.isNull()) back = buildBack();
        g.drawImage (back, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);

        // the bar: power, the preset, prev / next
        const Colour barText (0xffe8e8ec), barDim (0xff8a8b93);
        lamp (g, powerC, Colour (0xffff1a2e), plugin.isEnabled(), 3.6f);
        g.setFont (FontOptions (12.0f)); g.setColour (prevR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
        g.setColour (nextR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
        g.setColour (Colour (0xff202127).brighter (presetR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 4);
        g.setFont (FontOptions (11.0f)); g.setColour (barText);
        g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()), presetR.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
        for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", (int) plugin.state.getProperty ("abSlot", 0) == 0 }, { bR, "B", (int) plugin.state.getProperty ("abSlot", 0) == 1 } })
        {
            g.setColour (on ? Colour (0xff34353d) : Colour (0xff202127)); g.fillRoundedRectangle (r, 3); g.setFont (FontOptions (11.0f, Font::bold));
            g.setColour (on ? Colours::white : barDim); g.drawText (t, r, Justification::centred, false);
        }
        g.setFont (FontOptions (12.0f)); g.setColour (MaxUndo::ink (plugin, false, undoR.contains (mousePos)));
        g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
        g.setColour (MaxUndo::ink (plugin, true, redoR.contains (mousePos)));
        g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);

        // the needle: gain reduction 0..20 dB on the arc
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (faceR.toNearestInt());
            const float a = meterAngle (needle.pos);
            const float len = pivotLen;
            const Point<float> tip (pivot.x + len * std::cos (a), pivot.y + len * std::sin (a));
            g.setColour (Colours::black.withAlpha (0.45f));
            g.drawLine (Line<float> (pivot.translated (1.5f, 2.0f), tip.translated (1.5f, 2.0f)), 1.6f);
            g.setColour (Colour (0xfff2efe6));
            g.drawLine (Line<float> (pivot, tip), 1.5f);
            // the glass: a soft highlight across the upper part
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), faceR.getX(), faceR.getY(),
                                               Colours::white.withAlpha (0.0f), faceR.getX(), faceR.getCentreY(), false));
            g.fillRect (faceR.withHeight (faceR.getHeight() * 0.5f));
        }

        // the knobs (cached bodies; the pointer live)
        for (int i = 0; i < 6; ++i)
        {
            const auto& k = knobs()[(size_t) i];
            auto* p = paramOf (k.param);
            const float frac = p->getCurrentNormalisedValue();
            knobAt (g, KnobKind::aluminium, at (k.x, k.y), knobR(), k.a0 + (k.a1 - k.a0) * frac);
        }

        // IN: lit warm when in; AUTO FADE: lit while fading
        button (g, inR, "IN", plugin.in->getCurrentValue() > 0.5f);
        button (g, fadeR, "AUTO\nFADE", plugin.fade->getCurrentValue() > 0.5f);
        if (drag.p != nullptr)                                 // (2026-12-26, plugins-41: the panel prints no values)
            for (auto& k : knobs()) if (paramOf (k.param) == drag.p) MaxLook::bubble (g, at (k.x, k.y).translated (0, -knobR() - 18.0f), drag.p->getCurrentValueAsString(), 1.0f);
    }

    void resized() override
    {
        powerC = { 16.0f, barH * 0.5f };
        prevR = { 30.0f, 6.0f, 18.0f, 18.0f };
        presetR = { 50.0f, 5.0f, 200.0f, 20.0f };
        nextR = { 252.0f, 6.0f, 18.0f, 18.0f };
        aR = { 282.0f, 5.0f, 22.0f, 20.0f }; bR = { 308.0f, 5.0f, 22.0f, 20.0f };
        undoR = { (float) W - 54.0f, 6.0f, 18.0f, 18.0f };
        redoR = { (float) W - 32.0f, 6.0f, 18.0f, 18.0f };
        faceR = Rectangle<float> (at (167, 60), at (437, 202));
        pivot = at (302, 275);
        pivotLen = 170.0f * S;
        inR = Rectangle<float> (125.0f * S, 125.0f * S).withCentre (at (422, 729));
        fadeR = Rectangle<float> (125.0f * S, 125.0f * S).withCentre (at (422, 937));
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        const int n = MaxGBusPlugin::numPresets();
        const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
        if (prevR.contains (pos)) { plugin.loadPreset (((cur < 0 ? 0 : cur) + n - 1) % n); repaint(); return; }
        if (nextR.contains (pos)) { plugin.loadPreset (((cur < 0 ? -1 : cur) + 1) % n); repaint(); return; }
        if (presetR.contains (pos) || e.mods.isPopupMenu())
        {
            PopupMenu m;
            for (int i = 0; i < n; ++i) m.addItem (maxdsp::gbusPresets()[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (undoR.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (aR.contains (pos) || bR.contains (pos)) { MaxAB::switchTo (plugin, bR.contains (pos) ? 1 : 0); repaint(); return; }     // (2026-12-26, plugins-40)
        if (e.mods.isCommandDown())
            if (auto i = knobIndex (pos); i >= 0) { auto* p = paramOf (knobs()[(size_t) i].param); MaxType::open (*this, plugin, p, pos, "Max G-Bus " + p->getParameterName()); return; }
        if (pos.getDistanceFrom (powerC) < 12) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (inR.contains (pos)) { MaxUndo::begin (plugin, "Max G-Bus In"); plugin.in->setParameter (plugin.in->getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); repaint(); return; }
        if (fadeR.contains (pos)) { MaxUndo::begin (plugin, "Max G-Bus Auto Fade"); plugin.fade->setParameter (plugin.fade->getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification); repaint(); return; }
        if (auto i = knobIndex (pos); i >= 0)
        {
            MaxUndo::begin (plugin, "Max G-Bus");
            drag.p = paramOf (knobs()[(size_t) i].param); drag.steps = stepsOf (knobs()[(size_t) i].param);
            drag.startY = pos.y; drag.start = drag.p->getCurrentNormalisedValue();
            drag.p->parameterChangeGestureBegin();
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        // a stepped knob moves a step per 18 px; a continuous one 0.5 % per px (Shift: fine)
        const float dy = drag.startY - e.position.y;
        float v = drag.steps > 0 ? drag.start + std::round (dy / 18.0f) / (float) (drag.steps - 1)
                                 : drag.start + FineDrag::up (e) * 0.005f;
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, v), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag.p != nullptr) drag.p->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto i = knobIndex (e.position); i >= 0)
        {
            auto* p = paramOf (knobs()[(size_t) i].param);
            MaxUndo::begin (plugin, "Max G-Bus Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
            repaint();
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto i = knobIndex (e.position); i >= 0)
        {
            auto* p = paramOf (knobs()[(size_t) i].param);
            const int steps = stepsOf (knobs()[(size_t) i].param);
            if (Wheel::turn (w) == 0.0f || w.isInertial) return;    // (2026-12-26, control-18: not by the momentum of a swipe)
            static Wheel::Steps notch;
            const int notches = steps > 0 ? notch.turn (w) : 0;     // (a stepped knob flew through its places on a trackpad)
            if (steps > 0 && notches == 0) return;
            MaxWheel::step (plugin, p, "Max G-Bus");
            const float d = steps > 0 ? (float) notches / (float) (steps - 1) : Wheel::turn (w) * (e.mods.isShiftDown() ? 0.01f : 0.05f);
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + d), sendNotification);
            repaint();
        }
    }

private:
    MaxGBusPlugin& plugin;
    Image back;
    Point<float> mousePos { -100, -100 }, powerC, pivot;
    MaxUndo::Watch undoWatch; bool changedShown = false; int64 knobsShown = 0; Rectangle<float> aR, bR;
    Rectangle<float> prevR, nextR, presetR, undoR, redoR, faceR, inR, fadeR;
    float pivotLen = 100;
    MaxHW::Needle needle;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; int steps = 0; } drag;

    // the meter's arc: 0 dB at the left, 20 dB at the right (deg from the pivot below the face)
    static float meterAngle (float grDb) { return degreesToRadians (-140.0f + 100.0f * jlimit (0.0f, 1.0f, grDb / 20.0f)); }

    int knobIndex (Point<float> pos) const
    {
        for (int i = 0; i < 6; ++i) if (pos.getDistanceFrom (at (knobs()[(size_t) i].x, knobs()[(size_t) i].y)) < knobR() * 1.25f) return i;
        return -1;
    }

    void timerCallback() override
    {
        needle.step (plugin.isEnabled() ? plugin.grShown.load() : 0.0f, 1.0f / 30.0f);
        repaint (faceR.toNearestInt().expanded (2));
        const bool changed = MaxPresets::changed (plugin), undo = undoWatch.moved (plugin); const auto knobs = MaxState::shown (plugin);
        if (undo || changed != changedShown || knobs != knobsShown) { changedShown = changed; knobsShown = knobs; repaint(); }      // (dsp-16: automation)
    }

    // a square push button in a well: lit warm (IN) or a dim grey cap
    void button (Graphics& g, Rectangle<float> r, const String& text, bool lit)
    {
        using namespace MaxHW;
        const auto cap = r.reduced (r.getWidth() * 0.15f);
        if (lit)
        {
            for (int k = 5; k >= 1; --k) { g.setColour (Colour (0xffffd9a0).withAlpha (0.05f)); g.fillRoundedRectangle (cap.expanded (2.0f * k), 3.0f + k); }
            ColourGradient lamp (Colour (0xfffff6e4), cap.getCentreX(), cap.getCentreY(), Colour (0xffe9cfa0), cap.getX(), cap.getY(), true);
            g.setGradientFill (lamp);
        }
        else g.setGradientFill (ColourGradient (Colour (0xffb7bac2), cap.getX(), cap.getY(), Colour (0xff8d9098), cap.getRight(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 2.5f);
        g.setColour (Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (cap, 2.5f, 1.0f);
        g.setFont (font (10.0f, true, 0.06f));
        g.setColour (lit ? Colour (0xff5a3a24) : Colour (0xff4a4d55));
        g.drawFittedText (text, cap.toNearestInt(), Justification::centred, 2);
    }

    Image buildBack()
    {
        using namespace MaxHW;
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        // the bar
        g.setColour (Colour (0xff141518)); g.fillRect (0, 0, W, barH);
        g.setColour (Colour (0xff2a2b31)); g.drawHorizontalLine (barH - 1, 0, (float) W);
        // the panel: grained grey, lit from the upper left, a dark rim
        const Rectangle<float> panel (0, (float) barH, (float) W, (float) (H - barH));
        g.setGradientFill (ColourGradient (Colour (0xff5a5b5f), panel.getX(), panel.getY(), Colour (0xff3c3d41), panel.getRight(), panel.getBottom(), false));
        g.fillRect (panel);
        grain (g, panel, 0.10f, 5);
        g.setColour (Colours::black.withAlpha (0.6f)); g.drawRect (panel, 2.0f);
        // the frame line, open at the bottom for the series name
        {
            Path fr;
            const auto tl = at (75, 35), br = at (527, 829), gapL = at (210, 829), gapR = at (392, 829);
            fr.startNewSubPath (gapL); fr.lineTo (tl.x + 8, br.y); fr.quadraticTo (tl.x, br.y, tl.x, br.y - 8); fr.lineTo (tl.x, tl.y);
            fr.startNewSubPath (br.x, tl.y); fr.lineTo (br.x, br.y - 8); fr.quadraticTo (br.x, br.y, br.x - 8, br.y); fr.lineTo (gapR);
            g.setColour (Colours::black.withAlpha (0.35f)); g.strokePath (fr, PathStrokeType (1.6f), AffineTransform::translation (0.6f, 0.8f));
            g.setColour (Colour (0xffd7d8dc)); g.strokePath (fr, PathStrokeType (1.3f));
        }
        // the meter housing (raised), the face (recessed black) and its scale
        {
            const auto hous = Rectangle<float> (at (143, 39), at (461, 295));
            softShadow (g, hous.translated (3, 5), 0.6f, 8);
            g.setGradientFill (ColourGradient (Colour (0xff2a2b2e), hous.getX(), hous.getY(), Colour (0xff111214), hous.getRight(), hous.getBottom(), false));
            g.fillRoundedRectangle (hous, 4.0f);
            g.setColour (Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (hous.reduced (0.5f), 4.0f, 1.0f);
            const auto face = Rectangle<float> (at (167, 60), at (437, 202));
            g.setColour (Colour (0xff0b0b0c)); g.fillRoundedRectangle (face.expanded (4), 2.0f);
            g.setGradientFill (ColourGradient (Colour (0xff1c1c1e), face.getX(), face.getY(), Colour (0xff090909), face.getX(), face.getBottom(), false));
            g.fillRect (face);
            const auto pv = at (302, 275);
            const float R = 150.0f * S;
            for (int d = 0; d <= 20; d += 4)
            {
                const float a = meterAngle ((float) d);
                const Point<float> p0 (pv.x + R * 0.86f * std::cos (a), pv.y + R * 0.86f * std::sin (a)), p1 (pv.x + R * 0.96f * std::cos (a), pv.y + R * 0.96f * std::sin (a));
                g.setColour (Colour (0xffe9e6dc)); g.drawLine (Line<float> (p0, p1), 1.4f);
                labelAt (g, String (d), Point<float> (pv.x + R * 1.08f * std::cos (a), pv.y + R * 1.08f * std::sin (a)), Colour (0xffe9e6dc), 10.5f, 0.02f, false);
            }
            label (g, "dB", Rectangle<float> (face.getCentreX() - 30, face.getY() + face.getHeight() * 0.52f, 60, 12), Colour (0xffe9e6dc), 10.0f, 0.05f);
            label (g, "COMPRESSION", Rectangle<float> (face.getCentreX() - 60, face.getY() + face.getHeight() * 0.70f, 120, 12), Colour (0xffd0cdc4), 8.0f, 0.12f, Justification::centred, false);
            // the zero screw under the glass
            screw (g, at (297, 257), 12.0f * S);
        }
        // the name
        g.setFont (Font (FontOptions ("Times New Roman", 25.0f, Font::bold)));
        g.setColour (Colours::black.withAlpha (0.4f)); g.drawText ("Max Studio", Rectangle<float> (0, 0, (float) W, 26).withCentre (at (298, 326).translated (0, 1)), Justification::centred, false);
        g.setColour (Colour (0xfff4f4f2)); g.drawText ("Max Studio", Rectangle<float> (0, 0, (float) W, 26).withCentre (at (298, 326)), Justification::centred, false);

        // knob scales and labels
        const Colour ink (0xffeceef0);
        auto scaleAt = [&] (int i, const StringArray& texts, bool atValue = false)
        {
            const auto& k = knobs()[(size_t) i];
            const auto c = at (k.x, k.y);
            const int n = texts.size();
            for (int j = 0; j < n; ++j)
            {
                // (2026-12-26, plugins-35) RATE is not even: each number sits where the knob points at it
                const float a = degreesToRadians (k.a0 + (k.a1 - k.a0) * (atValue ? paramOf (k.param)->valueRange.convertTo0to1 (texts[j].getFloatValue()) : n > 1 ? (float) j / (float) (n - 1) : 0.0f));
                const float rd = knobR() * 1.32f, rt = knobR() * 1.75f;
                g.setColour (ink.withAlpha (0.9f)); g.fillEllipse (Rectangle<float> (3.0f, 3.0f).withCentre ({ c.x + rd * std::cos (a), c.y + rd * std::sin (a) }));
                if (texts[j].isNotEmpty()) labelAt (g, texts[j], { c.x + rt * std::cos (a), c.y + rt * std::sin (a) }, ink, 8.5f, 0.0f, false);
            }
            label (g, k.label, Rectangle<float> (140, 14).withCentre (c.translated (0, knobR() * 2.15f)), ink, 9.5f, 0.06f);
        };
        scaleAt (0, { "-15", "", "", "0", "", "", "+15" });
        scaleAt (1, { "0", "", "", "7.5", "", "", "+15" });
        scaleAt (2, { ".1", ".3", "1", "3", "10", "30" });
        scaleAt (3, { ".1", ".3", ".6", "1.2", "Auto" });
        scaleAt (4, { "2", "4", "10" });
        scaleAt (5, { "1", "3", "5", "10", "20", "40", "60" }, true);
        // the series name and the CLASSIC plate
        label (g, "G-BUS SERIES", Rectangle<float> (220, 16).withCentre (at (301, 820)), ink, 11.5f, 0.04f);
        label (g, "STEREO COMPRESSOR", Rectangle<float> (220, 16).withCentre (at (301, 843)), ink, 11.5f, 0.04f);
        {
            const auto plate = Rectangle<float> (90.0f * S * 1.0f, 26.0f * S).withCentre (at (297, 874));
            g.setColour (ink); g.drawRect (plate.expanded (6, 4), 1.2f);
            label (g, "CLASSIC", plate.expanded (6, 4), ink, 9.0f, 0.18f);
        }
        // the wire from the rate knob to AUTO FADE
        g.setColour (ink.withAlpha (0.8f)); g.drawLine (Line<float> (at (295, 1018 - 83), at (392, 1018 - 83)), 1.2f);
        // the wells of the two buttons
        for (auto c : { at (422, 729), at (422, 937) })
        {
            const auto well = Rectangle<float> (125.0f * S, 125.0f * S).withCentre (c);
            softShadow (g, well.translated (2, 4), 0.55f, 6);
            g.setGradientFill (ColourGradient (Colour (0xff1d1e21), well.getX(), well.getY(), Colour (0xff2c2d31), well.getRight(), well.getBottom(), false));
            g.fillRoundedRectangle (well, 3.0f);
            g.setColour (Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (well, 3.0f, 1.0f);
        }
        return img;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGBusPlugin::createEditor() { return std::make_unique<MaxGBusEditor> (*this); }
