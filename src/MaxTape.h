#pragma once
// Max Tape (built-in plug-in): a tape machine fitted 1 to 1 to Plugin Lab measurements of a reference tape plug-in -
// every switch combination (TAPE Modern / Vintage, SPEED 15 / 30 ips, MACHINE 1/2" 2T / 2" 16T, BIAS Low / Normal /
// High) at three input levels; INPUT is the reference's pre-gain, OUTPUT its clean post-gain (both measured).
// Ours on top (not on the reference): WOW (0 - 200 %, 100 % = the measured wow / flutter), MIX, HISS ON.
// DSP: maxdsp::Tape (tools/tapefit, docs in maxdsp/include/maxdsp/Tape.h). Latency 166 samples at 48 kHz, reported.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "maxdsp/Tape.h"

class MaxTapePlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Tape"; }
    static const char* xmlTypeName;

    MaxTapePlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();

        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, float def, std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            // (2026-12-26, plugins-14) typed as shown: "-6 dB", "50 %", wow up to 200 %
            const bool dB = toS (0.5f).contains ("dB"); const float full = String (id) == "wow" ? 2.0f : 1.0f;
            p = addParam (id, name, { 0.0f, 1.0f }, toS, [dB, full] (const String& s) { return dB ? (MaxType::number (s) + 18.0f) / 36.0f : MaxType::percent (s) / full; });
            p->attachToCurrentValue (v);
        };
        auto dbText = [] (float v) { const float d = 36.0f * v - 18.0f; return (d >= 0 ? "+" : "") + String (d, 1) + " dB"; };
        add (input, inputV, "input", "Input", 0.5f, dbText);
        add (output, outputV, "output", "Output", 0.5f, dbText);
        add (wow, wowV, "wow", "Wow / Flutter", 0.5f, [] (float v) { return String (roundToInt (v * 200.0f)) + " %"; });
        add (mix, mixV, "mix", "Mix", 1.0f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        tapeV.referTo (state, "tape", um, 0);
        speedV.referTo (state, "speed", um, 1);
        machineV.referTo (state, "machine", um, 0);
        biasV.referTo (state, "bias", um, 1);
        hissV.referTo (state, "hiss", um, 0);
    }
    ~MaxTapePlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Tape"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    double getLatencySeconds() override                 { return (double) maxdsp::Tape::latencyFor (sr) / jmax (1.0, sr); }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        tape.prepare (sr, jmax (512, info.blockSizeSamples));
        tape.setKnobs (knobs()); tape.reset();
        clearDelay();
    }
    void deinitialise() override {}
    void reset() override { tape.reset(); clearDelay(); }

    maxdsp::Tape::Knobs knobs() const
    {
        maxdsp::Tape::Knobs k;
        k.tape = jlimit (0, 1, tapeV.get()); k.speed = jlimit (0, 1, speedV.get()); k.machine = jlimit (0, 1, machineV.get());
        k.bias = jlimit (0, 2, biasV.get()); k.hiss = jlimit (0, 2, hissV.get());
        k.inputDb = 36.0 * input->getCurrentValue() - 18.0; k.outputDb = 36.0 * output->getCurrentValue() - 18.0;
        k.wow = 2.0 * wow->getCurrentValue(); k.mix = mix->getCurrentValue();
        return k;
    }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        ScopedNoDenormals noDenormals;
        auto& b = *rc.destBuffer;
        const int nch = jmin (2, b.getNumChannels());
        if (nch <= 0 || rc.bufferNumSamples <= 0) return;
        if (! isEnabled())
        {
            // bypassed: the reported latency stays, so the dry signal is delayed by it (the track stays in time)
            for (int c = 0; c < nch; ++c)
                for (int i = 0; i < rc.bufferNumSamples; ++i) b.setSample (c, rc.bufferStartSample + i, delayed (c, b.getSample (c, rc.bufferStartSample + i)));
            return;
        }
        processRange (b, rc.bufferStartSample, rc.bufferNumSamples);
    }
    // (also used by the window preview hook: the same path without a host)
    void preview (AudioBuffer<float>& b, double rate)
    {
        if (std::abs (rate - sr) > 0.5 || ! prepared) { sr = rate; tape.prepare (sr, 512); tape.setKnobs (knobs()); tape.reset(); clearDelay(); }
        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i));
    }
    void processRange (AudioBuffer<float>& b, int start, int n)
    {
        prepared = true;
        const int nch = jmin (2, b.getNumChannels());
        tape.setKnobs (knobs());
        float* ch[2] = { b.getWritePointer (0, start), nch > 1 ? b.getWritePointer (1, start) : nullptr };
        tape.process (ch, nch, n);
        outPeakHeld = jmax (outPeakHeld.load(), Decibels::decibelsToGain (tape.outPeakDb.load()));
        inPeakHeld = jmax (inPeakHeld.load(), Decibels::decibelsToGain (tape.inPeakDb.load()));
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, inputV, outputV, wowV, mixV);
        te::copyPropertiesToCachedValues (v, tapeV, speedV, machineV, biasV, hissV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    struct Preset { const char* name; int tape, speed, machine, bias; float inDb, outDb, wow, mix; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Default",          0, 1, 0, 1,  0.0f,  0.0f, 1.0f, 1.0f },
            { "Warm 30 ips",      0, 1, 0, 1,  4.5f, -2.0f, 1.0f, 1.0f },
            { "Old Reel 15",      1, 0, 1, 2,  9.0f, -4.0f, 1.0f, 0.8f },
            { "Gentle Glue",      0, 1, 1, 1,  3.0f, -1.0f, 0.5f, 1.0f },
            { "Hot Drums",        1, 1, 1, 2, 12.0f, -6.0f, 0.5f, 1.0f },
            { "Lo-Fi Wobble",     1, 0, 1, 0,  6.0f, -3.0f, 2.0f, 1.0f },
            { "Bus Tape",         0, 1, 1, 1,  1.5f,  0.0f, 0.5f, 1.0f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        MaxUndo::begin (*this, String ("Max Tape Preset: ") + p.name);
        tapeV = p.tape; speedV = p.speed; machineV = p.machine; biasV = p.bias; hissV = 2;      // (2026-12-26, plugins-21: a preset is the whole sound)
        input->setParameter ((p.inDb + 18.0f) / 36.0f, sendNotification); output->setParameter ((p.outDb + 18.0f) / 36.0f, sendNotification);
        wow->setParameter (p.wow / 2.0f, sendNotification); mix->setParameter (p.mix, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr input, output, wow, mix;
    CachedValue<float> inputV, outputV, wowV, mixV;
    CachedValue<int> tapeV, speedV, machineV, biasV, hissV;
    maxdsp::Tape tape;
    std::atomic<float> inPeakHeld { 0.0f }, outPeakHeld { 0.0f };      // the peaks since the window last read them
    double getSampleRate() const { return sr; }

private:
    double sr = 48000.0;
    bool prepared = false;
    std::vector<float> dline[2]; int dpos[2] {};
    void clearDelay()
    {
        const int L = maxdsp::Tape::latencyFor (sr);
        for (auto& d : dline) d.assign ((size_t) jmax (1, L), 0.0f);
        dpos[0] = dpos[1] = 0;
    }
    float delayed (int c, float v)
    {
        auto& d = dline[c]; if (d.empty()) return v;
        int& p = dpos[c];
        const float o = d[(size_t) p]; d[(size_t) p] = v; p = (p + 1) % (int) d.size();
        return o;
    }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxTapePlugin)
};

inline const char* MaxTapePlugin::xmlTypeName = "MaxTape";

//==============================================================================
// The Max Tape window (design/max_tape_glow2.png, approved 2026-11-11 16:21; animation 16:24): Max Glow's language -
// night-glass display, frosted deck, pearl knobs in two-tone value rings - with the tape machine drawn in the glass:
// two reels whose rims are the IN / OUT meters (lit to the level, a white peak tick, red from -6 dBFS), the tape over
// two guides and the head, H2 / H3 bars above the head, the saturation in thin numbers between the reels; TAPE,
// SPEED and MACHINE as lit pills in the glass; BIAS and HISS as pearl pills on the deck; INPUT big, OUTPUT, WOW, MIX.
// The colour follows the tape: Modern sea-green to blue, Vintage pink to red-orange. The reels turn while sound
// passes (30 ips twice as fast as 15); only the display repaints, and nothing repaints when idle.
class MaxTapeEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxTapeEditor (MaxTapePlugin& p) : plugin (p)
    {
        setSize (900, 586);
        startTimerHz (60);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    Colour acc() const  { return plugin.tapeV.get() != 0 ? Colour (0xffff2d7a) : Colour (0xff00e5c3); }
    Colour acc2() const { return plugin.tapeV.get() != 0 ? Colour (0xffff6a2b) : Colour (0xff2f8bff); }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        const int tapeType = plugin.tapeV.get();
        if (back.isNull() || backTape != tapeType) { back = buildBack(); backTape = tapeType; }
        g.drawImage (back, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        const Colour c1 = acc(), c2 = acc2();

        // the bar
        const Colour barText (0xffe8e8ec), barDim (0xff8a8b93);
        lamp (g, powerC, c1, plugin.isEnabled(), 3.6f);            // (2026-12-26, design-37: top right, not red)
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

        paintDisplay (g, c1, c2);

        // the deck: knobs, pills, power
        for (auto& k : knobs()) paintKnob (g, k, c1, c2);
        deckPills (g, biasPills(), plugin.biasV.get(), c1);
        deckPills (g, hissPills(), plugin.hissV.get() == 1 ? 0 : 1, c1);
        roundKey (g, powerKey, plugin.isEnabled(), c1);
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        const int n = (int) MaxTapePlugin::presets().size();
        const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
        if (prevR.contains (pos)) { plugin.loadPreset (((cur < 0 ? 0 : cur) + n - 1) % n); repaint(); return; }
        if (nextR.contains (pos)) { plugin.loadPreset (((cur < 0 ? -1 : cur) + 1) % n); repaint(); return; }
        if (presetR.contains (pos))
        {
            PopupMenu m;
            for (int i = 0; i < n; ++i) m.addItem (MaxTapePlugin::presets()[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (aR.contains (pos) || bR.contains (pos))
        {
            if (bR.contains (pos) != ((int) plugin.state.getProperty ("abSlot", 0) == 1)) MaxAB::switchTo (plugin, slotBNow() ? 0 : 1);
            repaint(); return;
        }
        if (undoR.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 12 || pos.getDistanceFrom (powerKey) < keyR + 4) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        auto pick = [&] (const std::vector<Rectangle<float>>& rs, CachedValue<int>& v, const char* what)
        {
            for (int i = 0; i < (int) rs.size(); ++i)
                if (rs[(size_t) i].expanded (2).contains (pos))
                {
                    MaxUndo::begin (plugin, String ("Max Tape ") + what);
                    v = i; repaint(); return true;
                }
            return false;
        };
        if (pick (tapePills(), plugin.tapeV, "Tape") || pick (speedPills(), plugin.speedV, "Speed") || pick (machinePills(), plugin.machineV, "Machine")
            || pick (biasPills(), plugin.biasV, "Bias") ) return;
        // (2026-12-26, plugins-34) HISS: On / Off ("Auto" did the same as Off: the reference is silent without input)
        for (int i = 0; i < 2; ++i)
            if (hissPills()[(size_t) i].expanded (2).contains (pos)) { MaxUndo::begin (plugin, "Max Tape Hiss"); plugin.hissV = i == 0 ? 1 : 2; repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            if (e.mods.isCommandDown()) { MaxType::open (*this, plugin, p, pos, "Max Tape " + p->getParameterName()); return; }
            MaxUndo::begin (plugin, "Max Tape");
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
            MaxUndo::begin (plugin, "Max Tape Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position))
            MaxWheel::step (plugin, p, "Max Tape " + p->getParameterName()),
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f)), sendNotification);
    }

private:
    MaxTapePlugin& plugin;
    Image back; int backTape = -1;
    Point<float> mousePos { -100, -100 };
    // the bar
    const Point<float> powerC { 880, 15 };
    const Rectangle<float> prevR { 40, 5, 16, 20 }, nextR { 56, 5, 16, 20 }, presetR { 74, 5, 210, 20 }, aR { 294, 5, 22, 20 }, bR { 320, 5, 22, 20 },
                           undoR { 354, 5, 20, 20 }, redoR { 376, 5, 20, 20 };
    // the display (night glass) and the deck
    const Rectangle<float> display { 0, 30, 900, 290 }, deck { 0, 320, 900, 266 };
    const Point<float> reelIn { 250, 190 }, reelOut { 650, 190 };
    const Point<float> powerKey { 54, 542 };
    static constexpr float keyR = 20.0f;
    // the meters (Glow's ballistics) and the reels
    float inDb = -100, outDb = -100, inPk = -100, outPk = -100, satShown = 0, h2 = -90, h3 = -90, spin = 0;
    double lastT = 0;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; bool fine = false; } drag; MaxUndo::Watch undoWatch;
    struct K { Point<float> c; float r; te::AutomatableParameter* p; const char* name; String lo, hi; };

    bool slotBNow() const { return (int) plugin.state.getProperty ("abSlot", 0) == 1; }
    std::vector<K> knobs() const
    {
        return { { { 380, 446 }, 76, plugin.input.get(), "INPUT", MaxHW::u8 ("\xe2\x88\x92" "18"), "+18" },
                 { { 570, 452 }, 54, plugin.output.get(), "OUTPUT", MaxHW::u8 ("\xe2\x88\x92" "18"), "+18" },
                 { { 712, 420 }, 38, plugin.wow.get(), "WOW", "", "" },
                 { { 826, 420 }, 38, plugin.mix.get(), "MIX", "", "" } };
    }
    te::AutomatableParameter* paramAt (Point<float> p) const
    {
        for (auto& k : knobs()) if (p.getDistanceFrom (k.c) < k.r + 8) return k.p;
        return nullptr;
    }
    String knobText (const K& k) const
    {
        const float v = k.p->getCurrentValue();
        if (k.p == plugin.input.get() || k.p == plugin.output.get())
        {
            const float d = 36.0f * v - 18.0f;
            return std::abs (d) < 0.05f ? String ("0.0") : (d > 0 ? "+" : MaxHW::u8 ("\xe2\x88\x92")) + String (std::abs (d), 1);
        }
        if (k.p == plugin.wow.get()) return String (roundToInt (v * 200.0f));
        return String (roundToInt (v * 100.0f));
    }
    // pill rows: in the glass (TAPE, SPEED, MACHINE), on the deck (BIAS, HISS)
    std::vector<Rectangle<float>> tapePills() const    { return { { 24, 120, 78, 22 }, { 24, 148, 78, 22 } }; }
    std::vector<Rectangle<float>> speedPills() const   { return { { 24, 206, 37, 22 }, { 65, 206, 37, 22 } }; }
    std::vector<Rectangle<float>> machinePills() const { return { { 798, 120, 78, 22 }, { 798, 148, 78, 22 } }; }
    std::vector<Rectangle<float>> biasPills() const    { return { { 34, 390, 56, 26 }, { 96, 390, 70, 26 }, { 172, 390, 56, 26 } }; }
    std::vector<Rectangle<float>> hissPills() const    { return { { 34, 470, 56, 26 }, { 96, 470, 56, 26 } }; }

    static float meterPos (float db)
    {
        static const float marks[] = { -60, -36, -24, -18, -12, -6, -3, 0 };
        if (db <= marks[0]) return 0.0f;
        for (int i = 0; i + 1 < 8; ++i)
            if (db <= marks[i + 1]) return ((float) i + (db - marks[i]) / (marks[i + 1] - marks[i])) / 7.0f;
        return 1.0f;
    }
    static Colour mixC (Colour a, Colour b, float t) { return a.interpolatedWith (b, jlimit (0.0f, 1.0f, t)); }

    void glassPills (Graphics& g, const std::vector<Rectangle<float>>& rs, const std::vector<String>& texts, int on, Colour c) const
    {
        for (int i = 0; i < (int) rs.size(); ++i)
        {
            const auto r = rs[(size_t) i]; const float rad = r.getHeight() * 0.5f;
            const bool lit = i == on;
            if (lit)
            {
                for (int k = 4; k >= 1; --k) { g.setColour (c.withAlpha (0.05f)); g.fillRoundedRectangle (r.expanded (2.0f * k), rad + 2.0f * k); }
                g.setColour (c.withAlpha (0.28f)); g.fillRoundedRectangle (r, rad);
            }
            g.setColour (lit ? c : Colour (0xff2a3058).brighter (r.contains (mousePos) ? 0.4f : 0.0f)); g.drawRoundedRectangle (r.reduced (0.75f), rad, 1.2f);
            g.setFont (MaxHW::font (9.5f, true, 0.16f)); g.setColour (lit ? Colours::white : Colour (0xff7c84ad));
            g.drawText (texts[(size_t) i], r, Justification::centred, false);
        }
    }
    void deckPills (Graphics& g, const std::vector<Rectangle<float>>& rs, int on, Colour c) const
    {
        const bool bias = rs.size() == 3 && rs[0].getY() < 430;
        const char* t[2][3] = { { "LOW", "NORMAL", "HIGH" }, { "ON", "OFF", "" } };
        for (int i = 0; i < (int) rs.size(); ++i)
        {
            const auto r = rs[(size_t) i]; const float rad = r.getHeight() * 0.5f; const bool lit = i == on;
            g.setColour (Colour (0xff3c4678).withAlpha (0.12f)); g.fillRoundedRectangle (r.translated (0, 3).expanded (1), rad);
            if (lit)
            {
                for (int k = 3; k >= 1; --k) { g.setColour (c.withAlpha (0.08f)); g.fillRoundedRectangle (r.expanded (2.0f * k), rad + 2.0f * k); }
                g.setColour (c); g.fillRoundedRectangle (r, rad);
            }
            else
            {
                g.setGradientFill (ColourGradient (Colours::white, r.getX() + r.getWidth() * 0.4f, r.getY(), Colour (0xffe8ebf5), r.getX() + r.getWidth() * 0.6f, r.getBottom(), false));
                g.fillRoundedRectangle (r, rad);
            }
            g.setFont (MaxHW::font (9.5f, true, 0.16f)); g.setColour (lit ? Colours::white : Colour (0xff7d84a3));
            g.drawText (t[bias ? 0 : 1][i], r, Justification::centred, false);
        }
    }

    void paintDisplay (Graphics& g, Colour c1, Colour c2)
    {
        using namespace MaxHW;
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (display.toNearestInt());
        // the halo along the bottom, in the tape's colour
        ColourGradient halo (c1.withAlpha (0.30f), 450, display.getBottom() + 60, c1.withAlpha (0.0f), 450 + 380, display.getBottom() + 60, true);
        g.setGradientFill (halo); g.fillRect (display);
        // pills in the glass
        glassPills (g, tapePills(), { "MODERN", "VINTAGE" }, plugin.tapeV.get(), c1);
        glassPills (g, speedPills(), { "15", "30" }, plugin.speedV.get(), c1);
        glassPills (g, machinePills(), { u8 ("\xc2\xbd\xe2\x80\xb3 2T"), u8 ("2\xe2\x80\xb3 16T") }, plugin.machineV.get(), c1);
        // the reels: spokes turning, the rim meters
        paintReel (g, reelIn, c1, c2, inDb, inPk, spin, 58.0f);
        paintReel (g, reelOut, c1, c2, outDb, outPk, spin * 1.0f + 38.0f, 44.0f);
        // the tape from reel to reel over two guides and the head
        {
            Path p; p.startNewSubPath (214, 246); p.cubicTo (250, 272, 300, 276, 350, 274); p.lineTo (550, 274); p.cubicTo (600, 276, 650, 272, 686, 244);
            ColourGradient tg (c1, 214, 0, c2, 686, 0, false); g.setGradientFill (tg);
            g.setOpacity (0.25f); g.strokePath (p, PathStrokeType (7.0f)); g.setOpacity (1.0f);
            g.strokePath (p, PathStrokeType (3.0f));
            for (float x : { 350.0f, 550.0f }) { g.setColour (Colour (0xff0b0f22)); g.fillEllipse (x - 5, 269, 10, 10); g.setColour (Colour (0x80c8d2ff)); g.drawEllipse (x - 5, 269, 10, 10, 1.0f); }
            const Rectangle<float> head (432, 262, 36, 18);
            g.setColour (Colour (0xff0b0f22)); g.fillRoundedRectangle (head, 4);
            g.setColour (c1.withAlpha (0.3f)); g.drawRoundedRectangle (head.expanded (1.5f), 5, 3.0f);
            g.setColour (c1); g.drawRoundedRectangle (head, 4, 1.5f);
            g.setFont (font (7.0f, false, 0.35f)); g.setColour (Colour (0xff5d6690));
            g.drawText ("HEAD", Rectangle<float> (40, 10).withCentre ({ 450, 290 }), Justification::centred, false);
        }
        // H2 / H3 above the head
        {
            const float vals[2] = { h2, h3 }; const char* names[2] = { "H2", "H3" };
            for (int i = 0; i < 2; ++i)
            {
                const float x = 418.0f + 50.0f * i, hh = jlimit (0.0f, 30.0f, 30.0f * (1.0f + vals[i] / 60.0f));
                const Colour c = i ? c2 : c1;
                g.setColour (c.withAlpha (0.25f)); g.fillRoundedRectangle (x - 2, 250 - hh - 2, 18, hh + 4, 4);
                g.setColour (c); g.fillRoundedRectangle (x, 250 - hh, 14, hh, 3);
                g.setFont (FontOptions (8.0f)); g.setColour (Colour (0xffc9cff0));
                g.drawText (vals[i] < -79 ? String (u8 ("\xe2\x80\x94")) : u8 ("\xe2\x88\x92") + String (roundToInt (-vals[i])), Rectangle<float> (40, 10).withCentre ({ x + 7, 250 - hh - 10 }), Justification::centred, false);
                g.setFont (font (7.0f, false, 0.15f)); g.setColour (Colour (0xff5d6690));
                g.drawText (names[i], Rectangle<float> (30, 10).withCentre ({ x + 7, 257 }), Justification::centred, false);
            }
        }
        // the saturation between the reels
        g.setFont (FontOptions (34.0f).withStyle ("Light")); g.setColour (Colours::white);
        const float sv = satShown;
        g.drawText ((sv > 0.05f ? "+" : (sv < -0.05f ? u8 ("\xe2\x88\x92") : String())) + String (std::abs (sv), 1), Rectangle<float> (200, 40).withCentre ({ 450, 152 }), Justification::centred, false);
        g.setFont (font (8.5f, false, 0.3f)); g.setColour (Colour (0xff8b93bd));
        g.drawText (u8 ("SATURATION \xc2\xb7 dB"), Rectangle<float> (200, 12).withCentre ({ 450, 178 }), Justification::centred, false);
    }

    void paintReel (Graphics& g, Point<float> c, Colour c1, Colour c2, float levelDb, float peakDb, float angleDeg, float woundR)
    {
        // the reel's glass body, the wound tape, three windows turning, the hub
        g.setColour (Colour (0x8c0a0e22)); g.fillEllipse (Rectangle<float> (140, 140).withCentre (c));
        g.setColour (Colour (0x40aab9f0)); g.drawEllipse (Rectangle<float> (140, 140).withCentre (c), 1.2f);
        ColourGradient wound (Colours::white.withAlpha (0.02f), c.x, c.y, Colours::white.withAlpha (0.07f), c.x + woundR, c.y, true);
        g.setGradientFill (wound); g.fillEllipse (Rectangle<float> (2 * woundR, 2 * woundR).withCentre (c));
        for (int i = 0; i < 3; ++i)
        {
            const float a = degreesToRadians (i * 120.0f + angleDeg), r1 = 20, r2 = 62;
            Path w;
            w.startNewSubPath (c.x + r1 * std::sin (a - 0.55f), c.y - r1 * std::cos (a - 0.55f));
            w.lineTo (c.x + r2 * std::sin (a - 0.42f), c.y - r2 * std::cos (a - 0.42f));
            w.addCentredArc (c.x, c.y, r2, r2, 0.0f, a - 0.42f, a + 0.42f, false);
            w.lineTo (c.x + r1 * std::sin (a + 0.55f), c.y - r1 * std::cos (a + 0.55f));
            w.closeSubPath();
            g.setColour (Colour (0xbf03050e)); g.fillPath (w);
            g.setColour (Colour (0x2eaab9f0)); g.strokePath (w, PathStrokeType (1.0f));
        }
        g.setColour (c1.withAlpha (0.3f)); g.drawEllipse (Rectangle<float> (26, 26).withCentre (c), 5.0f);
        g.setColour (c1); g.drawEllipse (Rectangle<float> (26, 26).withCentre (c), 2.0f);
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (8, 8).withCentre (c));
        // the rim meter: lit ticks to the level (two-tone), red from -6 dBFS, the white peak tick
        const int N = 72; const float fr = meterPos (levelDb), fp = meterPos (peakDb), hot = meterPos (-6.0f);
        for (int i = 0; i <= N; ++i)
        {
            const float f = (float) i / N;
            if (f > fr || levelDb < -60.0f) break;
            const float a = degreesToRadians (-135.0f + 270.0f * f), r0 = 78.0f, r1 = 86.0f + (i % 6 == 0 ? 3.0f : 0.0f);
            const Colour col = f > hot ? Colour (0xffff2a3d) : mixC (c1, c2, f);
            const Line<float> ln (c.x + r0 * std::sin (a), c.y - r0 * std::cos (a), c.x + r1 * std::sin (a), c.y - r1 * std::cos (a));
            g.setColour (col.withAlpha (0.25f)); g.drawLine (ln, 5.0f);
            g.setColour (col); g.drawLine (ln, 2.2f);
        }
        if (peakDb > -60.0f)
        {
            const float a = degreesToRadians (-135.0f + 270.0f * fp);
            const Line<float> ln (c.x + 74 * std::sin (a), c.y - 74 * std::cos (a), c.x + 92 * std::sin (a), c.y - 92 * std::cos (a));
            g.setColour (Colours::white.withAlpha (0.3f)); g.drawLine (ln, 5.0f);
            g.setColour (Colours::white); g.drawLine (ln, 2.4f);
        }
    }

    void paintKnob (Graphics& g, const K& k, Colour c1, Colour c2)
    {
        const float v = k.p->getCurrentNormalisedValue();
        const float R = k.r + 9.0f;
        const float a0 = degreesToRadians (-135.0f), a1 = degreesToRadians (135.0f), av = a0 + (a1 - a0) * v;
        Path track; track.addCentredArc (k.c.x, k.c.y, R, R, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff7882aa).withAlpha (0.22f)); g.strokePath (track, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        if (v > 0.002f)
        {
            // the value ring, two-tone along its length
            const int seg = jmax (2, (int) (v * 48));
            for (int i = 0; i < seg; ++i)
            {
                const float s0 = a0 + (av - a0) * i / seg, s1 = a0 + (av - a0) * (i + 1) / seg;
                Path p; p.addCentredArc (k.c.x, k.c.y, R, R, 0.0f, s0, s1 + 0.01f, true);
                const Colour c = mixC (c1, c2, v * (i + 0.5f) / seg);
                g.setColour (c.withAlpha (0.22f)); g.strokePath (p, PathStrokeType (7.0f, PathStrokeType::curved, PathStrokeType::butt));
                g.setColour (c); g.strokePath (p, PathStrokeType (3.5f, PathStrokeType::curved, i == 0 || i == seg - 1 ? PathStrokeType::rounded : PathStrokeType::butt));
            }
        }
        const auto& cap = whiteKnob (k.r);
        const float side = (float) cap.getWidth() / MaxHW::imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (k.c), RectanglePlacement::stretchToFit);
        const Point<float> p0 (k.c.x + k.r * 0.62f * std::sin (av), k.c.y - k.r * 0.62f * std::cos (av)),
                           p1 (k.c.x + k.r * 0.84f * std::sin (av), k.c.y - k.r * 0.84f * std::cos (av));
        g.setColour (c2.withAlpha (0.3f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (c2); g.drawLine ({ p0, p1 }, 3.0f);
        const bool big = k.r > 60, mid = k.r > 45;
        g.setColour (Colour (0xff4b5170));
        g.setFont (FontOptions (big ? 38.0f : (mid ? 26.0f : 19.0f)).withStyle ("Light"));
        g.drawText (knobText (k), Rectangle<float> (k.r * 2, big ? 40.0f : 28.0f).withCentre (k.c.translated (0, -5)), Justification::centred, false);
        g.setFont (MaxHW::font (8.0f, true, 0.3f)); g.setColour (Colour (0xff8a90ad));
        g.drawText (k.name, Rectangle<float> (k.r * 2, 10).withCentre (k.c.translated (0, big ? 26.0f : (mid ? 20.0f : 15.0f))), Justification::centred, false);
    }

    void roundKey (Graphics& g, Point<float> c, bool on, Colour col)
    {
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.06f)); g.fillEllipse (Rectangle<float> (2 * keyR + 4.0f * k, 2 * keyR + 4.0f * k).withCentre (c)); }
        const auto& cap = whiteKnob (keyR);
        const float side = (float) cap.getWidth() / MaxHW::imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (c), RectanglePlacement::stretchToFit);
        const Colour ink = on ? col : Colour (0xffa3a9c2);
        Path p; p.addCentredArc (c.x, c.y, 7.0f, 7.0f, 0.0f, degreesToRadians (35.0f), degreesToRadians (325.0f), true);
        g.setColour (ink); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
        g.drawLine (c.x, c.y - 9.0f, c.x, c.y - 2.0f, 1.8f);
    }

    // the static window: the bar, the night glass with its printing and the meters' unlit ticks, the frosted deck
    Image buildBack() const
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        g.setColour (Colour (0xff16171b)); g.fillRect (0, 0, W, 30);
        g.setColour (Colour (0xff0a0a0c)); g.fillRect (0, 29, W, 1);
        {
            ColourGradient bg (Colour (0xff1b2350), 450, display.getBottom() + 60, Colour (0xff05060c), 450, display.getY() - 160, true);
            bg.addColour (0.45, Colour (0xff0b0f22));
            g.setGradientFill (bg); g.fillRect (display);
            grain (g, display, 0.02f, 29);
        }
        g.setFont (font (15.0f, false, 0.55f)); g.setColour (Colour (0xfff2f4ff));
        g.drawText ("M A X   T A P E", Rectangle<float> (0, display.getY() + 14, (float) W, 20), Justification::centred, false);
        g.setFont (font (8.5f, true, 0.45f)); g.setColour (Colour (0xff7f88b4));
        g.drawText ("TAPE MACHINE", Rectangle<float> (0, display.getY() + 38, (float) W, 12), Justification::centred, false);
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff555d86));
        g.drawText ("TAPE", Rectangle<float> (24, 174, 78, 10), Justification::centred, false);
        g.drawText (u8 ("SPEED \xc2\xb7 ips"), Rectangle<float> (24, 232, 78, 10), Justification::centred, false);
        g.drawText ("MACHINE", Rectangle<float> (798, 174, 78, 10), Justification::centred, false);
        // the meters' unlit ticks and scale on both reels
        for (auto c : { reelIn, reelOut })
        {
            const float hot = meterPos (-6.0f);
            for (int i = 0; i <= 72; ++i)
            {
                const float f = (float) i / 72, a = degreesToRadians (-135.0f + 270.0f * f), r0 = 78.0f, r1 = 86.0f + (i % 6 == 0 ? 3.0f : 0.0f);
                g.setColour (f > hot ? Colour (0x40ff2a3d) : Colour (0x2ea0afeb));
                g.drawLine (c.x + r0 * std::sin (a), c.y - r0 * std::cos (a), c.x + r1 * std::sin (a), c.y - r1 * std::cos (a), 1.5f);
            }
            g.setFont (FontOptions (8.5f));
            for (float m : { -36.0f, -12.0f, 0.0f })
            {
                const float a = degreesToRadians (-135.0f + 270.0f * meterPos (m));
                g.setColour (m >= -6.0f ? Colour (0xffff6b7a) : Colour (0xff7f88b4));
                g.drawText (m == 0.0f ? String ("0") : u8 ("\xe2\x88\x92") + String ((int) -m), Rectangle<float> (30, 12).withCentre ({ c.x + 101 * std::sin (a), c.y - 101 * std::cos (a) }), Justification::centred, false);
            }
            g.setFont (font (7.5f, false, 0.4f)); g.setColour (Colour (0xff5d6690));
            g.drawText (c == reelIn ? u8 ("IN \xc2\xb7 dBFS") : u8 ("OUT \xc2\xb7 dBFS"), Rectangle<float> (100, 10).withCentre ({ c.x, c.y + 104 }), Justification::centred, false);
        }
        // the notch where the glass meets the deck
        {
            Path n; n.addTriangle (439, deck.getY(), 461, deck.getY(), 450, deck.getY() - 11);
            g.setColour (Colour (0xffe8ebf5)); g.fillPath (n);
        }
        // the deck: frosted, lighter at the top, a fine diagonal grain
        {
            g.setGradientFill (ColourGradient (Colour (0xffe8ebf5), 0, deck.getY(), Colour (0xffd9deee), 0, deck.getBottom(), false));
            g.fillRect (deck);
            ColourGradient sheen (Colours::white.withAlpha (0.7f), deck.getCentreX(), deck.getY(), Colours::white.withAlpha (0.0f), deck.getCentreX() + 380, deck.getY(), true);
            g.setGradientFill (sheen); g.fillRect (deck);
            g.setColour (Colour (0xff7882aa).withAlpha (0.035f));
            for (float x = -deck.getHeight(); x < deck.getWidth(); x += 3.0f) g.drawLine (x, deck.getBottom(), x + deck.getHeight(), deck.getY(), 1.0f);
            g.setColour (Colours::white.withAlpha (0.6f)); g.fillRect (deck.withHeight (1));
        }
        g.setFont (FontOptions (9.0f)); g.setColour (Colour (0xff8f95b2));
        for (auto& k : knobs())
        {
            if (k.lo.isEmpty()) continue;
            const float yy = k.c.y + k.r + 8;
            g.drawText (k.lo, Rectangle<float> (40, 12).withCentre ({ k.c.x - k.r * 0.85f, yy }), Justification::centred, false);
            g.drawText (k.hi, Rectangle<float> (40, 12).withCentre ({ k.c.x + k.r * 0.85f, yy }), Justification::centred, false);
        }
        g.setFont (font (8.0f, true, 0.3f)); g.setColour (Colour (0xff7d84a3));
        g.drawText ("BIAS", Rectangle<float> (60, 10).withPosition (38, 374), Justification::centredLeft, false);
        g.drawText ("HISS", Rectangle<float> (60, 10).withPosition (38, 454), Justification::centredLeft, false);
        g.drawText ("POWER", Rectangle<float> (60, 10).withPosition (84, 537), Justification::centredLeft, false);
        g.drawText (u8 ("FLUTTER \xc2\xb7 %"), Rectangle<float> (100, 10).withCentre ({ 712, 489 }), Justification::centred, false);
        g.drawText (u8 ("DRY \xc2\xb7 WET"), Rectangle<float> (100, 10).withCentre ({ 826, 489 }), Justification::centred, false);
        return img;
    }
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
                g.setColour (Colour (0xff3c4678).withAlpha (0.035f));
                g.fillEllipse (Rectangle<float> (2 * R + 2.5f * k, 2 * R + 2.5f * k).withCentre (c.translated (0, R * 0.22f + k * 0.8f)));
            }
            ColourGradient capG (Colours::white, c.x - R * 0.24f, c.y - R * 0.4f, Colour (0xffdde2f0), c.x + R * 0.5f, c.y + R, true);
            capG.addColour (0.45, Colour (0xfff4f6fc));
            g.setGradientFill (capG); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
            g.setColour (Colour (0xff7882b4).withAlpha (0.18f)); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
            g.setColour (Colours::white.withAlpha (0.9f)); g.drawEllipse (Rectangle<float> (2 * R - 3, 2 * R - 3).withCentre (c.translated (0, -0.5f)), 0.8f);
        }
        return cache.emplace (roundToInt (R * 10), img).first->second;
    }

    void timerCallback() override
    {
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        const float dt = lastT > 0 ? (float) jlimit (0.0, 0.1, now - lastT) : 1.0f / 60.0f; lastT = now;
        bool disp = false;
        // Glow's ballistics: rise at once, fall 20 dB/s; the peak tick falls 6 dB/s
        auto ballistic = [&] (float& shown, float target, float fall)
        {
            const float nv = target >= shown ? target : jmax (target, shown - fall * dt);
            if (std::abs (nv - shown) > 0.02f) { shown = nv; disp = true; }
        };
        const bool on = plugin.isEnabled();
        const float inR = on ? plugin.tape.inRmsDb.load() : -100.0f, outR = on ? plugin.tape.outRmsDb.load() : -100.0f;
        const float ip = plugin.inPeakHeld.exchange (0.0f), op = plugin.outPeakHeld.exchange (0.0f);
        ballistic (inDb, jmax (-100.0f, inR + 3.0f), 20.0f); ballistic (outDb, jmax (-100.0f, outR + 3.0f), 20.0f);
        ballistic (inPk, on && ip > 1e-6f ? 20.0f * std::log10 (ip) : -100.0f, 6.0f);
        ballistic (outPk, on && op > 1e-6f ? 20.0f * std::log10 (op) : -100.0f, 6.0f);
        // the saturation and the harmonics at the input's level
        const float sat = on && inR > -80.0f ? jlimit (-12.0f, 3.0f, plugin.tape.satDb.load()) : 0.0f;
        if (std::abs (sat - satShown) > 0.03f) { satShown += (sat - satShown) * 0.25f; disp = true; }
        {
            const auto& cb = maxdsp::Tape::combo (maxdsp::Tape::comboIndex (plugin.tapeV.get(), plugin.speedV.get(), plugin.machineV.get(), plugin.biasV.get()));
            double gdb, a, b;
            if (inR > -80.0f && on) { maxdsp::Tape::harmonicsAt (cb, std::pow (10.0, (inR + 3.0) / 20.0), gdb, a, b); }
            else { a = -90; b = -90; }
            const float na = h2 + ((float) a - h2) * 0.2f, nb = h3 + ((float) b - h3) * 0.2f;
            if (std::abs (na - h2) > 0.05f || std::abs (nb - h3) > 0.05f) { h2 = na; h3 = nb; disp = true; }
        }
        // the reels turn while sound passes (30 ips twice as fast as 15)
        if (on && inR > -80.0f) { spin = std::fmod (spin + dt * (plugin.speedV.get() == 1 ? 240.0f : 120.0f), 360.0f); disp = true; }
        if (disp) repaint (display.toNearestInt());
        // anything else changed (automation, undo, a preset): repaint the whole window
        const float sig = (float) plugin.tapeV.get() * 1000.0f + plugin.speedV.get() * 2000.0f + plugin.machineV.get() * 4000.0f + plugin.biasV.get() * 8000.0f
                        + plugin.hissV.get() * 30000.0f + plugin.input->getCurrentNormalisedValue() + plugin.output->getCurrentNormalisedValue() * 3.0f
                        + plugin.wow->getCurrentNormalisedValue() * 7.0f + plugin.mix->getCurrentNormalisedValue() * 13.0f + (on ? 400.0f : 0.0f);
        const float mark = MaxPresets::changed (plugin) ? 0.5f : 0.0f;
        if (undoWatch.moved (plugin) || sig + mark * 1.0e4f != lastSig) { lastSig = sig + mark * 1.0e4f; repaint(); }
    }
    float lastSig = -1;
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxTapePlugin::createEditor() { return std::make_unique<MaxTapeEditor> (*this); }
