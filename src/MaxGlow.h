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
// The Max Glow window (design/glow_v8.png, 2026-11-08): a rack unit; the panel is silver in model 361 and black in
// model 180 (two models, two colours, as on the reference). Two lit square keys for the model, Dry, Wet, Comp, Level
// (Comp only in 361, as on the reference), a name plate and the lift on red LEDs. Vocal and loudness match are in the
// right-click menu (and on the name plate) - not on the panel.
class MaxGlowEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGlowEditor (MaxGlowPlugin& p) : plugin (p)
    {
        setSize (820, 220);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        const bool m180 = plugin.modelV.get() != 0;
        auto& face = m180 ? darkFace : silverFace;
        if (face.isNull()) face = buildFace (m180);
        g.drawImage (face, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        const Colour ink = m180 ? Colour (0xffd8dadd) : Colour (0xff25282c), dim = m180 ? Colour (0xff7d828a) : Colour (0xff5c6168);

        // the top bar
        const Colour barText (0xffe8e8ec), barDim (0xff9a9aa2);
        lamp (g, powerC, Colour (0xffff1a2e), plugin.isEnabled(), 3.6f);
        g.setFont (FontOptions (12.0f)); g.setColour (prevR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
        g.setColour (nextR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
        g.setColour (Colour (0xff1b1b1e).brighter (presetR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 3);
        g.setFont (FontOptions (11.0f)); g.setColour (barText);
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetR.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
        const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
        for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", ! slotB }, { bR, "B", slotB } })
        {
            g.setColour (on ? Colour (0xff2a2a2e) : Colour (0xff1b1b1e)); g.fillRoundedRectangle (r, 3);
            g.setFont (FontOptions (11.0f, Font::bold)); g.setColour (on ? Colours::white : barDim);
            g.drawText (t, r, Justification::centred, false);
        }
        g.setFont (FontOptions (12.0f)); g.setColour (undoR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
        g.setColour (redoR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);

        // the model keys: matte translucent caps, lit from inside
        cap (g, key361, ! m180, Colour (0xffe8205f));
        cap (g, key180, m180, Colour (0xff2a7ff0));
        labelAt (g, "361", { key361.getRight() + 22, key361.getCentreY() }, ink, 9, 0.1f);
        labelAt (g, "180", { key180.getRight() + 22, key180.getCentreY() }, ink, 9, 0.1f);

        // the knobs
        for (auto& k : knobs())
        {
            scale (g, k.c, 28, 11, { "0", "", "", "", "", "5", "", "", "", "", "10" }, ink);
            knobAt (g, KnobKind::aluminium, k.c, 28, knobAngle (k.p->getCurrentNormalisedValue()));
            labelAt (g, k.name, k.c.translated (0, 60), ink, 8.5f, 0.28f, false);
        }

        // the lift on LEDs behind smoked glass (0 .. 8 dB)
        const auto led = Rectangle<float> (624, 116, 124, 16);
        g.setColour (Colour (0xff050505)); g.fillRoundedRectangle (led, 2);
        g.setColour (Colour (0xff120406)); g.fillRect (led.reduced (2));
        const int lit = jlimit (0, 16, roundToInt (liftS.v / 8.0f * 16.0f));
        for (int i = 0; i < 16; ++i)
        {
            const auto r = Rectangle<float> (629 + i * 7.25f, led.getY() + 5, 5, 6);
            if (i < lit) { g.setColour (Colour (0xffff2a3a).withAlpha (0.25f)); g.fillRect (r.expanded (1.5f)); }
            g.setColour (i < lit ? Colour (0xffff2a3a) : Colour (0xff2a070b)); g.fillRect (r);
        }
        g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (led.reduced (2).withHeight (5));
        label (g, "LIFT", { 624, 138, 60, 10 }, dim, 6, 0.3f, Justification::centredLeft, false);
        label (g, "+" + String (liftS.v, 1) + " dB", { 688, 138, 60, 10 }, dim, 6, 0.1f, Justification::centredRight, false);
        String modes;
        if (plugin.vocalV.get()) modes << "VOCAL";
        if (plugin.matchV.get()) modes << (modes.isEmpty() ? "" : "  ") << "MATCH";
        if (modes.isNotEmpty()) label (g, modes, { 624, 152, 124, 10 }, dim, 6, 0.3f, Justification::centredLeft, false);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        const int n = (int) MaxGlowPlugin::presets().size();
        const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
        if (e.mods.isPopupMenu() || plateR.contains (pos)) { showMenu(); return; }
        if (prevR.contains (pos)) { plugin.loadPreset (((cur < 0 ? 0 : cur) + n - 1) % n); repaint(); return; }
        if (nextR.contains (pos)) { plugin.loadPreset (((cur < 0 ? -1 : cur) + 1) % n); repaint(); return; }
        if (presetR.contains (pos))
        {
            PopupMenu m;
            for (int i = 0; i < n; ++i) m.addItem (MaxGlowPlugin::presets()[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (aR.contains (pos) || bR.contains (pos))
        {
            if (bR.contains (pos) != ((int) plugin.state.getProperty ("abSlot", 0) == 1)) switchAB();
            repaint(); return;
        }
        if (undoR.contains (pos)) { um.undo(); repaint(); return; }
        if (redoR.contains (pos)) { um.redo(); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 12) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (key361.expanded (4).contains (pos)) { um.beginNewTransaction ("Max Glow Model"); plugin.modelV = 0; repaint(); return; }
        if (key180.expanded (4).contains (pos)) { um.beginNewTransaction ("Max Glow Model"); plugin.modelV = 1; repaint(); return; }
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
        repaint();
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
    Image silverFace, darkFace;
    Point<float> mousePos { -100, -100 };
    MaxLook::Smooth liftS;
    const Point<float> powerC { 20, 15 };
    const Rectangle<float> prevR { 40, 5, 16, 20 }, nextR { 56, 5, 16, 20 }, presetR { 74, 5, 220, 20 }, aR { 304, 5, 22, 20 }, bR { 330, 5, 22, 20 },
                           undoR { 364, 5, 20, 20 }, redoR { 386, 5, 20, 20 }, key361 { 84, 72, 40, 32 }, key180 { 84, 134, 40, 32 }, plateR { 624, 66, 124, 36 };
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; } drag;
    struct K { Point<float> c; te::AutomatableParameter* p; const char* name; };

    // Dry, Wet, Comp, Level in 361; Dry, Wet, Level in 180 (as on the reference)
    std::vector<K> knobs() const
    {
        const float y = 116;
        if (plugin.modelV.get() != 0)
            return { { { 260, y }, plugin.dry.get(), "DRY" }, { { 397, y }, plugin.wet.get(), "WET" }, { { 534, y }, plugin.level.get(), "LEVEL" } };
        return { { { 238, y }, plugin.dry.get(), "DRY" }, { { 344, y }, plugin.wet.get(), "WET" }, { { 450, y }, plugin.compression.get(), "COMP" }, { { 556, y }, plugin.level.get(), "LEVEL" } };
    }
    te::AutomatableParameter* paramAt (Point<float> p) const
    {
        for (auto& k : knobs()) if (p.getDistanceFrom (k.c) < 38) return k.p;
        return nullptr;
    }
    void showMenu()
    {
        PopupMenu m;
        m.addSectionHeader ("Max Glow");
        m.addItem ("Vocal mode", true, plugin.vocalV.get(), [this] { plugin.edit.getUndoManager().beginNewTransaction ("Max Glow Vocal"); plugin.vocalV = ! plugin.vocalV.get(); repaint(); });
        m.addItem ("Loudness match", true, plugin.matchV.get(), [this] { plugin.edit.getUndoManager().beginNewTransaction ("Max Glow Loudness Match"); plugin.matchV = ! plugin.matchV.get(); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    // a matte translucent key in a black bezel, lit from inside when on
    static void cap (Graphics& g, Rectangle<float> r, bool on, Colour col)
    {
        g.setColour (Colour (0xff0a0a0b)); g.fillRoundedRectangle (r.expanded (4), 3);
        g.setColour (Colours::white.withAlpha (0.12f)); g.fillRect (r.expanded (4).withHeight (1));
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.06f)); g.fillRoundedRectangle (r.expanded (3.0f + 2.5f * k), 4 + k); }
        ColourGradient fill (on ? col.brighter (0.9f) : col.withMultipliedBrightness (0.38f).withMultipliedSaturation (0.6f), r.getCentreX(), r.getY() + r.getHeight() * 0.55f,
                             on ? col.darker (0.6f) : col.withMultipliedBrightness (0.16f).withMultipliedSaturation (0.6f), r.getRight() + 4, r.getY() + r.getHeight() * 0.55f, true);
        fill.addColour (0.55, on ? col : col.withMultipliedBrightness (0.26f).withMultipliedSaturation (0.6f));
        g.setGradientFill (fill); g.fillRoundedRectangle (r, 1.5f);
        MaxHW::grain (g, r, 0.10f, (int) r.getY());
        g.setColour (Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r, 1.5f, 1.0f);
        g.setColour (Colours::white.withAlpha (on ? 0.35f : 0.12f)); g.fillRect (r.getX() + 1, r.getY() + 1, r.getWidth() - 2, 1.0f);
    }
    Image buildFace (bool dark) const
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        g.fillAll (Colour (0xff101012));
        const float T = 30;
        const auto f = Rectangle<float> (0, T, (float) W, (float) H - T);
        if (dark) brushed (g, f, Colour (0xff2a2b2e), Colour (0xff141517), 0.10f, 5);
        else      brushed (g, f, Colour (0xffd9dbde), Colour (0xffa6aab0), 0.10f, 5);
        grain (g, f, 0.04f);
        ColourGradient vig (Colours::transparentBlack, f.getX() + f.getWidth() * 0.45f, f.getY() + f.getHeight() * 0.25f, Colours::black.withAlpha (0.38f), f.getRight(), f.getBottom(), true);
        vig.addColour (0.45, Colours::transparentBlack);
        g.setGradientFill (vig); g.fillRect (f);
        g.setColour (Colours::white.withAlpha (0.4f)); g.fillRect (f.withHeight (1));
        g.setColour (Colours::black.withAlpha (0.55f)); g.fillRect (f.withTop (f.getBottom() - 3));
        const Colour engr = dark ? Colours::black : Colours::white;
        // the rack ears: a step and the slots
        for (float x : { 0.0f, (float) W - 40 }) { g.setColour (Colours::black.withAlpha (0.10f)); g.fillRect (x, T, 40.0f, f.getHeight()); }
        for (float x : { 39.0f, (float) W - 41 }) { g.setColour (Colours::black.withAlpha (0.35f)); g.fillRect (x, T, 1.0f, f.getHeight()); g.setColour ((dark ? Colours::white : Colours::white).withAlpha (0.18f)); g.fillRect (x + 1, T, 1.0f, f.getHeight()); }
        for (float x : { 20.0f, (float) W - 20 })
            for (float y : { T + 34, T + 156 })
            {
                g.setColour (Colour (0xff050505)); g.fillRoundedRectangle (Rectangle<float> (20, 11).withCentre ({ x, y }), 5.5f);
                screw (g, { x, y }, 4.2f);
            }
        // the engraved frame
        const auto fr = Rectangle<float> (56, T + 18, 708, 154);
        g.setColour (Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (fr, 3, 0.9f);
        g.setColour (engr.withAlpha (0.22f)); g.drawRoundedRectangle (fr.translated (0.8f, 0.8f), 3, 0.9f);
        const Colour dim = dark ? Colour (0xff7d828a) : Colour (0xff5c6168);
        labelAt (g, "MODEL", { key361.getCentreX(), key180.getBottom() + 22 }, dim, 6.5f, 0.34f);
        // the name plate: black anodized, two small screws
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (plateR.translated (0, 1.5f), 2);
        brushed (g, plateR, Colour (0xff1b1c1f), Colour (0xff0d0d0f), 0.08f, 11);
        screw (g, { plateR.getX() + 7, plateR.getCentreY() }, 2.6f);
        screw (g, { plateR.getRight() - 7, plateR.getCentreY() }, 2.6f);
        label (g, "MAX GLOW", plateR.withHeight (24).translated (0, 3), Colour (0xffe6e8ea), 10.5f, 0.32f, Justification::centred, false);
        label (g, "VOCAL ENHANCER", plateR.withTrimmedTop (24).withHeight (9), Colour (0xff7d828a), 5.5f, 0.36f, Justification::centred, false);
        return img;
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
    float liftNow() const
    {
        auto& e = const_cast<MaxGlowPlugin&> (plugin).getEffect();
        float m = 0; for (auto& v : e.liftNowDb) m = jmax (m, v.load());
        return plugin.isEnabled() ? m : 0.0f;
    }
    void timerCallback() override
    {
        if (liftS.step (liftNow(), 0.25f)) repaint (Rectangle<int> (600, 100, 170, 60));
        // anything else changed (automation, undo, a preset): repaint the whole window
        const float sig = (float) plugin.modelV.get() * 1000.0f + plugin.dry->getCurrentNormalisedValue() + plugin.wet->getCurrentNormalisedValue() * 3.0f
                        + plugin.compression->getCurrentNormalisedValue() * 7.0f + plugin.level->getCurrentNormalisedValue() * 13.0f
                        + (plugin.vocalV.get() ? 100.0f : 0.0f) + (plugin.matchV.get() ? 200.0f : 0.0f) + (plugin.isEnabled() ? 400.0f : 0.0f);
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }
    float lastSig = -1;
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGlowPlugin::createEditor() { return std::make_unique<MaxGlowEditor> (*this); }
