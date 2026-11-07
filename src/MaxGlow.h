#pragma once
// Max Glow (built-in plug-in): lifts the quiet detail already in the sound. Its knobs are the reference's (Gem Dopamine,
// measured in the Plugin Lab, every knob across its range on a fresh instance) carried over 1 to 1:
//   Model 1 / 2, Vocal, Compression, Level (-15 .. +15 dB on the effect), Dry, Wet (both square law)
//   output = Dry^2 x input + Wet^2 x Level x effect   (measured: exact to -146 .. -152 dB)
// The effect is mspitch::Enhancer with the profile fitted by null tests (Enhancer::referenceProfile, numbers there).
// Window: the module look the user chose (design/style_module.png), rose accent.
#include "Common.h"
#include "MaxLook.h"
#include "MaxModule.h"
#include "mspitch/dsp/Enhancer.h"

class MaxGlowPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Glow"; }
    static const char* xmlTypeName;

    MaxGlowPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, float def, std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, { 0.0f, 1.0f }, toS, num);
            p->attachToCurrentValue (v);
        };
        auto pct = [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; };
        add (compression, compressionV, "compression", "Compression", 0.4f, pct);
        add (level, levelV, "level", "Level", 0.5f, [] (float v) { const float d = 30.0f * (v - 0.5f); return (d >= 0 ? "+" : "") + String (d, 1) + " dB"; });
        add (dry, dryV, "dry", "Dry", 1.0f, pct);
        add (wet, wetV, "wet", "Wet", 0.5f, pct);
        modelV.referTo (state, "model", um, 0);
        vocalV.referTo (state, "vocal", um, false);
        matchV.referTo (state, "loudnessMatch", um, false);
    }
    ~MaxGlowPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Glow"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        effect.prepare (sr);
        lastKey = {};
        wetBuf.setSize (2, jmax (512, info.blockSizeSamples), false, false, true);
        inPow = outPow = 0;
    }
    void deinitialise() override {}
    void reset() override { effect.reset(); inPow = outPow = 0; }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;
        processRange (*rc.destBuffer, rc.bufferStartSample, rc.bufferNumSamples);
    }
    // (also used by the window preview hook: the same path without a host)
    void preview (AudioBuffer<float>& b, double rate)
    {
        if (std::abs (rate - sr) > 0.5 || wetBuf.getNumSamples() == 0) { sr = rate; effect.prepare (sr); lastKey = {}; wetBuf.setSize (2, 512); inPow = outPow = 0; }
        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i));
    }
    void processRange (AudioBuffer<float>& buf, int start, int n)
    {
        struct { int bufferStartSample; } rc { start };
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0 || n <= 0) return;
        // the effect's inner settings follow Model / Vocal / Compression (recomputed when one moves)
        const Key k { modelV.get(), vocalV.get(), compression->getCurrentValue() };
        if (! (k == lastKey)) { effect.set (mspitch::Enhancer::referenceProfile (k.model, k.vocal, k.comp)); lastKey = k; }
        if (wetBuf.getNumSamples() < n) wetBuf.setSize (2, n, false, false, true);
        for (int c = 0; c < nch; ++c) wetBuf.copyFrom (c, 0, buf, c, rc.bufferStartSample, n);
        float* ch[2] = { wetBuf.getWritePointer (0), nch > 1 ? wetBuf.getWritePointer (1) : nullptr };
        effect.process (ch, nch, n);
        const float d = dry->getCurrentValue(), w = wet->getCurrentValue();
        const float dg = d * d, wg = w * w * Decibels::decibelsToGain (30.0f * (level->getCurrentValue() - 0.5f));
        const bool match = matchV.get();
        const double agK = std::exp (-1.0 / (3.0 * sr));
        float pkIn = 0, pkOut = 0, g = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            double pi = 0, po = 0;
            float outS[2] {}, in0 = 0;
            for (int c = 0; c < nch; ++c)
            {
                const float x = buf.getSample (c, rc.bufferStartSample + i);
                if (c == 0) in0 = x;
                const float y = dg * x + wg * wetBuf.getSample (c, i);
                outS[c] = y; pi += (double) x * x; po += (double) y * y;
                pkIn = jmax (pkIn, std::abs (x));
            }
            inPow = pi + agK * (inPow - pi); outPow = po + agK * (outPow - po);
            g = match && outPow > 1e-12 && inPow > 1e-12 ? (float) jlimit (0.25, 4.0, std::sqrt (inPow / outPow)) : 1.0f;
            for (int c = 0; c < nch; ++c)
            {
                const float y = outS[c] * g;
                buf.setSample (c, rc.bufferStartSample + i, y);
                pkOut = jmax (pkOut, std::abs (y));
            }
            pushScope (in0, wg * wetBuf.getSample (0, i) * g);
        }
        matchDb = (float) Decibels::gainToDecibels (g);
        inMeter = jmax (pkIn, inMeter.load() * 0.9f); outMeter = jmax (pkOut, outMeter.load() * 0.9f);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, compressionV, levelV, dryV, wetV);
        te::copyPropertiesToCachedValues (v, modelV, vocalV, matchV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    struct Preset { const char* name; int model; bool vocal; float comp, level, dry, wet; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Default",        0, false, 0.40f, 0.50f, 1.0f, 0.5f },
            { "Gentle Air",     0, false, 0.20f, 0.45f, 1.0f, 0.5f },
            { "Vocal Shine",    0, true,  0.40f, 0.50f, 1.0f, 0.6f },
            { "Dense Vocal",    0, false, 0.75f, 0.50f, 1.0f, 0.6f },
            { "Model 2 Glue",   1, false, 0.40f, 0.50f, 1.0f, 0.5f },
            { "Parallel Only",  0, false, 0.40f, 0.50f, 0.0f, 1.0f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        edit.getUndoManager().beginNewTransaction (String ("Max Glow Preset: ") + p.name);
        modelV = p.model; vocalV = p.vocal;
        compression->setParameter (p.comp, sendNotification); level->setParameter (p.level, sendNotification);
        dry->setParameter (p.dry, sendNotification); wet->setParameter (p.wet, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr compression, level, dry, wet;
    CachedValue<float> compressionV, levelV, dryV, wetV;
    CachedValue<int> modelV;
    CachedValue<bool> vocalV, matchV;
    mspitch::Enhancer& getEffect() { return effect; }
    std::atomic<float> inMeter { 0 }, outMeter { 0 }, matchDb { 0 };
    double getSampleRate() const { return sr; }

    // the scope for the window: the input and the effect path (as it is mixed in), 8192 samples each
    static constexpr int scopeSize = 8192;
    std::array<float, scopeSize> scopeIn {}, scopeFx {};
    std::atomic<int> scopePos { 0 };

private:
    struct Key { int model = -1; bool vocal = false; float comp = -1; bool operator== (const Key& o) const { return model == o.model && vocal == o.vocal && comp == o.comp; } };
    mspitch::Enhancer effect;
    AudioBuffer<float> wetBuf;
    Key lastKey;
    double sr = 44100.0, inPow = 0, outPow = 0;
    void pushScope (float in, float fx)
    {
        const int p = scopePos.load (std::memory_order_relaxed);
        scopeIn[(size_t) p] = in; scopeFx[(size_t) p] = fx;
        scopePos.store ((p + 1) % scopeSize, std::memory_order_release);
    }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxGlowPlugin)
};

inline const char* MaxGlowPlugin::xmlTypeName = "MaxGlow";

//==============================================================================
// The window: the module look (MaxModule, design/style_module.png) - Model 361 | 180, Voice mode, a glass display of
// the lift right now, Level, Dry, Compression (big), Wet, Loudness match. Rose accent (saturated, no yellow).
class MaxGlowEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGlowEditor (MaxGlowPlugin& p) : plugin (p)
    {
        lift.fill (0.0f);
        setSize (660, 340);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    static Colour accent() { return Colour (0xffff1f6b); }

    void resized() override
    {
        prevB = { 16, 15, 26, 26 }; presetB = { 48, 15, 124, 26 }; nextB = { 178, 15, 26, 26 };
        powerB = { 618, 15, 26, 26 }; redoB = { 586, 15, 26, 26 }; undoB = { 554, 15, 26, 26 }; abB = { 494, 15, 54, 26 };
        titleR = { 210, 15, 280, 26 };
        display = { 236, 56, 188, 86 };
        modelB = { 30, 70, 122, 34 }; voiceB = { 508, 70, 122, 34 };
        compK = Rectangle<float> (88, 88).withCentre ({ 330, 216 });
        levelK = Rectangle<float> (52, 52).withCentre ({ 104, 222 });
        dryK = Rectangle<float> (52, 52).withCentre ({ 192, 222 });
        wetK = Rectangle<float> (52, 52).withCentre ({ 470, 222 });
        matchB = { 528, 204, 104, 34 };
    }

    void paint (Graphics& g) override
    {
        using namespace MaxModule;
        background (g, getLocalBounds().toFloat(), accent());
        // top bar
        auto keyIcon = [&] (Rectangle<float> r, MaxLook::Icon ic, int id, bool lit = false)
        {
            key (g, r, hov (id), lit, accent());
            MaxLook::drawIcon (g, ic, r.getCentre(), lit ? accent() : text2().interpolatedWith (text(), hov (id)), 0.85f);
        };
        keyIcon (prevB, MaxLook::Icon::prev, 1); keyIcon (nextB, MaxLook::Icon::next, 2);
        key (g, presetB, hov (3));
        g.setColour (text()); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetB.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (text3()); g.drawText (u8 ("\xe2\x96\xbe"), presetB.reduced (9, 0), Justification::centredRight, false);
        {
            auto f = MaxLook::caps (13.0f, 0.34f);
            const String a ("MAX "), b ("GLOW");
            const float wa = GlyphArrangement::getStringWidth (f, a), wb = GlyphArrangement::getStringWidth (f, b);
            const float x = titleR.getCentreX() - (wa + wb) * 0.5f;
            g.setFont (f);
            g.setColour (text()); g.drawText (a, Rectangle<float> (x, titleR.getY(), wa + 4, titleR.getHeight()), Justification::centredLeft, false);
            g.setColour (accent()); g.drawText (b, Rectangle<float> (x + wa, titleR.getY(), wb + 8, titleR.getHeight()), Justification::centredLeft, false);
        }
        key (g, abB, hov (5));
        {
            const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
            g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            auto ar = abB.reduced (8, 0);
            g.setColour (slotB ? text3() : text()); g.drawText ("A", ar.removeFromLeft (ar.getWidth() * 0.42f), Justification::centredRight, false);
            g.setColour (Colour (0xff555555)); g.drawText ("|", ar.removeFromLeft (ar.getWidth() * 0.27f), Justification::centred, false);
            g.setColour (slotB ? text() : text3()); g.drawText ("B", ar, Justification::centredLeft, false);
        }
        keyIcon (undoB, MaxLook::Icon::undo, 6); keyIcon (redoB, MaxLook::Icon::redo, 7);
        keyIcon (powerB, MaxLook::Icon::power, 8, plugin.isEnabled());

        // the glass display: the lift right now and its last 4 seconds
        glass (g, display, accent());
        caps (g, "Lift now", display.withTrimmedLeft (16).withTrimmedTop (12).withHeight (14), accent().withSaturation (0.35f).brighter (0.6f), 9.0f, Justification::centredLeft);
        {
            const float v = liftS.v;
            g.setColour (Colour (0xffffd6e3)); g.setFont (FontOptions (UI::fs (28.0f), Font::bold));
            const String num = (v >= 0.05f ? "+" : "") + String (v, 1);
            g.drawText (num, Rectangle<float> (display.getX() + 16, display.getY() + 28, 120, 34), Justification::centredLeft, false);
            const float w = GlyphArrangement::getStringWidth (Font (FontOptions (UI::fs (28.0f), Font::bold)), num);
            g.setColour (accent().withSaturation (0.35f).brighter (0.5f)); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText ("dB", Rectangle<float> (display.getX() + 22 + w, display.getY() + 38, 30, 20), Justification::centredLeft, false);
            Path p;
            const int n = (int) lift.size();
            const auto cr = Rectangle<float> (display.getX() + 16, display.getY() + 60, display.getWidth() - 32, 18);
            for (int i = 0; i < n; ++i)
            {
                const float val = lift[(size_t) ((liftPos + i) % n)];
                const float x = cr.getX() + cr.getWidth() * (float) i / (float) (n - 1), y = cr.getBottom() - cr.getHeight() * jlimit (0.0f, 1.0f, val / 15.0f);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (accent().withAlpha (0.35f)); g.strokePath (p, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (accent().brighter (0.5f)); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        // Model and Voice mode
        segment (g, modelB, { "361", "180" }, plugin.modelV.get(), modelS.v, accent());
        caps (g, "Model", modelB.translated (0, 42).withHeight (14), text2());
        segment (g, voiceB, { "OFF", "VOCAL" }, plugin.vocalV.get() ? 1 : 0, vocalS.v, accent());
        caps (g, "Voice mode", voiceB.translated (0, 42).withHeight (14), text2());

        // knobs
        knob (g, levelK, levelS.v, accent(), "Level", plugin.level->getCurrentValueAsString(), false, hov (21));
        knob (g, dryK, dryS.v, accent(), "Dry", plugin.dry->getCurrentValueAsString(), false, hov (22));
        knob (g, compK, compS.v, accent(), "Compression", String (roundToInt (plugin.compression->getCurrentValue() * 100.0f)) + " %", true, hov (20));
        knob (g, wetK, wetS.v, accent(), "Wet", plugin.wet->getCurrentValueAsString(), false, hov (23));

        // Loudness match
        {
            const bool on = plugin.matchV.get();
            g.setColour (well()); g.fillRoundedRectangle (matchB, 9.0f);
            if (matchS.v > 0.01f) for (int k = 3; k >= 1; --k) { g.setColour (accent().withAlpha (0.08f * matchS.v)); g.drawRoundedRectangle (matchB.expanded ((float) k), 10.0f, 2.0f); }
            g.setColour (edge().interpolatedWith (accent(), matchS.v).brighter (0.2f * hov (30))); g.drawRoundedRectangle (matchB.reduced (0.5f), 9.0f, 1.0f);
            caps (g, on ? "Match " + dbTxt (plugin.matchDb.load()) : String ("Match off"), matchB, on ? Colours::white : text3(), 9.5f);
            caps (g, "Loudness", matchB.translated (0, 46).withHeight (14), text2());
        }
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        if (prevB.contains (pos) || nextB.contains (pos))
        {
            const int n = (int) MaxGlowPlugin::presets().size();
            int i = (int) plugin.state.getProperty ("presetIndex", -1);
            i = ((i < 0 ? 0 : i) + (prevB.contains (pos) ? n - 1 : 1)) % n;
            plugin.loadPreset (i); repaint(); return;
        }
        if (presetB.contains (pos))
        {
            PopupMenu m;
            const auto& ps = MaxGlowPlugin::presets();
            const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
            for (int i = 0; i < (int) ps.size(); ++i) m.addItem (ps[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (modelB.contains (pos)) { um.beginNewTransaction ("Max Glow Model"); plugin.modelV = pos.x < modelB.getCentreX() ? 0 : 1; repaint(); return; }
        if (voiceB.contains (pos)) { um.beginNewTransaction ("Max Glow Voice Mode"); plugin.vocalV = pos.x >= voiceB.getCentreX(); repaint(); return; }
        if (matchB.contains (pos)) { um.beginNewTransaction ("Max Glow Loudness Match"); plugin.matchV = ! plugin.matchV.get(); repaint(); return; }
        if (abB.contains (pos)) { switchAB(); repaint(); return; }
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            um.beginNewTransaction ("Max Glow " + p->getParameterName());
            drag.p = p; drag.startY = pos.y; drag.start = p->getCurrentNormalisedValue();
            p->parameterChangeGestureBegin();
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        const float dy = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f);
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + dy), sendNotification);
    }
    void mouseUp (const MouseEvent&) override { if (drag.p != nullptr) drag.p->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* p = paramAt (e.position))
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max Glow Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position))
        {
            const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + step), sendNotification);
        }
    }

private:
    MaxGlowPlugin& plugin;
    Rectangle<float> prevB, nextB, presetB, titleR, abB, undoB, redoB, powerB, display, modelB, voiceB, compK, levelK, dryK, wetK, matchB;
    Point<float> mousePos { -100, -100 };
    struct Drag { te::AutomatableParameter* p = nullptr; float startY = 0, start = 0; } drag;
    MaxLook::Smooth compS, levelS, dryS, wetS, liftS, matchS, vocalS, modelS;
    std::map<int, MaxLook::Smooth> hovers;
    std::array<float, 120> lift {};
    int liftPos = 0;

    float hov (int id) { return hovers[id].v; }
    static String dbTxt (float v) { return (v < -0.05f ? MaxModule::u8 ("\xe2\x88\x92") : String ("+")) + String (std::abs (v), 1) + " dB"; }
    te::AutomatableParameter* paramAt (Point<float> pos) const
    {
        auto near = [&] (Rectangle<float> r) { return pos.getDistanceFrom (r.getCentre()) < r.getWidth() * 0.5f + 12.0f; };
        if (near (compK)) return plugin.compression.get();
        if (near (levelK)) return plugin.level.get();
        if (near (dryK)) return plugin.dry.get();
        if (near (wetK)) return plugin.wet.get();
        return nullptr;
    }
    float liftNow() const
    {
        auto& e = const_cast<MaxGlowPlugin&> (plugin).getEffect();
        float m = 0; for (auto& v : e.liftNowDb) m = jmax (m, v.load());
        return m;
    }

    void timerCallback() override
    {
        compS.step (plugin.compression->getCurrentNormalisedValue(), 0.3f);
        levelS.step (plugin.level->getCurrentNormalisedValue(), 0.3f);
        dryS.step (plugin.dry->getCurrentNormalisedValue(), 0.3f);
        wetS.step (plugin.wet->getCurrentNormalisedValue(), 0.3f);
        const float l = liftNow();
        liftS.step (l, 0.25f);
        lift[(size_t) liftPos] = l; liftPos = (liftPos + 1) % (int) lift.size();
        matchS.step (plugin.matchV.get() ? 1.0f : 0.0f, 0.3f);
        vocalS.step (plugin.vocalV.get() ? 1.0f : 0.0f, 0.3f);
        modelS.step ((float) plugin.modelV.get(), 0.3f);
        const std::pair<int, Rectangle<float>> hv[] = { { 1, prevB }, { 2, nextB }, { 3, presetB }, { 5, abB }, { 6, undoB }, { 7, redoB }, { 8, powerB },
                                                        { 20, compK }, { 21, levelK }, { 22, dryK }, { 23, wetK }, { 30, matchB } };
        for (auto& [id, r] : hv)
        {
            const bool knobLike = id >= 20 && id <= 23;
            const bool in = knobLike ? mousePos.getDistanceFrom (r.getCentre()) < r.getWidth() * 0.5f + 12.0f : r.contains (mousePos);
            hovers[id].step (in ? 1.0f : 0.0f, 0.3f);
        }
        repaint();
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
            plugin.edit.getUndoManager().beginNewTransaction ("Max Glow A / B");
            for (auto& nv : obj->getProperties()) plugin.state.setProperty (nv.name, nv.value, plugin.getUndoManager());
            for (auto p : plugin.getAutomatableParameters()) p->updateFromAttachedValue();
        }
        plugin.state.setProperty ("abSlot", cur == 0 ? 1 : 0, nullptr);
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGlowPlugin::createEditor() { return std::make_unique<MaxGlowEditor> (*this); }
