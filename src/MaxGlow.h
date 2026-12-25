#pragma once
// Max Glow (built-in plug-in): lifts the quiet detail already in the sound. Its knobs are the reference's (Gem Dopamine,
// measured in the Plugin Lab, every knob across its range on a fresh instance) carried over 1 to 1:
//   Model 1 / 2, Vocal, Compression, Level (-15 .. +15 dB on the effect), Dry, Wet (both square law)
//   output = Dry^2 x input + Wet^2 x Level x effect   (measured: exact to -146 .. -152 dB)
// The effect: model 361 at Compression 0.4 is maxdsp::Dop361 (four bands, fitted 2026-11-08); elsewhere it is still
// maxdsp::Enhancer with its older null-test profile (Enhancer::referenceProfile), the two faded within +-0.15.
// The whole output is 32 samples late and reports that latency, as the reference does.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "maxdsp/Enhancer.h"
#include "maxdsp/Dop361.h"

class MaxGlowPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Glow"; }
    static const char* xmlTypeName;

    MaxGlowPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();

        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, float def, std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            // (2026-12-26, plugins-14) typed as shown: "+3 dB", "50 %"
            const bool dB = toS (0.5f).contains ("dB");
            p = addParam (id, name, { 0.0f, 1.0f }, toS, [dB] (const String& s) { return dB ? MaxType::number (s) / 30.0f + 0.5f : MaxType::percent (s); });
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
        d361.prepare (sr, maxdsp::Dop361::fitDefault());
        lastKey = {};
        wetBuf.setSize (2, jmax (512, info.blockSizeSamples), false, false, true);
        newBuf.setSize (2, jmax (512, info.blockSizeSamples), false, false, true);
        inPow = outPow = 0; clearDelay(); fresh = true;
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
        if (std::abs (rate - sr) > 0.5 || wetBuf.getNumSamples() == 0) { sr = rate; effect.prepare (sr); d361.prepare (sr, maxdsp::Dop361::fitDefault()); lastKey = {}; wetBuf.setSize (2, 512); newBuf.setSize (2, 512); inPow = outPow = 0; clearDelay(); }
        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i));
    }
    // (2026-12-26, plugins-39) Compression glides (20 ms) in short pieces while it moves; it stepped per block
    void processRange (AudioBuffer<float>& buf, int start, int n)
    {
        const float to = compression->getCurrentValue();
        if (fresh) compNow = to;
        while (n > 0 && std::abs (to - compNow) > 1.0e-4f)
        {
            const int k = jmin (32, n);
            compNow += (to - compNow) * (float) (1.0 - std::exp (-k / (0.02 * sr)));
            processPiece (buf, start, k); start += k; n -= k;
        }
        if (n > 0) { compNow = to; processPiece (buf, start, n); }
    }
    void processPiece (AudioBuffer<float>& buf, int start, int n)
    {
        struct { int bufferStartSample; } rc { start };
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0 || n <= 0) return;
        // the effect's inner settings follow Model / Vocal / Compression (recomputed when one moves)
        const Key k { modelV.get(), vocalV.get(), compNow };
        if (! (k == lastKey)) { effect.set (maxdsp::Enhancer::referenceProfile (k.model, k.vocal, k.comp)); lastKey = k; }
        // model 361: the new four-band model (fitted 2026-11-08) where it was fitted - Compression 0.4 - faded into the
        // older fit within +-0.15 of it, so the knob stays smooth until the other settings are fitted too. Each engine
        // runs only while it is heard.
        const bool m361 = k.model == 0 && ! k.vocal;
        const float wWas = fresh ? -1.0f : newWas;
        const float wNew = m361 ? jmax (0.0f, 1.0f - std::abs ((float) k.comp - 0.4f) / 0.15f) : 0.0f;
        if (wetBuf.getNumSamples() < n) wetBuf.setSize (2, n, false, false, true);
        if (newBuf.getNumSamples() < n) newBuf.setSize (2, n, false, false, true);
        for (int c = 0; c < nch; ++c) wetBuf.copyFrom (c, 0, buf, c, rc.bufferStartSample, n);
        const float from = wWas < 0.0f ? wNew : wWas; newWas = wNew;
        if (wNew < 1.0f || from < 1.0f)
        {
            float* ch[2] = { wetBuf.getWritePointer (0), nch > 1 ? wetBuf.getWritePointer (1) : nullptr };
            effect.process (ch, nch, n);
        }
        if (wNew > 0.0f || from > 0.0f)
        {
            for (int c = 0; c < nch; ++c) newBuf.copyFrom (c, 0, buf, c, rc.bufferStartSample, n);
            float* nc[2] = { newBuf.getWritePointer (0), nch > 1 ? newBuf.getWritePointer (1) : nullptr };
            d361.process (nc, nch, n);
            for (int c = 0; c < nch; ++c)
            {
                wetBuf.applyGainRamp (c, 0, n, 1.0f - from, 1.0f - wNew);
                wetBuf.addFromWithRamp (c, 0, newBuf.getReadPointer (c), n, from, wNew);
            }
        }
        const float d = dry->getCurrentValue(), w = wet->getCurrentValue();
        const float dgTo = d * d, wgTo = w * w * Decibels::decibelsToGain (30.0f * (level->getCurrentValue() - 0.5f));
        if (std::exchange (fresh, false)) { dg = dgTo; wg = wgTo; }
        const float glide = (float) (1.0 - std::exp (-1.0 / (0.02 * sr)));
        const bool match = matchV.get();
        const double agK = std::exp (-1.0 / (3.0 * sr)), vuK = std::exp (-1.0 / (0.05 * sr));
        float pkIn = 0, pkOut = 0, g = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            dg += (dgTo - dg) * glide; wg += (wgTo - wg) * glide;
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
                vuMs += (double) y * y / nch;
            }
            vuPow = vuMs + vuK * (vuPow - vuMs); vuMs = 0;
            pushScope (in0, wg * wetBuf.getSample (0, i) * g);
        }
        matchDb = (float) Decibels::gainToDecibels (g);
        // the lift shown: how much louder the output is than the input right now (Dry / Wet / Level included)
        liftShown = inPow > 1e-9 ? (float) jlimit (0.0, 24.0, 10.0 * std::log10 ((outPow + 1e-12) / inPow)) : 0.0f;
        inMeter = jmax (pkIn, inMeter.load() * 0.9f); outMeter = jmax (pkOut, outMeter.load() * 0.9f);
        outRmsDb = (float) (10.0 * std::log10 (vuPow + 1.0e-12));
        outPeakHeld = jmax (outPeakHeld.load(), pkOut);     // the window takes it (and sets it back to 0)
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
        MaxUndo::begin (*this, String ("Max Glow Preset: ") + p.name);
        modelV = p.model; vocalV = p.vocal; matchV = false;           // (2026-12-26, plugins-21: a preset is the whole sound)
        compression->setParameter (p.comp, sendNotification); level->setParameter (p.level, sendNotification);
        dry->setParameter (p.dry, sendNotification); wet->setParameter (p.wet, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr compression, level, dry, wet;
    CachedValue<float> compressionV, levelV, dryV, wetV;
    CachedValue<int> modelV;
    CachedValue<bool> vocalV, matchV;
    maxdsp::Enhancer& getEffect() { return effect; }
    std::atomic<float> liftShown { 0 };
    std::atomic<float> inMeter { 0 }, outMeter { 0 }, matchDb { 0 };
    std::atomic<float> outRmsDb { -120.0f }, outPeakHeld { 0.0f };      // the VU: output RMS (50 ms) and the peak since last read
    double getSampleRate() const { return sr; }

    // the scope for the window: the input and the effect path (as it is mixed in), 8192 samples each
    static constexpr int scopeSize = 8192;
    std::array<float, scopeSize> scopeIn {}, scopeFx {};
    std::atomic<int> scopePos { 0 };

private:
    struct Key { int model = -1; bool vocal = false; float comp = -1; bool operator== (const Key& o) const { return model == o.model && vocal == o.vocal && comp == o.comp; } };
    maxdsp::Enhancer effect;
    maxdsp::Dop361 d361;
    AudioBuffer<float> newBuf;
    static constexpr int refDelay = 32;
    std::array<std::array<float, refDelay>, 2> dline {};
    std::array<int, 2> dpos {};
    void clearDelay() { for (auto& d : dline) d.fill (0.0f); dpos = {}; }
    float delayed (int c, float v) { auto& d = dline[(size_t) c]; int& p = dpos[(size_t) c]; const float o = d[(size_t) p]; d[(size_t) p] = v; p = (p + 1) % refDelay; return o; }
    AudioBuffer<float> wetBuf;
    float compNow = 0.4f, newWas = 1.0f, dg = 1.0f, wg = 0.25f; bool fresh = true;
    Key lastKey;
    double sr = 44100.0, inPow = 0, outPow = 0, vuPow = 0, vuMs = 0;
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
// The Max Glow window (design/maxglow_fresh.png, approved 2026-11-08 13:14): a night-glass display on top - the name,
// the model keys (361 rose, 180 blue: the model's colour runs through the window), an output VU on an arc (RMS lights
// the ticks, red from -6 dBFS, a white tick for the peak), the lift - and a frosted light deck below with soft white
// knobs in value rings: Dry, Wet (big), Comp (361 only, as on the reference), Level; Power and Auto gain (loudness
// match: the output follows the input's loudness) as round keys. Vocal mode is in the right-click menu.
class MaxGlowEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGlowEditor (MaxGlowPlugin& p) : plugin (p)
    {
        setSize (720, 456);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    Colour accent() const { return plugin.modelV.get() != 0 ? Colour (0xff2f6bff) : Colour (0xffff2d74); }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        const bool m180 = plugin.modelV.get() != 0;
        const Colour col = accent();
        if (back.isNull() || backModel != (int) m180) { back = buildBack (m180); backModel = (int) m180; }
        g.drawImage (back, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);

        // the top bar (the same keys as on our other plug-ins)
        const Colour barText (0xffe8e8ec), barDim (0xff8a8b93);
        lamp (g, powerC, col, plugin.isEnabled(), 3.6f);           // (2026-12-26, design-37: top right, not red)
        g.setFont (FontOptions (12.0f)); g.setColour (prevR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
        g.setColour (nextR.contains (mousePos) ? barText : barDim);
        g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
        g.setColour (Colour (0xff202127).brighter (presetR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 4);
        g.setFont (FontOptions (11.0f)); g.setColour (barText);
        g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()), presetR.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
        const bool slotB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
        for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", ! slotB }, { bR, "B", slotB } })
        {
            g.setColour (on ? Colour (0xff34353d) : Colour (0xff202127)); g.fillRoundedRectangle (r, 3);
            g.setFont (FontOptions (11.0f, Font::bold)); g.setColour (on ? Colours::white : barDim);
            g.drawText (t, r, Justification::centred, false);
        }
        g.setFont (FontOptions (12.0f)); g.setColour (MaxUndo::ink (plugin, false, undoR.contains (mousePos)));
        g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
        g.setColour (MaxUndo::ink (plugin, true, redoR.contains (mousePos)));
        g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);

        // the display's halo, in the model's colour
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (display.toNearestInt());
            ColourGradient halo (col.withAlpha (0.28f), meterC.x, display.getBottom() + 30, col.withAlpha (0.0f), meterC.x + 190, display.getBottom() + 30, true);
            g.setGradientFill (halo); g.fillRect (display);
        }
        // the model keys
        auto key = [&] (Rectangle<float> r, const char* t, bool on, Colour c)
        {
            const float rad = r.getHeight() * 0.5f, hv = r.contains (mousePos) ? 1.0f : 0.0f;
            if (on)
            {
                for (int k = 4; k >= 1; --k) { g.setColour (c.withAlpha (0.05f)); g.fillRoundedRectangle (r.expanded (2.0f * k), rad + 2.0f * k); }
                g.setColour (c.withAlpha (0.28f)); g.fillRoundedRectangle (r, rad);
            }
            g.setColour (on ? c : Colour (0xff2a3058).brighter (0.4f * hv)); g.drawRoundedRectangle (r.reduced (0.75f), rad, 1.2f);
            g.setFont (font (10.0f, true, 0.18f)); g.setColour (on ? Colours::white : Colour (0xff7c84ad));
            g.drawText (t, r, Justification::centred, false);
        };
        key (key361, "361", ! m180, Colour (0xffff2d74));
        key (key180, "180", m180, Colour (0xff2f6bff));

        paintMeter (g, col);

        // the lift (or, with Auto gain on, the gain it sets)
        {
            const bool autoOn = plugin.matchV.get();
            const float v = autoOn ? autoS.v : liftS.v;
            g.setFont (FontOptions (34.0f).withStyle ("Light")); g.setColour (Colours::white);
            g.drawText ((v >= 0 ? "+" : u8 ("\xe2\x88\x92")) + String (std::abs (v), 1), liftR, Justification::centredRight, false);
            g.setFont (font (8.5f, false, 0.3f)); g.setColour (autoOn ? col.brighter (0.4f) : Colour (0xff8b93bd));
            g.drawText (autoOn ? u8 ("AUTO \xc2\xb7 dB") : u8 ("LIFT \xc2\xb7 dB"), liftR.translated (0, 30).withHeight (12), Justification::centredRight, false);
            if (plugin.vocalV.get())
            {
                g.setColour (Colour (0xff8b93bd));
                g.drawText ("VOCAL", liftR.translated (0, 44).withHeight (12), Justification::centredRight, false);
            }
        }

        // the knobs
        for (auto& k : knobs()) paintKnob (g, k, col);

        // Power and Auto gain: round white keys
        roundKey (g, powerKey, plugin.isEnabled(), col, true);
        roundKey (g, autoKey, plugin.matchV.get(), col, false);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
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
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (aR.contains (pos) || bR.contains (pos))
        {
            if (bR.contains (pos) != ((int) plugin.state.getProperty ("abSlot", 0) == 1)) switchAB();
            repaint(); return;
        }
        if (undoR.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 12 || pos.getDistanceFrom (powerKey) < keyR + 4) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (pos.getDistanceFrom (autoKey) < keyR + 4)
        {
            MaxUndo::begin (plugin, "Max Glow Auto Gain");
            plugin.matchV = ! plugin.matchV.get(); repaint(); return;
        }
        if (key361.expanded (4).contains (pos)) { MaxUndo::begin (plugin, "Max Glow Model"); plugin.modelV = 0; repaint(); return; }
        if (key180.expanded (4).contains (pos)) { MaxUndo::begin (plugin, "Max Glow Model"); plugin.modelV = 1; repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            if (e.mods.isCommandDown()) { MaxType::open (*this, plugin, p, pos, "Max Glow " + p->getParameterName()); return; }
            MaxUndo::begin (plugin, "Max Glow");
            drag.p = p; drag.startY = pos.y; drag.start = p->getCurrentNormalisedValue();
            p->parameterChangeGestureBegin();
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        if (e.mods.isShiftDown() != drag.fine) { drag.fine = ! drag.fine; drag.start = drag.p->getCurrentNormalisedValue(); drag.startY = e.position.y; }   // (no jump when Shift changes)
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.start + (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f)), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag.p != nullptr) drag.p->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* p = paramAt (e.position))
        {
            MaxUndo::begin (plugin, "Max Glow Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position))
            MaxWheel::step (plugin, p, "Max Glow " + p->getParameterName()),
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f)), sendNotification);
    }

