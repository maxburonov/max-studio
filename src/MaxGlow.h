#pragma once
// Max Glow (built-in plug-in): lifts the quiet detail already in the sound. Its knobs are the reference's (Gem Dopamine,
// measured in the Plugin Lab, every knob across its range on a fresh instance) carried over 1 to 1:
//   Model 1 / 2, Vocal, Compression, Level (-15 .. +15 dB on the effect), Dry, Wet (both square law)
//   output = Dry^2 x input + Wet^2 x Level x effect   (measured: exact to -146 .. -152 dB)
// The effect is mspitch::Enhancer with the profile fitted by null tests (Enhancer::referenceProfile, numbers there).
// Window: the module look the user chose (design/style_module.png), rose accent.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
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
// The Max Glow window (design/glow_v6.png, variant 2, chosen 2026-11-07 23:44): black glass; the reference's order -
// Level, Dry, Compression (big), Wet in one row, each with a rose light ring showing its value; Model 361 | 180, Vocal
// and Match on the right; the lift right now as a thin light bar under the preset.
class MaxGlowEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGlowEditor (MaxGlowPlugin& p) : plugin (p)
    {
        setSize (640, 270);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    static Colour rose() { return Colour (0xffff2d74); }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        const auto r = getLocalBounds().toFloat();
        const Colour text (0xfff4e9ee), dim (0xff8d8590);
        // the glass
        g.fillAll (Colour (0xff050506));
        g.setGradientFill (ColourGradient (Colour (0xff16161a), 0, 0, Colour (0xff050506), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 14);
        g.setColour (Colours::white.withAlpha (0.025f)); g.fillRoundedRectangle (r.reduced (2).withHeight (120), 12);
        g.setColour (Colour (0xff2a2a30)); g.drawRoundedRectangle (r.reduced (0.5f), 14, 1);

        // name, preset, A | B, undo, redo, power
        g.setFont (font (13, false, 0.38f)); g.setColour (text);
        g.drawText ("MAX", Rectangle<float> (26, 26, 50, 20), Justification::centredLeft, false);
        g.setFont (font (13, true, 0.38f)); g.setColour (rose());
        g.drawText ("GLOW", Rectangle<float> (72, 26, 80, 20), Justification::centredLeft, false);
        g.setFont (FontOptions (11.0f)); g.setColour (presetR.contains (mousePos) ? text : Colour (0xffd8cfd3));
        g.drawText (u8 ("\xe2\x80\xb9   ") + plugin.state.getProperty ("presetName", "Default").toString() + u8 ("   \xe2\x80\xba"), presetR, Justification::centred, true);
        const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
        g.setFont (font (8, true, 0.1f));
        g.setColour (slotB ? dim : text); g.drawText ("A", aR, Justification::centred, false);
        g.setColour (slotB ? text : dim); g.drawText ("B", bR, Justification::centred, false);
        g.setFont (font (7, true, 0.2f));
        g.setColour (undoR.contains (mousePos) ? text : dim); g.drawText ("UNDO", undoR, Justification::centred, false);
        g.setColour (redoR.contains (mousePos) ? text : dim); g.drawText ("REDO", redoR, Justification::centred, false);
        lamp (g, powerC, Colour (0xffff1a2e), plugin.isEnabled(), 4.0f);

        // the lift right now: a thin bar (0 .. 6 dB) and its value
        {
            const auto bar = Rectangle<float> (250, 56, 140, 3);
            g.setColour (Colour (0xff1d1d22)); g.fillRoundedRectangle (bar, 1.5f);
            const float f = jlimit (0.0f, 1.0f, liftS.v / 6.0f);
            if (f > 0.005f)
            {
                g.setColour (rose().withAlpha (0.25f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f).expanded (0, 2), 3);
                g.setColour (rose()); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f), 1.5f);
            }
            g.setFont (font (6.5f, true, 0.24f)); g.setColour (dim);
            g.drawText ("LIFT  +" + String (liftS.v, 1) + " dB", Rectangle<float> (220, 64, 200, 12), Justification::centred, false);
        }

        // the four knobs with their light rings
        auto ring = [&] (Point<float> c, float rad, float v, float w)
        {
            const float a0 = -0.75f * MathConstants<float>::pi, a1 = 0.75f * MathConstants<float>::pi;
            Path bg; bg.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true);
            g.setColour (Colour (0xff1d1d22)); g.strokePath (bg, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
            if (v < 0.005f) return;
            Path on; on.addCentredArc (c.x, c.y, rad, rad, 0, a0, a0 + (a1 - a0) * jlimit (0.0f, 1.0f, v), true);
            g.setColour (rose().withAlpha (0.16f)); g.strokePath (on, PathStrokeType (w * 3.2f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (rose().withAlpha (0.28f)); g.strokePath (on, PathStrokeType (w * 1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (rose()); g.strokePath (on, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
        };
        struct K { Point<float> c; te::AutomatableParameter* p; const char* name; MaxLook::Smooth* s; };
        const K small[] = { { levelC, plugin.level.get(), "LEVEL", &levelS }, { dryC, plugin.dry.get(), "DRY", &dryS }, { wetC, plugin.wet.get(), "WET", &wetS } };
        for (auto& k : small)
        {
            ring (k.c, 34, k.s->v, 3);
            knobAt (g, KnobKind::aluminium, k.c, 24, knobAngle (k.s->v));
            g.setFont (font (7.5f, true, 0.3f)); g.setColour (dim);
            g.drawText (k.name, Rectangle<float> (120, 12).withCentre (k.c.translated (0, 52)), Justification::centred, false);
            g.setFont (FontOptions (10.5f, Font::bold)); g.setColour (text);
            g.drawText (valueText (k.p), Rectangle<float> (120, 14).withCentre (k.c.translated (0, 68)), Justification::centred, false);
        }
        ring (compC, 64, compS.v, 4);
        knobAt (g, KnobKind::bakelite, compC, 48, knobAngle (compS.v));
        g.setFont (font (8.5f, true, 0.34f)); g.setColour (dim);
        g.drawText ("COMPRESSION", Rectangle<float> (200, 12).withCentre (compC.translated (0, 86)), Justification::centred, false);
        g.setFont (FontOptions (11.5f, Font::bold)); g.setColour (text);
        g.drawText (valueText (plugin.compression.get()), Rectangle<float> (120, 14).withCentre (compC.translated (0, 102)), Justification::centred, false);

        // the pills: Model 361 | 180, Vocal, Match
        auto pill = [&] (Rectangle<float> b, const String& t, bool on, Colour col = rose())
        {
            const float hv = b.contains (mousePos) ? 1.0f : 0.0f;
            if (on) { g.setColour (col.withAlpha (0.25f)); g.fillRoundedRectangle (b.expanded (3), b.getHeight() * 0.5f + 3); }
            g.setColour (on ? col : Colour (0xff16161a).brighter (0.15f * hv)); g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
            g.setColour (on ? col.brighter (0.35f) : Colour (0xff2a2a30)); g.drawRoundedRectangle (b.reduced (0.5f), b.getHeight() * 0.5f, 1);
            g.setFont (font (7.5f, true, 0.14f)); g.setColour (on ? Colours::white : dim);
            g.drawText (t, b, Justification::centred, false);
        };
        pill (m361R, "361", plugin.modelV.get() == 0);
        pill (m180R, "180", plugin.modelV.get() != 0, Colour (0xff2f8bff));     // the two models, two colours (as on the reference)
        pill (vocalR, "VOCAL", plugin.vocalV.get());
        pill (matchR, "MATCH", plugin.matchV.get());
        g.setFont (font (6.5f, true, 0.3f)); g.setColour (dim);
        g.drawText ("MODEL", Rectangle<float> (100, 10).withCentre ({ m361R.getRight() + 3, m361R.getBottom() + 14 }), Justification::centred, false);
        g.drawText ("VOICE", Rectangle<float> (100, 10).withCentre ({ vocalR.getCentreX(), vocalR.getBottom() + 14 }), Justification::centred, false);
        if (plugin.matchV.get())
            g.drawText ("MATCH " + String (plugin.matchDb.load(), 1) + " dB", Rectangle<float> (120, 10).withCentre ({ matchR.getCentreX(), matchR.getBottom() + 14 }), Justification::centred, false);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        const int n = (int) MaxGlowPlugin::presets().size();
        if (presetR.contains (pos))
        {
            const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
            const float third = presetR.getWidth() / 3.0f;
            if (pos.x < presetR.getX() + third * 0.6f)       plugin.loadPreset (((cur < 0 ? 0 : cur) + n - 1) % n);
            else if (pos.x > presetR.getRight() - third * 0.6f) plugin.loadPreset (((cur < 0 ? -1 : cur) + 1) % n);
            else
            {
                PopupMenu m;
                for (int i = 0; i < n; ++i) m.addItem (MaxGlowPlugin::presets()[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            }
            repaint(); return;
        }
        if (aR.expanded (4).contains (pos) || bR.expanded (4).contains (pos))
        {
            if (bR.expanded (4).contains (pos) != ((int) plugin.state.getProperty ("abSlot", 0) == 1)) switchAB();
            repaint(); return;
        }
        if (undoR.contains (pos)) { um.undo(); repaint(); return; }
        if (redoR.contains (pos)) { um.redo(); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 12) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (m361R.contains (pos)) { um.beginNewTransaction ("Max Glow Model"); plugin.modelV = 0; repaint(); return; }
        if (m180R.contains (pos)) { um.beginNewTransaction ("Max Glow Model"); plugin.modelV = 1; repaint(); return; }
        if (vocalR.contains (pos)) { um.beginNewTransaction ("Max Glow Vocal"); plugin.vocalV = ! plugin.vocalV.get(); repaint(); return; }
        if (matchR.contains (pos)) { um.beginNewTransaction ("Max Glow Loudness Match"); plugin.matchV = ! plugin.matchV.get(); repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            um.beginNewTransaction ("Max Glow");
            drag.p = p; drag.startY = pos.y; drag.start = p->getCurrentNormalisedValue();
            p->parameterChangeGestureBegin();
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f)), sendNotification);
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
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f)), sendNotification);
    }

private:
    MaxGlowPlugin& plugin;
    Point<float> mousePos { -100, -100 };
    MaxLook::Smooth compS, levelS, dryS, wetS, liftS;
    const Point<float> levelC { 80, 150 }, dryC { 190, 150 }, compC { 320, 150 }, wetC { 450, 150 }, powerC { 604, 33 };
    const Rectangle<float> presetR { 230, 26, 180, 20 }, aR { 494, 28, 10, 12 }, bR { 506, 28, 10, 12 }, undoR { 520, 28, 30, 12 }, redoR { 552, 28, 30, 12 },
                           m361R { 522, 104, 52, 22 }, m180R { 578, 104, 52, 22 }, vocalR { 550, 160, 52, 22 }, matchR { 550, 214, 52, 22 };
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; } drag;

    te::AutomatableParameter* paramAt (Point<float> p)
    {
        if (p.getDistanceFrom (compC) < 66) return plugin.compression.get();
        if (p.getDistanceFrom (levelC) < 36) return plugin.level.get();
        if (p.getDistanceFrom (dryC) < 36)   return plugin.dry.get();
        if (p.getDistanceFrom (wetC) < 36)   return plugin.wet.get();
        return nullptr;
    }
    static String valueText (te::AutomatableParameter* p)
    {
        auto s = p->getCurrentValueAsString();
        if (s == "+0.0 dB" || s == "-0.0 dB") s = "0 dB";
        return s;
    }
    float liftNow() const
    {
        auto& e = const_cast<MaxGlowPlugin&> (plugin).getEffect();
        float m = 0; for (auto& v : e.liftNowDb) m = jmax (m, v.load());
        return plugin.isEnabled() ? m : 0.0f;
    }
    void switchAB()
    {
        const int cur = (int) plugin.state.getProperty ("abSlot", 0);
        auto snapshot = [this]
        {
            DynamicObject::Ptr o = new DynamicObject();
            for (int i = 0; i < plugin.state.getNumProperties(); ++i)
            {
                auto id = plugin.state.getPropertyName (i).toString();
                if (id.startsWith ("ab") || id == "presetName" || id == "presetIndex") continue;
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
    void timerCallback() override
    {
        compS.step (plugin.compression->getCurrentNormalisedValue(), 0.35f);
        levelS.step (plugin.level->getCurrentNormalisedValue(), 0.35f);
        dryS.step (plugin.dry->getCurrentNormalisedValue(), 0.35f);
        wetS.step (plugin.wet->getCurrentNormalisedValue(), 0.35f);
        liftS.step (liftNow(), 0.25f);
        repaint();
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGlowPlugin::createEditor() { return std::make_unique<MaxGlowEditor> (*this); }
