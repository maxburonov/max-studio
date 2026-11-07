#pragma once
// Max Glow (built-in plug-in): lifts the quiet detail already in the sound. Its knobs are the reference's (Gem Dopamine,
// measured in the Plugin Lab, every knob across its range on a fresh instance) carried over 1 to 1:
//   Model 1 / 2, Vocal, Compression, Level (-15 .. +15 dB on the effect), Dry, Wet (both square law)
//   output = Dry^2 x input + Wet^2 x Level x effect   (measured: exact to -146 .. -152 dB)
// The effect: model 361 at Compression 0.4 is mspitch::Dop361 (four bands, fitted 2026-11-08); elsewhere it is still
// mspitch::Enhancer with its older null-test profile (Enhancer::referenceProfile), the two faded within +-0.15.
// The whole output is 32 samples late and reports that latency, as the reference does.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "mspitch/dsp/Enhancer.h"
#include "mspitch/dsp/Dop361.h"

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
    // 32 samples, as the reference reports (and is): with latency compensation both line up for a null test
    double getLatencySeconds() override                 { return (double) refDelay / jmax (1.0, sr); }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        effect.prepare (sr);
        d361.prepare (sr, mspitch::Dop361::fitDefault());
        lastKey = {};
        wetBuf.setSize (2, jmax (512, info.blockSizeSamples), false, false, true);
        newBuf.setSize (2, jmax (512, info.blockSizeSamples), false, false, true);
        inPow = outPow = 0; clearDelay();
    }
    void deinitialise() override {}
    void reset() override { effect.reset(); d361.reset(); inPow = outPow = 0; clearDelay(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        ScopedNoDenormals noDenormals;
        if (! isEnabled())
        {
            // bypassed: the reported latency stays, so the dry signal is still 32 samples late (the track stays in time)
            auto& b = *rc.destBuffer;
            for (int c = 0; c < jmin (2, b.getNumChannels()); ++c)
                for (int i = 0; i < rc.bufferNumSamples; ++i) b.setSample (c, rc.bufferStartSample + i, delayed (c, b.getSample (c, rc.bufferStartSample + i)));
            return;
        }
        processRange (*rc.destBuffer, rc.bufferStartSample, rc.bufferNumSamples);
    }
    // (also used by the window preview hook: the same path without a host)
    void preview (AudioBuffer<float>& b, double rate)
    {
        if (std::abs (rate - sr) > 0.5 || wetBuf.getNumSamples() == 0) { sr = rate; effect.prepare (sr); d361.prepare (sr, mspitch::Dop361::fitDefault()); lastKey = {}; wetBuf.setSize (2, 512); newBuf.setSize (2, 512); inPow = outPow = 0; clearDelay(); }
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
        // model 361: the new four-band model (fitted 2026-11-08) where it was fitted - Compression 0.4 - faded into the
        // older fit within +-0.15 of it, so the knob stays smooth until the other settings are fitted too. Each engine
        // runs only while it is heard.
        const bool m361 = k.model == 0 && ! k.vocal;
        const float wNew = m361 ? jmax (0.0f, 1.0f - std::abs ((float) k.comp - 0.4f) / 0.15f) : 0.0f;
        if (wetBuf.getNumSamples() < n) wetBuf.setSize (2, n, false, false, true);
        if (newBuf.getNumSamples() < n) newBuf.setSize (2, n, false, false, true);
        for (int c = 0; c < nch; ++c) wetBuf.copyFrom (c, 0, buf, c, rc.bufferStartSample, n);
        if (wNew < 1.0f)
        {
            float* ch[2] = { wetBuf.getWritePointer (0), nch > 1 ? wetBuf.getWritePointer (1) : nullptr };
            effect.process (ch, nch, n);
        }
        if (wNew > 0.0f)
        {
            for (int c = 0; c < nch; ++c) newBuf.copyFrom (c, 0, buf, c, rc.bufferStartSample, n);
            float* nc[2] = { newBuf.getWritePointer (0), nch > 1 ? newBuf.getWritePointer (1) : nullptr };
            d361.process (nc, nch, n);
            for (int c = 0; c < nch; ++c)
            {
                wetBuf.applyGain (c, 0, n, 1.0f - wNew);
                wetBuf.addFrom (c, 0, newBuf, c, 0, n, wNew);
            }
        }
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
                // the whole output 32 samples late, as on the reference (which reports those 32 samples as its latency)
                const float y = delayed (c, outS[c] * g);
                buf.setSample (c, rc.bufferStartSample + i, y);
                pkOut = jmax (pkOut, std::abs (y));
            }
            pushScope (in0, wg * wetBuf.getSample (0, i) * g);
        }
        matchDb = (float) Decibels::gainToDecibels (g);
        // the lift shown: how much louder the output is than the input right now (Dry / Wet / Level included)
        liftShown = inPow > 1e-9 ? (float) jlimit (0.0, 24.0, 10.0 * std::log10 ((outPow + 1e-12) / inPow)) : 0.0f;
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
    std::atomic<float> liftShown { 0 };
    std::atomic<float> inMeter { 0 }, outMeter { 0 }, matchDb { 0 };
    double getSampleRate() const { return sr; }

    // the scope for the window: the input and the effect path (as it is mixed in), 8192 samples each
    static constexpr int scopeSize = 8192;
    std::array<float, scopeSize> scopeIn {}, scopeFx {};
    std::atomic<int> scopePos { 0 };

