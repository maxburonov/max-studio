#pragma once
// Max Glow (built-in plug-in): lifts the quiet detail already in the sound. Its knobs are the reference's (Gem Dopamine,
// measured in the Plugin Lab, every knob across its range on a fresh instance) carried over 1 to 1:
//   Model 1 / 2, Vocal, Compression, Level (-15 .. +15 dB on the effect), Dry, Wet (both square law)
//   output = Dry^2 x input + Wet^2 x Level x effect   (measured: exact to -146 .. -152 dB)
// The effect is mspitch::Enhancer with the profile fitted by null tests (Enhancer::referenceProfile, numbers there).
// Window: the approved mockup design/maxglow_mock2.png (dark theme greys, rose accent - no yellow, user 2026-11-07).
#include "Common.h"
#include "MaxLook.h"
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
class MaxGlowEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGlowEditor (MaxGlowPlugin& p) : plugin (p)
    {
        constrainer.setMinimumSize (900, 560);
        setSize (984, 600);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    struct C
    {
        static Colour win()   { return Colour (0xff1d1d1d); }
        static Colour bar()   { return Colour (0xff262626); }
        static Colour card()  { return Colour (0xff141414); }
        static Colour well()  { return Colour (0xff1a1a1a); }
        static Colour edge()  { return Colour (0xff2a2a2a); }
        static Colour edge2() { return Colour (0xff3a3a3a); }
        static Colour text()  { return Colour (0xffeaeaea); }
        static Colour text2() { return Colour (0xffb6b6b6); }
        static Colour text3() { return Colour (0xff868686); }
        static Colour amber() { return Colour (0xffff6f91); }   // rose (the user: no yellow)
        static Colour gold()  { return Colour (0xffffb3c4); }
    };

    void resized() override
    {
        auto r = getLocalBounds().toFloat();
        topBar = r.removeFromTop (56.0f);
        {
            auto t = topBar.reduced (18.0f, 12.0f);
            prevB = t.removeFromLeft (32); t.removeFromLeft (8);
            presetB = t.removeFromLeft (170); t.removeFromLeft (8);
            nextB = t.removeFromLeft (32);
            powerB = t.removeFromRight (32); t.removeFromRight (8);
            redoB = t.removeFromRight (32); t.removeFromRight (8);
            undoB = t.removeFromRight (32); t.removeFromRight (8);
            abB = t.removeFromRight (62); t.removeFromRight (10);
            vocalB = t.removeFromRight (96); t.removeFromRight (10);
            modelB = t.removeFromRight (160);
            titleR = t;
        }
        auto b = r.reduced (18.0f);
        leftCard = b.removeFromLeft (jmin (300.0f, b.getWidth() * 0.33f)); b.removeFromLeft (18.0f);
        matchRow = b.removeFromBottom (52.0f); b.removeFromBottom (14.0f);
        knobRow = b.removeFromBottom (110.0f); b.removeFromBottom (14.0f);
        mapCard = b;
        {
            auto l = leftCard.reduced (18.0f);
            leftHead = l.removeFromTop (20.0f);
            note = l.removeFromBottom (40.0f); l.removeFromBottom (12.0f);
            auto meters = l.removeFromBottom (56.0f); l.removeFromBottom (12.0f);
            inM = meters.removeFromLeft ((meters.getWidth() - 10.0f) * 0.5f); meters.removeFromLeft (10.0f); outM = meters;
            const float d = jmin (l.getWidth(), l.getHeight()) - 6.0f;
            orbArea = l.withSizeKeepingCentre (d, d);
        }
        {
            auto m = mapCard.reduced (18.0f, 16.0f);
            mapHead = m.removeFromTop (24.0f);
            m.removeFromTop (8.0f);
            bandRow = m.removeFromBottom (36.0f); m.removeFromBottom (6.0f);
            axisRow = m.removeFromBottom (16.0f);
            specArea = m;
        }
        {
            const float w = (knobRow.getWidth() - 24.0f) / 3.0f;
            auto k = knobRow;
            levelK = k.removeFromLeft (w); k.removeFromLeft (12.0f);
            dryK = k.removeFromLeft (w); k.removeFromLeft (12.0f);
            wetK = k;
        }
    }

    void paint (Graphics& g) override
    {
        g.fillAll (C::win());
        {
            const auto c = orbArea.getCentre();
            g.setGradientFill (ColourGradient (C::amber().withAlpha (0.06f), c.x, c.y, C::amber().withAlpha (0.0f), c.x + 300.0f, c.y, true));
            g.fillEllipse (Rectangle<float> (600, 600).withCentre (c));
        }
        paintTop (g);
        paintLeft (g);
        paintMap (g);
        paintKnobs (g);
        paintMatch (g);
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
        if (vocalB.contains (pos)) { um.beginNewTransaction ("Max Glow Vocal"); plugin.vocalV = ! plugin.vocalV.get(); repaint(); return; }
        if (matchRow.contains (pos)) { um.beginNewTransaction ("Max Glow Loudness Match"); plugin.matchV = ! plugin.matchV.get(); repaint(); return; }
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
    ComponentBoundsConstrainer constrainer;
    Rectangle<float> topBar, prevB, nextB, presetB, titleR, modelB, vocalB, abB, undoB, redoB, powerB;
    Rectangle<float> leftCard, leftHead, orbArea, inM, outM, note, mapCard, mapHead, specArea, axisRow, bandRow, knobRow, levelK, dryK, wetK, matchRow;
    Point<float> mousePos { -100, -100 };
    struct Drag { te::AutomatableParameter* p = nullptr; float startY = 0, start = 0; } drag;
    MaxLook::Smooth ringS, levelS, dryS, wetS, glowS, matchS, vocalS, modelS;
    std::map<int, MaxLook::Smooth> hovers;
    double t = 0.0;
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder, nBins = 96;
    dsp::FFT fft { fftOrder };
    std::array<float, nBins> specIn {}, specOut {};
    bool specStarted = false;

    te::AutomatableParameter* paramAt (Point<float> pos) const
    {
        if (pos.getDistanceFrom (orbArea.getCentre()) < orbArea.getWidth() * 0.5f) return plugin.compression.get();
        if (levelK.contains (pos)) return plugin.level.get();
        if (dryK.contains (pos)) return plugin.dry.get();
        if (wetK.contains (pos)) return plugin.wet.get();
        return nullptr;
    }
    float hov (int id) { return hovers[id].v; }
    static String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }
    static void pill (Graphics& g, Rectangle<float> r, float hover = 0.0f, Colour fill = C::well(), Colour edge = C::edge2())
    {
        const float rad = r.getHeight() * 0.5f;
        g.setColour (fill.brighter (0.08f * hover)); g.fillRoundedRectangle (r, rad);
        g.setColour (edge.brighter (0.25f * hover)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
    }
    static void card (Graphics& g, Rectangle<float> r, float rad = 18.0f, Colour fill = C::card(), Colour edge = C::edge())
    {
        g.setColour (fill); g.fillRoundedRectangle (r, rad);
        g.setColour (edge); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
    }
    static void caps (Graphics& g, const String& s, Rectangle<float> r, Colour c, float size = 10.5f, Justification j = Justification::centredLeft)
    {
        g.setColour (c); g.setFont (MaxLook::caps (size, 0.18f)); g.drawText (s.toUpperCase(), r, j, false);
    }
    static String dbText (float v, int dec = 1)
    {
        if (std::abs (v) < 0.05f) return "0.0";
        return (v < 0 ? u8 ("\xe2\x88\x92") : String ("+")) + String (std::abs (v), dec);
    }

    void paintTop (Graphics& g)
    {
        using namespace MaxLook;
        g.setColour (C::bar()); g.fillRect (topBar);
        g.setColour (C::edge()); g.fillRect (topBar.withTop (topBar.getBottom() - 1.0f));
        auto iconPill = [&] (Rectangle<float> r, Icon ic, int id, bool lit = false)
        {
            pill (g, r, hov (id));
            drawIcon (g, ic, r.getCentre(), lit ? C::gold() : C::text2().interpolatedWith (C::text(), hov (id)));
        };
        iconPill (prevB, Icon::prev, 1); iconPill (nextB, Icon::next, 2);
        pill (g, presetB, hov (3));
        g.setColour (C::text()); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Default").toString(), presetB.reduced (14, 0), Justification::centredLeft, true);
        g.setColour (C::text3()); g.drawText (u8 ("\xe2\x96\xbe"), presetB.reduced (12, 0), Justification::centredRight, false);
        {
            auto f = MaxLook::caps (14.0f, 0.32f);
            const String a ("MAX "), b ("GLOW");
            const float wa = GlyphArrangement::getStringWidth (f, a), wb = GlyphArrangement::getStringWidth (f, b);
            const float x = titleR.getCentreX() - (wa + wb) * 0.5f;
            g.setFont (f);
            g.setColour (C::text()); g.drawText (a, Rectangle<float> (x, titleR.getY(), wa + 4, titleR.getHeight()), Justification::centredLeft, false);
            g.setColour (C::amber()); g.drawText (b, Rectangle<float> (x + wa, titleR.getY(), wb + 8, titleR.getHeight()), Justification::centredLeft, false);
        }
        // Model 1 | Model 2 (the highlight slides)
        {
            pill (g, modelB, 0.0f, C::win(), C::edge());
            auto in = modelB.reduced (3.0f);
            auto hl = in.withWidth (in.getWidth() * 0.5f).translated (in.getWidth() * 0.5f * modelS.v, 0);
            g.setColour (C::edge2()); g.fillRoundedRectangle (hl, hl.getHeight() * 0.5f);
            for (int m = 0; m < 2; ++m)
            {
                auto r = in.withWidth (in.getWidth() * 0.5f).translated (in.getWidth() * 0.5f * (float) m, 0);
                const bool on = plugin.modelV.get() == m;
                g.setColour (on ? C::text() : C::text3()); g.setFont (FontOptions (UI::fs (12.0f), on ? Font::bold : Font::plain));
                g.drawText ("Model " + String (m + 1), r, Justification::centred, false);
            }
        }
        // Vocal switch
        {
            pill (g, vocalB, hov (9));
            g.setColour (C::text()); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText ("Vocal", vocalB.withTrimmedLeft (14.0f), Justification::centredLeft, false);
            auto sw = Rectangle<float> (28, 16).withCentre ({ vocalB.getRight() - 26.0f, vocalB.getCentreY() });
            g.setColour (C::edge2().interpolatedWith (C::amber(), vocalS.v)); g.fillRoundedRectangle (sw, 8.0f);
            g.setColour (C::text2().interpolatedWith (Colours::white, vocalS.v));
            g.fillEllipse (Rectangle<float> (12, 12).withCentre ({ sw.getX() + 8.0f + 12.0f * vocalS.v, sw.getCentreY() }));
        }
        pill (g, abB, hov (5));
        {
            const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
            g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            auto ar = abB.reduced (10, 0);
            g.setColour (slotB ? C::text3() : C::text()); g.drawText ("A", ar.removeFromLeft (ar.getWidth() * 0.42f), Justification::centredRight, false);
            g.setColour (Colour (0xff5a5a5a)); g.drawText ("|", ar.removeFromLeft (ar.getWidth() * 0.27f), Justification::centred, false);
            g.setColour (slotB ? C::text() : C::text3()); g.drawText ("B", ar, Justification::centredLeft, false);
        }
        iconPill (undoB, Icon::undo, 6); iconPill (redoB, Icon::redo, 7);
        iconPill (powerB, Icon::power, 8, plugin.isEnabled());
    }

    float liftNow() const
    {
        auto& e = const_cast<MaxGlowPlugin&> (plugin).getEffect();
        float m = 0; for (auto& v : e.liftNowDb) m = jmax (m, v.load());
        return m;
    }

    void paintLeft (Graphics& g)
    {
        card (g, leftCard);
        g.setColour (C::text3()); g.fillEllipse (Rectangle<float> (7, 7).withCentre ({ leftHead.getX() + 4.0f, leftHead.getCentreY() }));
        caps (g, "Compression", leftHead.withTrimmedLeft (16.0f), C::text2());
        caps (g, u8 ("drag \xc2\xb7 scroll"), leftHead, C::text3(), 10.5f, Justification::centredRight);
        const auto c = orbArea.getCentre();
        const float R = orbArea.getWidth() * 0.5f;
        const int n = 48;
        const float lit = ringS.v * (float) (n - 1);
        const float a0 = degreesToRadians (-225.0f), span = degreesToRadians (270.0f);
        for (int i = 0; i < n; ++i)
        {
            const float a = a0 + span * (float) i / (float) (n - 1);
            const float on = jlimit (0.0f, 1.0f, lit - (float) i + 1.0f);
            const bool tip = (float) i > lit - 3.0f;
            const auto col = Colour::fromHSV ((338.0f + (float) i * 0.4f) / 360.0f, 0.62f, 1.0f, 1.0f);
            g.setColour (Colour (0xff333333).interpolatedWith (tip ? Colour (0xffffd6e0) : col, on));
            g.drawLine ({ c.x + R * 0.905f * std::cos (a), c.y + R * 0.905f * std::sin (a), c.x + R * 0.975f * std::cos (a), c.y + R * 0.975f * std::sin (a) }, 4.0f * R / 125.0f);
        }
        {
            const float ah = a0 + span * ringS.v, rr = R * 0.94f;
            const Point<float> hp (c.x + rr * std::cos (ah), c.y + rr * std::sin (ah));
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillEllipse (Rectangle<float> (20, 20).withCentre (hp));
            g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (11, 11).withCentre (hp));
        }
        const float ro = R * 0.76f;
        auto orb = Rectangle<float> (ro * 2, ro * 2).withCentre (c);
        {
            const float glow = 0.10f + 0.22f * glowS.v + 0.06f * hov (20);
            for (int k = 6; k >= 1; --k) { g.setColour (C::amber().withAlpha (glow * 0.15f)); g.fillEllipse (orb.expanded ((float) k * 2.6f)); }
            ColourGradient og (Colour (0xff3b3537), c.x - ro * 0.3f, c.y - ro * 0.45f, Colour (0xff181818), c.x + ro * 0.7f, c.y + ro * 0.9f, true);
            og.addColour (0.6, Colour (0xff252223));
            g.setGradientFill (og); g.fillEllipse (orb);
            g.setColour (Colour (0xff4a4a4a)); g.drawEllipse (orb.reduced (0.75f), 1.5f);
        }
        {
            Path w;
            const float y0 = c.y + ro * 0.46f, amp = ro * (0.06f + 0.12f * glowS.v);
            for (float x = -ro * 0.6f; x <= ro * 0.6f; x += 2.0f)
            {
                const float y = y0 - amp * std::exp (-x * x / (ro * ro * 0.09f)) * (0.85f + 0.15f * (float) std::sin (t * 2.0));
                if (x <= -ro * 0.6f) w.startNewSubPath (c.x + x, y); else w.lineTo (c.x + x, y);
            }
            g.setColour (C::amber().withAlpha (0.7f)); g.strokePath (w, PathStrokeType (2.0f));
        }
        const float k = ro / 94.0f;
        caps (g, "Compression", Rectangle<float> (orb.getWidth(), 16).withCentre ({ c.x, c.y - ro * 0.38f }), C::text2(), 10.5f * k, Justification::centred);
        {
            const String v (roundToInt (plugin.compression->getCurrentValue() * 100.0f));
            auto f = FontOptions (UI::fs (46.0f * k), Font::bold);
            g.setFont (f); g.setColour (C::text());
            g.drawText (v, Rectangle<float> (orb.getWidth(), 56 * k).withCentre ({ c.x - 6.0f * k, c.y + 4.0f * k }), Justification::centred, false);
            const float w = GlyphArrangement::getStringWidth (Font (f), v);
            g.setFont (FontOptions (UI::fs (16.0f * k), Font::bold)); g.setColour (C::text2());
            g.drawText ("%", Rectangle<float> (c.x + w * 0.5f, c.y - 2.0f * k, 30.0f * k, 22.0f * k), Justification::centredLeft, false);
        }
        caps (g, "Lift " + dbText (liftNow()) + " dB", Rectangle<float> (orb.getWidth(), 16).withCentre ({ c.x, c.y + ro * 0.66f }), C::text3(), 10.0f * k, Justification::centred);
        auto meter = [&] (Rectangle<float> r, const String& name, float pk, Colour col)
        {
            card (g, r, 12.0f, C::win(), C::edge());
            caps (g, name, r.reduced (12, 8).withHeight (14), C::text3(), 10.5f);
            auto bar = Rectangle<float> (r.getX() + 12, r.getBottom() - 18, r.getWidth() - 24, 6);
            g.setColour (C::edge()); g.fillRoundedRectangle (bar, 3.0f);
            const float f = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (pk, -60.0f) + 60.0f) / 60.0f);
            g.setColour (col); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f), 3.0f);
        };
        meter (inM, "In", plugin.inMeter.load(), C::text2());
        meter (outM, "Out", plugin.outMeter.load(), C::amber());
        g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawFittedText (u8 ("Lifts what is already there \xe2\x80\x94 breath, air,\nroom, tails. More compression = denser."), note.toNearestInt(), Justification::centred, 2);
    }

    void paintMap (Graphics& g)
    {
        card (g, mapCard);
        caps (g, "Glow map", mapHead.withWidth (110), C::text2());
        g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (u8 ("lift per band \xc2\xb7 live"), mapHead.withTrimmedLeft (114).withWidth (160), Justification::centredLeft, false);
        {
            auto lg = mapHead.withLeft (mapHead.getRight() - 160);
            g.setColour (Colour (0xff5a5a5a)); g.fillRect (Rectangle<float> (lg.getX(), lg.getCentreY() - 1.5f, 14, 3)); g.setColour (C::text3());
            g.drawText ("input", lg.withTrimmedLeft (18).withWidth (50), Justification::centredLeft, false);
            g.setColour (C::amber()); g.fillRect (Rectangle<float> (lg.getX() + 78, lg.getCentreY() - 1.5f, 14, 3)); g.setColour (C::text3());
            g.drawText ("lifted", lg.withTrimmedLeft (96), Justification::centredLeft, false);
        }
        const float x0 = specArea.getX(), W = specArea.getWidth(), top = specArea.getY(), bot = specArea.getBottom();
        auto xOf = [&] (float hz) { return x0 + W * std::log (hz / 20.0f) / std::log (1000.0f); };
        auto yOf = [&] (float db) { return top + (bot - top) * jlimit (0.0f, 1.0f, -(db + 6.0f) / 84.0f); };
        g.setColour (Colours::white.withAlpha (0.05f));
        g.setFont (FontOptions (UI::fs (9.5f)));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            g.setColour (Colours::white.withAlpha (0.05f)); g.drawVerticalLine ((int) xOf (hz), top, bot);
            g.setColour (Colour (0xff5a5a5a));
            g.drawText (hz >= 1000 ? String ((int) (hz / 1000)) + "k" : String ((int) hz), Rectangle<float> (40, 14).withCentre ({ xOf (hz), axisRow.getCentreY() }), Justification::centred, false);
        }
        if (specStarted)
        {
            auto curve = [&] (const std::array<float, nBins>& s, bool fill) -> Path
            {
                Path p;
                for (int i = 0; i < nBins; ++i)
                {
                    const float hz = 20.0f * std::pow (1000.0f, (float) i / (float) (nBins - 1));
                    const float x = xOf (hz), y = yOf (s[(size_t) i]);
                    if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                if (fill) { p.lineTo (x0 + W, bot); p.lineTo (x0, bot); p.closeSubPath(); }
                return p;
            };
            g.setGradientFill (ColourGradient (C::amber().withAlpha (0.42f), 0, top, C::amber().withAlpha (0.0f), 0, bot, false));
            g.fillPath (curve (specOut, true));
            g.setColour (Colour (0xff2a2a2a).withAlpha (0.8f)); g.fillPath (curve (specIn, true));
            g.setColour (Colour (0xff6a6a6a)); g.strokePath (curve (specIn, false), PathStrokeType (1.5f));
            g.setColour (C::amber().withAlpha (0.25f)); g.strokePath (curve (specOut, false), PathStrokeType (5.0f));
            g.setColour (C::amber()); g.strokePath (curve (specOut, false), PathStrokeType (2.0f));
        }
        // the four bands of Model 1, live
        auto& e = plugin.getEffect();
        const char* names[] = { "Low", "Mid", "High", "Air" };
        const float edges[] = { 20.0f, 100.0f, 4000.0f, 12000.0f, 20000.0f };
        // under their place on the axis, but never narrower than a readable chip; they never overlap
        std::array<Rectangle<float>, 4> rr;
        {
            const float minW = 96.0f, gap = 6.0f;
            const float airX = jmin (xOf (edges[3]) + 2.0f, x0 + W - minW), highX = jmin (xOf (edges[2]) + 2.0f, airX - gap - minW);
            const float midX = jmax (x0 + minW + gap, xOf (edges[1]) + 2.0f);
            rr[0] = { x0, bandRow.getY(), midX - gap - x0, bandRow.getHeight() };
            rr[1] = { midX, bandRow.getY(), highX - gap - midX, bandRow.getHeight() };
            rr[2] = { highX, bandRow.getY(), airX - gap - highX, bandRow.getHeight() };
            rr[3] = { airX, bandRow.getY(), x0 + W - airX, bandRow.getHeight() };
        }
        for (int b = 0; b < 4; ++b)
        {
            auto r = rr[(size_t) b];
            const float v = e.liftNowDb[(size_t) b].load();
            card (g, r, 10.0f, C::win(), b == 3 ? C::amber().withAlpha (0.6f) : C::edge2());
            caps (g, names[b], r.reduced (10, 4).withHeight (14), C::text3(), 9.5f);
            g.setColour (C::gold()); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText (dbText (v) + " dB", r.reduced (10, 4).withTrimmedTop (14), Justification::centredLeft, false);
        }
    }

    void paintKnobs (Graphics& g)
    {
        auto one = [&] (Rectangle<float> r, float frac, const String& value, const String& name, int id)
        {
            card (g, r, 16.0f, C::card(), C::edge().brighter (0.3f * hov (id)));
            const auto kc = Point<float> (r.getCentreX(), r.getY() + 38.0f);
            const float a1 = MathConstants<float>::pi * 1.25f, a2 = MathConstants<float>::pi * 2.75f;
            Path bg; bg.addCentredArc (kc.x, kc.y, 21, 21, 0, a1, a2, true);
            g.setColour (Colour (0xff333333)); g.strokePath (bg, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            Path fg; fg.addCentredArc (kc.x, kc.y, 21, 21, 0, a1, a1 + (a2 - a1) * jlimit (0.001f, 1.0f, frac), true);
            g.setColour (C::amber()); g.strokePath (fg, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (C::edge()); g.fillEllipse (Rectangle<float> (26, 26).withCentre (kc));
            const float a = a1 + (a2 - a1) * frac - MathConstants<float>::halfPi;
            g.setColour (Colours::white);
            g.drawLine ({ kc.x + 4.0f * std::cos (a), kc.y + 4.0f * std::sin (a), kc.x + 10.0f * std::cos (a), kc.y + 10.0f * std::sin (a) }, 2.0f);
            g.setColour (C::text()); g.setFont (FontOptions (UI::fs (15.0f), Font::bold));
            g.drawText (value, Rectangle<float> (r.getX(), r.getY() + 64, r.getWidth(), 20), Justification::centred, false);
            caps (g, name, Rectangle<float> (r.getX(), r.getY() + 84, r.getWidth(), 14), C::text3(), 9.5f, Justification::centred);
        };
        one (levelK, levelS.v, plugin.level->getCurrentValueAsString(), "Level", 21);
        one (dryK, dryS.v, plugin.dry->getCurrentValueAsString(), "Dry", 22);
        one (wetK, wetS.v, plugin.wet->getCurrentValueAsString(), "Wet", 23);
    }

    void paintMatch (Graphics& g)
    {
        const bool on = plugin.matchV.get();
        card (g, matchRow, 14.0f, C::win(), Colour (0xff4a4a4a).brighter (0.25f * hov (30)));
        {
            Path p; const float x = matchRow.getX() + 16.0f, y = matchRow.getCentreY();
            p.startNewSubPath (x, y + 4); p.lineTo (x + 5, y - 1); p.lineTo (x + 9, y + 2); p.lineTo (x + 14, y - 5);
            g.setColour (C::amber()); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        auto tr = matchRow.withTrimmedLeft (46.0f).withTrimmedRight (160.0f);
        g.setColour (C::text()); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText ("Loudness match", tr.withTrimmedBottom (tr.getHeight() * 0.5f), Justification::bottomLeft, false);
        g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText ("hear the glow, not the volume (off = as measured)", tr.withTrimmedTop (tr.getHeight() * 0.5f + 1.0f), Justification::topLeft, false);
        if (on)
        {
            g.setColour (C::gold()); g.setFont (FontOptions (UI::fs (15.0f), Font::bold));
            g.drawText (dbText (plugin.matchDb.load()) + " dB", matchRow.withTrimmedRight (70.0f).withLeft (matchRow.getRight() - 170.0f), Justification::centredRight, false);
        }
        auto sw = Rectangle<float> (34, 20).withCentre ({ matchRow.getRight() - 34.0f, matchRow.getCentreY() });
        g.setColour (C::edge2().interpolatedWith (C::amber(), matchS.v)); g.fillRoundedRectangle (sw, 10.0f);
        g.setColour (C::text2().interpolatedWith (Colours::white, matchS.v));
        g.fillEllipse (Rectangle<float> (14, 14).withCentre ({ sw.getX() + 10.0f + 14.0f * matchS.v, sw.getCentreY() }));
    }

    void updateSpectra()
    {
        const int N = MaxGlowPlugin::scopeSize, pos = plugin.scopePos.load (std::memory_order_acquire);
        const float d = plugin.dry->getCurrentValue(), dg = d * d;
        std::vector<float> a ((size_t) fftSize * 2, 0.0f), b ((size_t) fftSize * 2, 0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const int k = (pos - fftSize + i + N) % N;
            const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) fftSize);
            a[(size_t) i] = plugin.scopeIn[(size_t) k] * w;
            b[(size_t) i] = (plugin.scopeIn[(size_t) k] * dg + plugin.scopeFx[(size_t) k]) * w;
        }
        fft.performFrequencyOnlyForwardTransform (a.data()); fft.performFrequencyOnlyForwardTransform (b.data());
        const double sr = jmax (8000.0, plugin.getSampleRate());
        for (int i = 0; i < nBins; ++i)
        {
            const float f0 = 20.0f * std::pow (1000.0f, ((float) i - 0.5f) / (float) (nBins - 1)), f1 = 20.0f * std::pow (1000.0f, ((float) i + 0.5f) / (float) (nBins - 1));
            const int k0 = jlimit (1, fftSize / 2 - 1, (int) (f0 / sr * fftSize)), k1 = jlimit (k0 + 1, fftSize / 2, (int) (f1 / sr * fftSize) + 1);
            double pa = 0, pb = 0;
            for (int k = k0; k < k1; ++k) { pa += (double) a[(size_t) k] * a[(size_t) k]; pb += (double) b[(size_t) k] * b[(size_t) k]; }
            const float da = 10.0f * (float) std::log10 (pa / (k1 - k0) + 1e-20) - 60.0f + 4.5f * std::log2 (jmax (20.0f, f0) / 1000.0f);
            const float dbb = 10.0f * (float) std::log10 (pb / (k1 - k0) + 1e-20) - 60.0f + 4.5f * std::log2 (jmax (20.0f, f0) / 1000.0f);
            auto ease = [&] (float& v, float target) { v = specStarted ? (target > v ? v + 0.45f * (target - v) : v + 0.15f * (target - v)) : target; };
            ease (specIn[(size_t) i], jmax (-90.0f, da)); ease (specOut[(size_t) i], jmax (-90.0f, dbb));
        }
        specStarted = true;
    }

    void timerCallback() override
    {
        t += 1.0 / 30.0;
        ringS.step (plugin.compression->getCurrentNormalisedValue(), 0.3f);
        levelS.step (plugin.level->getCurrentNormalisedValue(), 0.3f);
        dryS.step (plugin.dry->getCurrentNormalisedValue(), 0.3f);
        wetS.step (plugin.wet->getCurrentNormalisedValue(), 0.3f);
        glowS.step (jlimit (0.0f, 1.0f, liftNow() / 12.0f), 0.12f);
        matchS.step (plugin.matchV.get() ? 1.0f : 0.0f, 0.3f);
        vocalS.step (plugin.vocalV.get() ? 1.0f : 0.0f, 0.3f);
        modelS.step ((float) plugin.modelV.get(), 0.3f);
        const std::pair<int, Rectangle<float>> hv[] = { { 1, prevB }, { 2, nextB }, { 3, presetB }, { 5, abB }, { 6, undoB }, { 7, redoB }, { 8, powerB }, { 9, vocalB },
                                                        { 20, orbArea }, { 21, levelK }, { 22, dryK }, { 23, wetK }, { 30, matchRow } };
        for (auto& [id, r] : hv)
        {
            const bool in = id == 20 ? mousePos.getDistanceFrom (r.getCentre()) < r.getWidth() * 0.5f : r.contains (mousePos);
            hovers[id].step (in ? 1.0f : 0.0f, 0.3f);
        }
        updateSpectra();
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