private:
    MaxGlowPlugin& plugin;
    Image back; int backModel = -1;
    Point<float> mousePos { -100, -100 };
    MaxLook::Smooth liftS, autoS;
    float rmsDb = -120.0f, peakDb = -120.0f; double peakAt = 0;
    const Point<float> powerC { 700, 15 };
    const Rectangle<float> prevR { 40, 5, 16, 20 }, nextR { 56, 5, 16, 20 }, presetR { 74, 5, 210, 20 }, aR { 294, 5, 22, 20 }, bR { 320, 5, 22, 20 },
                           undoR { 354, 5, 20, 20 }, redoR { 376, 5, 20, 20 };
    const Rectangle<float> display { 0, 30, 720, 196 }, deck { 0, 226, 720, 230 };
    const Rectangle<float> key361 { 24, 110, 54, 22 }, key180 { 24, 140, 54, 22 }, plateR { 240, 42, 240, 40 }, liftR { 556, 98, 140, 34 };
    const Point<float> meterC { 360, 292 };
    static constexpr float meterR = 140.0f, meterA = 55.0f;
    const Point<float> powerKey { 54, 404 }, autoKey { 666, 404 };
    static constexpr float keyR = 19.0f;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; bool fine = false; } drag; MaxUndo::Watch undoWatch;
    struct K { Point<float> c; float r; te::AutomatableParameter* p; const char* name; String lo, hi; };

    // Dry, Wet, Comp, Level in 361; Dry, Wet, Level in 180 (as on the reference)
    std::vector<K> knobs() const
    {
        const float y = 334;
        if (plugin.modelV.get() != 0)
            return { { { 205, y }, 40, plugin.dry.get(), "DRY", "0", "100" }, { { 360, y }, 56, plugin.wet.get(), "WET", "0", "100" },
                     { { 515, y }, 40, plugin.level.get(), "LEVEL", MaxHW::u8 ("\xe2\x88\x92" "15"), "+15" } };
        return { { { 172, y }, 38, plugin.dry.get(), "DRY", "0", "100" }, { { 306, y }, 54, plugin.wet.get(), "WET", "0", "100" },
                 { { 440, y }, 38, plugin.compression.get(), "COMP", "0", "100" }, { { 560, y }, 38, plugin.level.get(), "LEVEL", MaxHW::u8 ("\xe2\x88\x92" "15"), "+15" } };
    }
    te::AutomatableParameter* paramAt (Point<float> p) const
    {
        for (auto& k : knobs()) if (p.getDistanceFrom (k.c) < k.r + 8) return k.p;
        return nullptr;
    }
    String knobText (const K& k) const
    {
        const float v = k.p->getCurrentValue();
        if (k.p == plugin.level.get())
        {
            const float d = 30.0f * (v - 0.5f);
            return std::abs (d) < 0.05f ? String ("0.0") : (d > 0 ? "+" : MaxHW::u8 ("\xe2\x88\x92")) + String (std::abs (d), 1);
        }
        return String (roundToInt (v * 100.0f));
    }

    // the meter: 0..1 along the arc for a level in dBFS (more room near the top of the scale)
    static float meterPos (float db)
    {
        static const float marks[] = { -60, -36, -24, -18, -12, -6, -3, 0 };
        if (db <= marks[0]) return 0.0f;
        for (int i = 0; i + 1 < 8; ++i)
            if (db <= marks[i + 1]) return ((float) i + (db - marks[i]) / (marks[i + 1] - marks[i])) / 7.0f;
        return 1.0f;
    }
    Point<float> arcPoint (float f, float r) const
    {
        const float a = degreesToRadians (-meterA + 2.0f * meterA * f);
        return { meterC.x + r * std::sin (a), meterC.y - r * std::cos (a) };
    }
    static constexpr int meterTicks = 84;
    void paintMeter (Graphics& g, Colour col)
    {
        const float fr = meterPos (rmsDb), fp = meterPos (peakDb), hotFrom = meterPos (-6.0f);
        const Colour hot (0xffff2a3d);
        for (int i = 0; i <= meterTicks; ++i)
        {
            const float f = (float) i / meterTicks;
            if (f > fr || rmsDb < -60.0f) break;
            const auto c = f > hotFrom ? hot : col;
            const auto a = arcPoint (f, meterR - 9), b = arcPoint (f, meterR + (i % 6 == 0 ? 4.0f : 0.0f));
            g.setColour (c.withAlpha (0.25f)); g.drawLine ({ a, b }, 5.0f);
            g.setColour (c); g.drawLine ({ a, b }, 2.2f);
        }
        if (peakDb > -60.0f)
        {
            const auto a = arcPoint (fp, meterR - 14), b = arcPoint (fp, meterR + 7);
            g.setColour (Colours::white.withAlpha (0.3f)); g.drawLine ({ a, b }, 5.0f);
            g.setColour (Colours::white); g.drawLine ({ a, b }, 2.4f);
        }
    }

    void paintKnob (Graphics& g, const K& k, Colour col)
    {
        const float v = k.p->getCurrentNormalisedValue();
        const float R = k.r + 9.0f;
        const float a0 = degreesToRadians (-135.0f), a1 = degreesToRadians (135.0f), av = a0 + (a1 - a0) * v;
        Path track; track.addCentredArc (k.c.x, k.c.y, R, R, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff7882aa).withAlpha (0.22f)); g.strokePath (track, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        if (v > 0.002f)
        {
            Path val; val.addCentredArc (k.c.x, k.c.y, R, R, 0.0f, a0, av, true);
            g.setColour (col.withAlpha (0.25f)); g.strokePath (val, PathStrokeType (7.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (col); g.strokePath (val, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const auto& cap = whiteKnob (k.r);
        const float side = (float) cap.getWidth() / MaxHW::imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (k.c), RectanglePlacement::stretchToFit);
        // the pointer: a short accent line near the rim
        const Point<float> p0 (k.c.x + k.r * 0.62f * std::sin (av), k.c.y - k.r * 0.62f * std::cos (av)),
                           p1 (k.c.x + k.r * 0.84f * std::sin (av), k.c.y - k.r * 0.84f * std::cos (av));
        g.setColour (col.withAlpha (0.3f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (col); g.drawLine ({ p0, p1 }, 3.0f);
        // the value and the name on the cap
        const bool big = k.r > 50;
        g.setColour (Colour (0xff4b5170));
        g.setFont (FontOptions (big ? 34.0f : 24.0f).withStyle ("Light"));
        g.drawText (knobText (k), Rectangle<float> (k.r * 2, big ? 36.0f : 26.0f).withCentre (k.c.translated (0, -5)), Justification::centred, false);
        g.setFont (MaxHW::font (8.0f, true, 0.3f)); g.setColour (Colour (0xff8a90ad));
        g.drawText (k.name, Rectangle<float> (k.r * 2, 10).withCentre (k.c.translated (0, big ? 22.0f : 17.0f)), Justification::centred, false);
    }

    void roundKey (Graphics& g, Point<float> c, bool on, Colour col, bool power)
    {
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.06f)); g.fillEllipse (Rectangle<float> (2 * keyR + 4.0f * k, 2 * keyR + 4.0f * k).withCentre (c)); }
        const auto& cap = whiteKnob (keyR);
        const float side = (float) cap.getWidth() / MaxHW::imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (c), RectanglePlacement::stretchToFit);
        const Colour ink = on ? col : Colour (0xffa3a9c2);
        if (power)
        {
            Path p; p.addCentredArc (c.x, c.y, 7.0f, 7.0f, 0.0f, degreesToRadians (35.0f), degreesToRadians (325.0f), true);
            g.setColour (ink); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            g.drawLine (c.x, c.y - 9.0f, c.x, c.y - 2.0f, 1.8f);
        }
        else
        {
            g.setColour (ink); g.setFont (MaxHW::font (9.5f, true, 0.06f));
            g.drawText ("A", Rectangle<float> (2 * keyR, 2 * keyR).withCentre (c), Justification::centred, false);
            // two small arcs: the level kept in step
            Path p; p.addCentredArc (c.x, c.y, 11.0f, 11.0f, 0.0f, degreesToRadians (-60.0f), degreesToRadians (-20.0f), true);
            p.addCentredArc (c.x, c.y, 11.0f, 11.0f, 0.0f, degreesToRadians (120.0f), degreesToRadians (160.0f), true);
            g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    }

    void showMenu()
    {
        PopupMenu m;
        m.addSectionHeader ("Max Glow");
        m.addItem ("Vocal mode", true, plugin.vocalV.get(), [this] { MaxUndo::begin (plugin, "Max Glow Vocal"); plugin.vocalV = ! plugin.vocalV.get(); repaint(); });
        m.addItem ("Auto gain (output as loud as the input)", true, plugin.matchV.get(), [this] { MaxUndo::begin (plugin, "Max Glow Auto Gain"); plugin.matchV = ! plugin.matchV.get(); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    // the static window: the bar, the night display with its printing and the meter's unlit ticks, the frosted deck
    Image buildBack (bool m180) const
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        // the bar
        g.setColour (Colour (0xff16171b)); g.fillRect (0, 0, W, 30);
        g.setColour (Colour (0xff0a0a0c)); g.fillRect (0, 29, W, 1);
        // the display: night glass, a little lighter towards the meter
        {
            ColourGradient bg (Colour (0xff1b2350), meterC.x, display.getBottom() + 40, Colour (0xff05060c), meterC.x, display.getY() - 120, true);
            bg.addColour (0.45, Colour (0xff0b0f22));
            g.setGradientFill (bg); g.fillRect (display);
            grain (g, display, 0.02f, 23);
        }
        g.setColour (Colour (0xfff2f4ff)); g.setFont (FontOptions (15.0f).withStyle ("Light"));
        {
            // the name, widely spaced
            const String name ("M A X   G L O W");
            g.setFont (font (15.0f, false, 0.55f));
            g.drawText (name, Rectangle<float> (0, display.getY() + 14, (float) W, 20), Justification::centred, false);
        }
        g.setFont (font (8.5f, true, 0.45f)); g.setColour (Colour (0xff7f88b4));
        g.drawText ("VOCAL ENHANCER", Rectangle<float> (0, display.getY() + 38, (float) W, 12), Justification::centred, false);
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff555d86));
        g.drawText ("MODEL", Rectangle<float> (key361.getX(), key180.getBottom() + 8, key361.getWidth(), 10), Justification::centred, false);
        // the meter: unlit ticks (the red zone from -6 dBFS), the scale, its caption
        const float hotFrom = meterPos (-6.0f);
        for (int i = 0; i <= meterTicks; ++i)
        {
            const float f = (float) i / meterTicks;
            const auto a = arcPoint (f, meterR - 9), b = arcPoint (f, meterR + (i % 6 == 0 ? 4.0f : 0.0f));
            g.setColour (f > hotFrom ? Colour (0xffff2a3d).withAlpha (0.28f) : Colour (0xffa0afeb).withAlpha (0.22f));
            g.drawLine ({ a, b }, 1.6f);
        }
        g.setFont (FontOptions (9.0f));
        for (float m : { -60.0f, -36.0f, -24.0f, -18.0f, -12.0f, -6.0f, -3.0f, 0.0f })
        {
            const auto p = arcPoint (meterPos (m), meterR + 15);
            g.setColour (m >= -6.0f ? Colour (0xffff6b7a) : Colour (0xff7f88b4));
            g.drawText (m == 0.0f ? String ("0") : u8 ("\xe2\x88\x92") + String ((int) -m), Rectangle<float> (30, 12).withCentre (p), Justification::centred, false);
        }
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff5d6690));
        g.drawText (u8 ("OUTPUT \xc2\xb7 dBFS"), Rectangle<float> (0, meterC.y - meterR + 38, (float) W, 10), Justification::centred, false);
        // the deck: frosted, lighter at the top, a fine diagonal grain
        {
            g.setGradientFill (ColourGradient (Colour (0xffe8ebf5), 0, deck.getY(), Colour (0xffd9deee), 0, deck.getBottom(), false));
            g.fillRect (deck);
            ColourGradient sheen (Colours::white.withAlpha (0.7f), deck.getCentreX(), deck.getY(), Colours::white.withAlpha (0.0f), deck.getCentreX() + 300, deck.getY(), true);
            g.setGradientFill (sheen); g.fillRect (deck);
            g.setColour (Colour (0xff7882aa).withAlpha (0.035f));
            for (float x = -deck.getHeight(); x < deck.getWidth(); x += 3.0f)
                g.drawLine (x, deck.getBottom(), x + deck.getHeight(), deck.getY(), 1.0f);
            g.setColour (Colours::white.withAlpha (0.6f)); g.fillRect (deck.withHeight (1));
        }
        // the scale ends under each knob, the key captions
        g.setFont (FontOptions (9.0f)); g.setColour (Colour (0xff8f95b2));
        for (auto& k : knobs())
        {
            const float yy = k.c.y + k.r + 8;
            g.drawText (k.lo, Rectangle<float> (40, 12).withCentre ({ k.c.x - k.r * 0.85f, yy }), Justification::centred, false);
            g.drawText (k.hi, Rectangle<float> (40, 12).withCentre ({ k.c.x + k.r * 0.85f, yy }), Justification::centred, false);
        }
        g.setFont (font (8.0f, true, 0.3f)); g.setColour (Colour (0xff7d84a3));
        g.drawText ("POWER", Rectangle<float> (80, 10).withCentre (powerKey.translated (0, -keyR - 14)), Justification::centred, false);
        g.drawText ("AUTO GAIN", Rectangle<float> (80, 10).withCentre (autoKey.translated (0, -keyR - 14)), Justification::centred, false);
        return img;
    }
    // a soft white knob cap with its shadow (cached by size)
    static const Image& whiteKnob (float R)
    {
        using namespace MaxHW;
        static std::map<int, Image> cache;
        auto it = cache.find (roundToInt (R * 10));
        if (it != cache.end()) return it->second;
        const float pad = R * 0.6f + 8.0f, side = 2 * (R + pad);
        Image img (Image::ARGB, (int) std::ceil (side * imgScale), (int) std::ceil (side * imgScale), true);
        {
            Graphics g (img); g.addTransform (AffineTransform::scale (imgScale));
            const Point<float> c (side * 0.5f, side * 0.5f);
            for (int k = 8; k >= 1; --k)
            {
                // a wide soft shadow, cool grey-blue (the deck's light), offset down
                g.setColour (Colour (0xff3c4678).withAlpha (0.035f));
                g.fillEllipse (Rectangle<float> (2 * R + 2.5f * k, 2 * R + 2.5f * k).withCentre (c.translated (0, R * 0.22f + k * 0.8f)));
            }
            ColourGradient cap (Colours::white, c.x - R * 0.24f, c.y - R * 0.4f, Colour (0xffdde2f0), c.x + R * 0.5f, c.y + R, true);
            cap.addColour (0.45, Colour (0xfff4f6fc));
            g.setGradientFill (cap); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
            g.setColour (Colour (0xff7882b4).withAlpha (0.18f)); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
            g.setColour (Colours::white.withAlpha (0.9f)); g.drawEllipse (Rectangle<float> (2 * R - 3, 2 * R - 3).withCentre (c.translated (0, -0.5f)), 0.8f);
        }
        return cache.emplace (roundToInt (R * 10), img).first->second;
    }
    void switchAB() { MaxAB::switchTo (plugin, (int) plugin.state.getProperty ("abSlot", 0) == 0 ? 1 : 0); }
    void timerCallback() override
    {
        bool meter = false;
        // VU ballistics: the RMS rises and falls over ~300 ms, the peak holds 1 s then falls 20 dB/s
        const float rIn = plugin.isEnabled() ? plugin.outRmsDb.load() : -120.0f;
        const float pk = plugin.outPeakHeld.exchange (0.0f);
        const float pIn = pk > 1.0e-6f && plugin.isEnabled() ? 20.0f * std::log10 (pk) : -120.0f;
        const float newRms = rmsDb + (jmax (-120.0f, rIn) - rmsDb) * 0.12f;
        if (std::abs (newRms - rmsDb) > 0.05f) { rmsDb = newRms; meter = true; }
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        if (pIn >= peakDb) { if (pIn > peakDb + 0.05f) meter = true; peakDb = pIn; peakAt = now; }
        else if (now - peakAt > 1.0 && peakDb > -120.0f) { peakDb = jmax (-120.0f, peakDb - 20.0f / 30.0f); meter = true; }
        if (liftS.step (plugin.isEnabled() ? plugin.liftShown.load() : 0.0f, 0.25f)) meter = true;
        if (autoS.step (plugin.isEnabled() ? plugin.matchDb.load() : 0.0f, 0.25f)) meter = true;
        if (meter) repaint (display.toNearestInt());
        // anything else changed (automation, undo, a preset): repaint the whole window
        const float sig = (float) plugin.modelV.get() * 1000.0f + plugin.dry->getCurrentNormalisedValue() + plugin.wet->getCurrentNormalisedValue() * 3.0f
                        + plugin.compression->getCurrentNormalisedValue() * 7.0f + plugin.level->getCurrentNormalisedValue() * 13.0f
                        + (plugin.vocalV.get() ? 100.0f : 0.0f) + (plugin.matchV.get() ? 200.0f : 0.0f) + (plugin.isEnabled() ? 400.0f : 0.0f);
        const float mark = MaxPresets::changed (plugin) ? 0.5f : 0.0f;
        if (undoWatch.moved (plugin) || sig + mark * 1.0e4f != lastSig) { lastSig = sig + mark * 1.0e4f; repaint(); }
    }
    float lastSig = -1;
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGlowPlugin::createEditor() { return std::make_unique<MaxGlowEditor> (*this); }