private:
    struct Key { int model = -1; bool vocal = false; float comp = -1; bool operator== (const Key& o) const { return model == o.model && vocal == o.vocal && comp == o.comp; } };
    mspitch::Enhancer effect;
    mspitch::Dop361 d361;
    AudioBuffer<float> newBuf;
    static constexpr int refDelay = 32;
    std::array<std::array<float, refDelay>, 2> dline {};
    std::array<int, 2> dpos {};
    void clearDelay() { for (auto& d : dline) d.fill (0.0f); dpos = {}; }
    float delayed (int c, float v) { auto& d = dline[(size_t) c]; int& p = dpos[(size_t) c]; const float o = d[(size_t) p]; d[(size_t) p] = v; p = (p + 1) % refDelay; return o; }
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
// The Max Glow window (design/glow_v10.png, variant B, chosen 2026-11-08 00:33): smoked glass; the model keys and the
// lights follow the model's colour (361 rose, 180 blue - two models, two colours, as on the reference). Dry, Wet, Comp,
// Level as ivory knobs in rings of dots (Comp only in 361, as on the reference), the name and the lift as a thin bar. Vocal and loudness match are in the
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
        const Colour col = m180 ? Colour (0xff2f8bff) : Colour (0xffff2d74);
        if (glass.isNull()) glass = buildGlass();
        g.drawImage (glass, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);

        // the top bar
        const Colour barText (0xffe8e8ec), barDim (0xff9a9aa2);
        lamp (g, powerC, Colour (0xffff1a2e), plugin.isEnabled(), 3.6f);
        g.setFont (FontOptions (12.0f)); g.setColour (prevR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
        g.setColour (nextR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
        g.setColour (Colour (0xff181a1e).brighter (presetR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 3);
        g.setFont (FontOptions (11.0f)); g.setColour (barText);
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetR.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
        const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
        for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", ! slotB }, { bR, "B", slotB } })
        {
            g.setColour (on ? Colour (0xff2a2a2e) : Colour (0xff181a1e)); g.fillRoundedRectangle (r, 3);
            g.setFont (FontOptions (11.0f, Font::bold)); g.setColour (on ? Colours::white : barDim);
            g.drawText (t, r, Justification::centred, false);
        }
        g.setFont (FontOptions (12.0f)); g.setColour (undoR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
        g.setColour (redoR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);

        // the model keys: a thin ring that lights in the model's colour
        auto key = [&] (Rectangle<float> r, const char* t, bool on, Colour c)
        {
            const float rad = r.getHeight() * 0.5f, hv = r.contains (mousePos) ? 1.0f : 0.0f;
            if (on)
            {
                for (int k = 4; k >= 1; --k) { g.setColour (c.withAlpha (0.05f)); g.fillRoundedRectangle (r.expanded (2.0f * k), rad + 2.0f * k); }
                g.setColour (c.withAlpha (0.18f)); g.fillRoundedRectangle (r, rad);
            }
            g.setColour (on ? c : Colour (0xff2c3038).brighter (0.3f * hv)); g.drawRoundedRectangle (r.reduced (0.75f), rad, 1.5f);
            g.setFont (font (10.0f, true, 0.14f)); g.setColour (on ? c.brighter (0.25f) : Colour (0xff6b7280));
            g.drawText (t, r, Justification::centred, false);
        };
        key (key361, "361", ! m180, Colour (0xffff2d74));
        key (key180, "180", m180, Colour (0xff2f8bff));

        // the knobs: ivory caps, a ring of dots lit up to the value
        for (auto& k : knobs())
        {
            const float v = k.p->getCurrentNormalisedValue(), R = 25;
            for (int i = 0; i < 31; ++i)
            {
                const float f = (float) i / 30.0f, a = degreesToRadians (-225.0f + 270.0f * f);
                const bool on = f <= v + 1.0e-4f;
                const float d = i % 5 == 0 ? 3.2f : 2.0f;
                const Point<float> p (k.c.x + (R + 12) * std::cos (a), k.c.y + (R + 12) * std::sin (a));
                if (on) { g.setColour (col.withAlpha (0.25f)); g.fillEllipse (Rectangle<float> (d + 3, d + 3).withCentre (p)); }
                g.setColour (on ? col : Colour (0xff2a2d33)); g.fillEllipse (Rectangle<float> (d, d).withCentre (p));
            }
            const auto& body = ivoryKnob (R);
            const float side = (float) body.getWidth() / imgScale;
            g.drawImage (body, Rectangle<float> (side, side).withCentre (k.c), RectanglePlacement::stretchToFit);
            const float a = degreesToRadians (knobAngle (v));
            g.setColour (Colour (0xff1d1e21));
            g.drawLine (k.c.x + R * 0.3f * std::cos (a), k.c.y + R * 0.3f * std::sin (a), k.c.x + R * 0.9f * std::cos (a), k.c.y + R * 0.9f * std::sin (a), 2.5f);
            g.setFont (font (8.5f, true, 0.28f)); g.setColour (Colour (0xffc9ccd1));
            g.drawText (k.name, Rectangle<float> (120, 12).withCentre (k.c.translated (0, 54)), Justification::centred, false);
            if (drag.p == k.p || k.c.getDistanceFrom (mousePos) < 36)
            {
                g.setFont (FontOptions (9.5f)); g.setColour (Colour (0xff8b929c));
                g.drawText (k.p->getCurrentValueAsString(), Rectangle<float> (120, 12).withCentre (k.c.translated (0, 68)), Justification::centred, false);
            }
        }

        // the lift: a thin bar in the model's colour (0 .. 8 dB)
        const auto bar = Rectangle<float> (626, 128, 124, 3);
        g.setColour (Colour (0xff1d1f24)); g.fillRoundedRectangle (bar, 1.5f);
        const float f = jlimit (0.0f, 1.0f, liftS.v / 8.0f);
        if (f > 0.005f)
        {
            g.setColour (col.withAlpha (0.3f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f).expanded (0, 2), 3);
            g.setColour (col); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f), 1.5f);
        }
        g.setFont (font (6.5f, true, 0.24f)); g.setColour (Colour (0xff8b929c));
        String t = "LIFT  +" + String (liftS.v, 1) + " dB";
        if (plugin.vocalV.get()) t << "   VOCAL";
        if (plugin.matchV.get()) t << "   MATCH";
        g.drawText (t, Rectangle<float> (626, 140, 160, 10), Justification::centredLeft, false);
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
    Image glass;
    Point<float> mousePos { -100, -100 };
    MaxLook::Smooth liftS;
    const Point<float> powerC { 20, 15 };
    const Rectangle<float> prevR { 40, 5, 16, 20 }, nextR { 56, 5, 16, 20 }, presetR { 74, 5, 220, 20 }, aR { 304, 5, 22, 20 }, bR { 330, 5, 22, 20 },
                           undoR { 364, 5, 20, 20 }, redoR { 386, 5, 20, 20 }, key361 { 76, 80, 54, 30 }, key180 { 76, 134, 54, 30 }, plateR { 610, 60, 160, 40 };
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; } drag;
    struct K { Point<float> c; te::AutomatableParameter* p; const char* name; };

    // Dry, Wet, Comp, Level in 361; Dry, Wet, Level in 180 (as on the reference)
    std::vector<K> knobs() const
    {
        const float y = 120;
        if (plugin.modelV.get() != 0)
            return { { { 255, y }, plugin.dry.get(), "DRY" }, { { 388, y }, plugin.wet.get(), "WET" }, { { 520, y }, plugin.level.get(), "LEVEL" } };
        return { { { 230, y }, plugin.dry.get(), "DRY" }, { { 335, y }, plugin.wet.get(), "WET" }, { { 440, y }, plugin.compression.get(), "COMP" }, { { 545, y }, plugin.level.get(), "LEVEL" } };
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
    // the smoked glass panel (static): top bar, the glass, the printing
    Image buildGlass() const
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        g.fillAll (Colour (0xff0e0f12));
        const auto f = Rectangle<float> (0, 30, (float) W, (float) H - 30);
        g.setGradientFill (ColourGradient (Colour (0xff14161b), 0, f.getY(), Colour (0xff060709), 0, f.getBottom(), false));
        g.fillRect (f);
        { ColourGradient gl (Colour (0xff0a0b0e), 0, f.getY(), Colour (0xff0a0b0e), 0, f.getBottom(), false); gl.addColour (0.5, Colour (0xff0a0b0e)); }
        g.setColour (Colours::white.withAlpha (0.03f)); g.fillRect (f.withHeight (60));
        g.setColour (Colours::white.withAlpha (0.25f)); g.fillRect (f.withHeight (1));
        grain (g, f, 0.025f, 17);
        g.setFont (font (13.0f, false, 0.36f)); g.setColour (Colour (0xfff4f6f8));
        g.drawText ("MAX GLOW", Rectangle<float> (plateR.getX(), 82, plateR.getWidth(), 18), Justification::centred, false);
        g.setFont (font (6.0f, true, 0.34f)); g.setColour (Colour (0xff6b7280));
        g.drawText ("VOCAL ENHANCER", Rectangle<float> (plateR.getX(), 101, plateR.getWidth(), 10), Justification::centred, false);
        g.setColour (Colour (0xff6b7280));
        g.drawText ("MODEL", Rectangle<float> (key361.getX(), key180.getBottom() + 10, key361.getWidth(), 10), Justification::centred, false);
        return img;
    }
    // an ivory knob cap with its shadow (cached by size)
    static const Image& ivoryKnob (float R)
    {
        using namespace MaxHW;
        static std::map<int, Image> cache;
        auto it = cache.find (roundToInt (R * 10));
        if (it != cache.end()) return it->second;
        const float pad = R * 0.5f + 6.0f, side = 2 * (R + pad);
        Image img (Image::ARGB, (int) std::ceil (side * imgScale), (int) std::ceil (side * imgScale), true);
        {
            Graphics g (img); g.addTransform (AffineTransform::scale (imgScale));
            const Point<float> c (side * 0.5f, side * 0.5f);
            softShadow (g, Rectangle<float> (2 * R + 4, 2 * R).withCentre (c.translated (2, 7)), 0.7f, 8);
            ColourGradient cap (Colour (0xfffbf8f1), c.x - R * 0.2f, c.y - R * 0.4f, Colour (0xffa59e90), c.x + R, c.y + R, true);
            cap.addColour (0.6, Colour (0xffddd6c8));
            g.setGradientFill (cap); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
            g.setColour (Colour (0xff7a7466)); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
            g.setColour (Colours::white.withAlpha (0.35f)); g.drawEllipse (Rectangle<float> (2 * R - 6, 2 * R - 6).withCentre (c.translated (0, -0.5f)), 0.8f);
        }
        return cache.emplace (roundToInt (R * 10), img).first->second;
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
                if (id.startsWith ("ab") || StringArray { "enabled", "customName", "sidechainSourceID", "windowX", "windowY", "windowLocked", "frozen", "process", "id", "type" }.contains (id)) continue;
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
        return plugin.isEnabled() ? plugin.liftShown.load() : 0.0f;
    }
    void timerCallback() override
    {
        if (liftS.step (liftNow(), 0.25f)) repaint (Rectangle<int> (600, 120, 210, 40));
        // anything else changed (automation, undo, a preset): repaint the whole window
        const float sig = (float) plugin.modelV.get() * 1000.0f + plugin.dry->getCurrentNormalisedValue() + plugin.wet->getCurrentNormalisedValue() * 3.0f
                        + plugin.compression->getCurrentNormalisedValue() * 7.0f + plugin.level->getCurrentNormalisedValue() * 13.0f
                        + (plugin.vocalV.get() ? 100.0f : 0.0f) + (plugin.matchV.get() ? 200.0f : 0.0f) + (plugin.isEnabled() ? 400.0f : 0.0f);
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }
    float lastSig = -1;
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGlowPlugin::createEditor() { return std::make_unique<MaxGlowEditor> (*this); }
