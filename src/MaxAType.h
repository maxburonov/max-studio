#pragma once
// Max A-Type (built-in plug-in): a four-band dynamic enhancer. The sound is maxdsp::AType, fitted to Plugin Lab
// measurements of the reference (every parameter the Lab stepped; docs/atype.md: the method and the voice null tests).
// Its 105 factory settings were read from the reference's panels (maxdsp/ATypePresets.h). The window is our own drawing
// in the hardware style (design/max_atype.png; the house colour rules do not apply to it, user 2026-11-09): brushed
// steel, wood cheeks, two big knobs, five glass mode buttons, the cream meter, SC FILTER, POWER; the back panel (Ratio,
// Knee, Release, the bands, Output, Headroom, Link) in the lower slot. No other maker's name, logo or artwork.
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "maxdsp/AType.h"
#include "maxdsp/ATypePresets.h"

class MaxATypePlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max A-Type"; }
    static const char* xmlTypeName;
    static constexpr int numHeadroom = 7;
    static int headroomDbu (int i) { return 4 + 4 * jlimit (0, numHeadroom - 1, i); }

    MaxATypePlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        std::function<float (const String&)> num = [] (const String& s) { return s.containsIgnoreCase ("inf") ? -61.0f : MaxType::number (s); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            // (2026-12-26, plugins-14: a typed step or frequency means what is shown)
            p = addParam (id, name, r, toS, r.interval == 1.0f ? MaxType::steps (roundToInt (r.end - r.start) + 1, toS) : r.start >= 50.0f ? std::function<float (const String&)> (MaxType::hertz) : num);
            p->attachToCurrentValue (v);
        };
        auto pct = [] (float v) { return String (roundToInt (v)) + " %"; };
        auto db = [] (float v) { return v <= -60.5f ? String ("-Inf") : (v > 0.05f ? "+" : "") + String (v, 1) + " dB"; };
        auto step10 = [] (float v) { return (v > 0.05f ? "+" : "") + String (v, 1); };
        auto hz = [] (float v) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " k" : String (roundToInt (v)) + " Hz"; };
        static const char* modes[] = { "Excite", "Expand", "Air", "Crush", "Gated" };
        static const char* scf[] = { "Off", "Cut", "Tilt" };
        add (mode, modeV, "mode", "Mode", { 0.0f, 4.0f, 1.0f }, 0.0f, [] (float v) { return String (modes[jlimit (0, 4, roundToInt (v))]); });
        add (amount, amountV, "amount", "Amount", { 0.0f, 100.0f }, 29.0f, pct);
        add (mix, mixV, "mix", "Mix", { 0.0f, 100.0f }, 100.0f, pct);
        add (scFilter, scFilterV, "scFilter", "SC Filt", { 0.0f, 2.0f, 1.0f }, 0.0f, [] (float v) { return String (scf[jlimit (0, 2, roundToInt (v))]); });
        add (atkKnee, atkKneeV, "atkKnee", "Atk Knee", { -10.0f, 10.0f }, 0.0f, step10);
        add (release, releaseV, "release", "Release", { -10.0f, 10.0f }, 0.0f, step10);
        const char* gid[] = { "gainLo", "gainLoMid", "gainHiMid", "gainHi" };
        const char* gname[] = { "Gain Lo", "Gain Lo Mid", "Gain Hi Mid", "Gain Hi" };
        for (int b = 0; b < 4; ++b) add (gain[(size_t) b], gainV[(size_t) b], gid[b], gname[b], { -61.0f, 0.0f }, 0.0f, db);
        NormalisableRange<float> lo (50.0f, 250.0f), mid (800.0f, 5000.0f), hi (6000.0f, 14000.0f);
        lo.setSkewForCentre (112.0f); mid.setSkewForCentre (2000.0f); hi.setSkewForCentre (9170.0f);
        add (xoverLo, xoverLoV, "xoverLo", "Xover Lo", lo, 80.0f, hz);
        add (xoverMid, xoverMidV, "xoverMid", "Xover Mid", mid, 3000.0f, hz);
        add (xoverHi, xoverHiV, "xoverHi", "Xover Hi", hi, 9400.0f, hz);
        add (output, outputV, "output", "Output", { -20.0f, 20.0f }, 0.0f, db);
        add (headroom, headroomV, "headroom", "Headroom", { 0.0f, 6.0f, 1.0f }, 3.0f, [] (float v) { return String (headroomDbu (roundToInt (v))) + " dBu"; });
        limitV.referTo (state, "limit", um, true);
        linkV.referTo (state, "scLink", um, true);
        meterGrV.referTo (state, "meterGr", um, true);
        backV.referTo (state, "back", nullptr, false);
    }
    ~MaxATypePlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "A-Type"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    // the look-ahead's delay, reported so the host lines this track up with the others (287)
    double getLatencySeconds() override                 { return dsp.latencySamples() / (sr > 0 ? sr : 48000.0); }

    void initialise (const te::PluginInitialisationInfo& info) override { sr = info.sampleRate; ownSides = MaxState::fixed (state); dsp.prepare (sr); known = false; }
    void deinitialise() override {}
    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    { if (v == state && i.toString() == "maxVersion") ownSides = MaxState::fixed (state); te::Plugin::valueTreePropertyChanged (v, i); }
    std::atomic<bool> ownSides { true };               // (2026-12-26, plugins-19) @see maxdsp::AType::Knobs
    void reset() override { dsp.reset(); }

    maxdsp::AType::Knobs knobs() const
    {
        maxdsp::AType::Knobs k;
        k.mode = jlimit (0, 4, roundToInt (mode->getCurrentValue()));
        k.amount = amount->getCurrentValue() / 100.0;
        k.mix = mix->getCurrentValue() / 100.0;
        k.scFilter = jlimit (0, 2, roundToInt (scFilter->getCurrentValue()));
        k.scLink = linkV.get(); k.ownSides = ownSides.load();
        k.limit = limitV.get();
        k.atkKnee = atkKnee->getCurrentValue();
        k.release = release->getCurrentValue();
        for (int b = 0; b < 4; ++b) { const float v = gain[(size_t) b]->getCurrentValue(); k.bandGainDb[(size_t) b] = v <= -60.5f ? -1000.0 : v; }
        k.xoverLo = xoverLo->getCurrentValue(); k.xoverMid = xoverMid->getCurrentValue(); k.xoverHi = xoverHi->getCurrentValue();
        k.outputDb = output->getCurrentValue();
        k.headroomDbu = headroomDbu (roundToInt (headroom->getCurrentValue()));
        return k;
    }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) { grShown = 0.0f; inShown = -100.0f; return; }
        ScopedNoDenormals noDenormals;
        processRange (*rc.destBuffer, rc.bufferStartSample, rc.bufferNumSamples);
    }
    void preview (AudioBuffer<float>& b, double rate)
    {
        if (std::abs (rate - sr) > 0.5) { sr = rate; dsp.prepare (sr); known = false; }
        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i));
    }
    void processRange (AudioBuffer<float>& buf, int start, int n)
    {
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0 || n <= 0) return;
        const auto k = knobs();
        if (! known || ! same (k, last)) { dsp.setKnobs (k); last = k; known = true; }
        float* ch[2] = { buf.getWritePointer (0, start), nch > 1 ? buf.getWritePointer (1, start) : buf.getWritePointer (0, start) };
        dsp.process (ch, nch, n);
        grShown = dsp.gainDb.load(); inShown = dsp.inDb.load();
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, modeV, amountV, mixV, scFilterV, atkKneeV, releaseV);
        te::copyPropertiesToCachedValues (v, gainV[0], gainV[1], gainV[2], gainV[3]);
        te::copyPropertiesToCachedValues (v, xoverLoV, xoverMidV, xoverHiV, outputV, headroomV);
        te::copyPropertiesToCachedValues (v, limitV, linkV, meterGrV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    static int numPresets() { return (int) maxdsp::atypePresets().size(); }
    // (2026-12-26, left-9) "Straight Gate" was read with Mix 0 from both pictures of the panel: it does nothing. Not offered until it is
    // measured; it keeps its number, so the numbers saved in projects mean what they meant
    static bool isOffered (int i) { return isPositiveAndBelow (i, numPresets()) && maxdsp::atypePresets()[(size_t) i].mixPct > 0.0; }
    static int nextOffered (int i, int step)
    {
        const int n = numPresets();
        for (int k = 0; k < n; ++k) { i = (i + step + n) % n; if (isOffered (i)) break; }
        return i;
    }
    void loadPreset (int i)
    {
        if (i < 0 || i >= numPresets()) return;
        const auto& p = maxdsp::atypePresets()[(size_t) i];
        MaxUndo::begin (*this, String ("Max A-Type Preset: ") + p.name);
        mode->setParameter ((float) p.mode, sendNotification);
        amount->setParameter ((float) p.amountPct, sendNotification);
        mix->setParameter ((float) p.mixPct, sendNotification);
        scFilter->setParameter ((float) p.scFilter, sendNotification);
        atkKnee->setParameter ((float) p.atkKnee, sendNotification);
        release->setParameter ((float) p.release, sendNotification);
        for (int b = 0; b < 4; ++b) gain[(size_t) b]->setParameter (p.bandGainDb[b] <= -500 ? -61.0f : (float) p.bandGainDb[b], sendNotification);
        xoverLo->setParameter ((float) p.xoverLoHz, sendNotification);
        xoverMid->setParameter ((float) p.xoverMidHz, sendNotification);
        xoverHi->setParameter ((float) p.xoverHiHz, sendNotification);
        output->setParameter ((float) p.outputDb, sendNotification);
        headroom->setParameter ((float) jlimit (0, 6, (p.headroomDbu - 4) / 4), sendNotification);
        limitV = p.compress == 0; linkV = p.scLink != 0;
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, getUndoManager());
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr mode, amount, mix, scFilter, atkKnee, release, xoverLo, xoverMid, xoverHi, output, headroom;
    std::array<te::AutomatableParameter::Ptr, 4> gain;
    CachedValue<float> modeV, amountV, mixV, scFilterV, atkKneeV, releaseV, xoverLoV, xoverMidV, xoverHiV, outputV, headroomV;
    std::array<CachedValue<float>, 4> gainV;
    CachedValue<bool> limitV, linkV, meterGrV, backV;
    std::atomic<float> grShown { 0.0f }, inShown { -100.0f };

private:
    static bool same (const maxdsp::AType::Knobs& a, const maxdsp::AType::Knobs& b)
    {
        return a.mode == b.mode && a.amount == b.amount && a.mix == b.mix && a.scFilter == b.scFilter && a.scLink == b.scLink && a.ownSides == b.ownSides && a.limit == b.limit
            && a.atkKnee == b.atkKnee && a.release == b.release && a.bandGainDb == b.bandGainDb && a.xoverLo == b.xoverLo && a.xoverMid == b.xoverMid
            && a.xoverHi == b.xoverHi && a.outputDb == b.outputDb && a.headroomDbu == b.headroomDbu;
    }
    maxdsp::AType dsp;
    maxdsp::AType::Knobs last;
    bool known = false;
    double sr = 48000.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxATypePlugin)
};

inline const char* MaxATypePlugin::xmlTypeName = "MaxAType";

//==============================================================================
// The Max A-Type window (design/max_atype.png): mockup coordinates (the panel is 1360 x 884 px there) scaled to the
// window; a slim bar on top for the presets and FRONT / BACK.
class MaxATypeEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxATypeEditor (MaxATypePlugin& p) : plugin (p) { setSize (W, H); startTimerHz (30); }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    static constexpr int W = 816, barH = 30, H = barH + 530;
    static constexpr float S = 816.0f / 1360.0f;
    static Point<float> at (float x, float y) { return { (x - 68.0f) * S, barH + (y - 88.0f) * S }; }   // a mockup point
    static Rectangle<float> box (float x0, float y0, float x1, float y1) { return Rectangle<float> (at (x0, y0), at (x1, y1)); }

    static Colour modeColour (int m)
    {
        static const Colour c[] = { Colour (0xffff5a1f), Colour (0xff17c24a), Colour (0xff1f6bff), Colour (0xffe0a020), Colour (0xff9b3dff) };
        return c[jlimit (0, 4, m)];
    }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        if (front.isNull()) front = buildFront();
        g.drawImage (front, Rectangle<float> (0.0f, (float) barH, (float) W, (float) (H - barH)), RectanglePlacement::stretchToFit);   // (2026-12-26, design-36) under the bar: over the whole window it was stretched, the title cut and the plates off the knobs
        paintBar (g);
        const int m = jlimit (0, 4, roundToInt (plugin.mode->getCurrentValue()));
        // the mode buttons: the chosen one lit
        for (int i = 0; i < 5; ++i)
        {
            auto r = modeR[(size_t) i];
            const auto col = modeColour (i);
            const bool on = i == m;
            g.setColour (Colours::black); g.fillRect (r.expanded (3.0f));
            ColourGradient gr (col.withMultipliedBrightness (on ? 1.25f : 0.38f), r.getCentreX(), r.getCentreY(),
                               col.withMultipliedBrightness (on ? 0.55f : 0.16f), r.getX(), r.getY(), true);
            g.setGradientFill (gr); g.fillRect (r);
            g.setColour (Colours::white.withAlpha (on ? 0.16f : 0.05f));
            for (int k = 1; k < 7; ++k) g.drawEllipse (r.withSizeKeepingCentre (r.getWidth() * k / 7.0f, r.getHeight() * k / 7.0f), 0.7f);
            if (on)
            {
                g.setColour (col.withAlpha (0.35f)); g.drawRect (r.expanded (5.0f), 3.0f);
                g.setColour (Colour (0xffff2a2a)); g.drawRect (r.expanded (2.0f), 1.6f);
            }
            g.setColour (Colours::white.withAlpha (0.10f)); g.fillRect (r.withHeight (r.getHeight() * 0.28f));
        }
        // the two big knobs
        g.setOpacity (1.0f);                 // (drawImage takes the current colour's alpha)
        knobAt (g, KnobKind::aluminium, mixC, bigR, -225.0f + 270.0f * plugin.mix->getCurrentNormalisedValue());
        knobAt (g, KnobKind::aluminium, amountC, bigR, -225.0f + 270.0f * plugin.amount->getCurrentNormalisedValue());
        // the meter's red pointer
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (meterR.toNearestInt());
            const float x = meterX (plugin.meterGrV.get() ? needle.pos : needle.pos);
            g.setColour (Colour (0xffd81e1e)); g.drawLine (x + 3.0f, meterR.getY() + 2.0f, x - 3.0f, meterR.getBottom() - 2.0f, 1.8f);
        }
        // IN / GR toggle, SC FILTER (lamps: Cut left, Tilt right), POWER
        toggleReal (g, inGrC, ! plugin.meterGrV.get());
        const int sc = jlimit (0, 2, roundToInt (plugin.scFilter->getCurrentValue()));
        ledReal (g, scLedL, sc == 1, 4.5f); ledReal (g, scLedR, sc == 2, 4.5f);
        ledReal (g, powerLed, plugin.isEnabled(), 4.5f);
        if (plugin.backV.get()) paintBack (g);
        if (drag.p == plugin.amount.get() || drag.p == plugin.mix.get())       // (2026-12-26, plugins-41: these two print no value)
            if (drag.p != nullptr) MaxLook::bubble (g, (drag.p == plugin.mix.get() ? mixC : amountC).translated (0, -bigR - 16.0f), drag.p->getCurrentValueAsString(), 1.0f);
    }

    void resized() override
    {
        powerC = { 16.0f, barH * 0.5f };
        prevR = { 30.0f, 6.0f, 18.0f, 18.0f };
        presetR = { 50.0f, 5.0f, 260.0f, 20.0f };
        nextR = { 312.0f, 6.0f, 18.0f, 18.0f };
        aR = { 342.0f, 5.0f, 22.0f, 20.0f }; bR = { 368.0f, 5.0f, 22.0f, 20.0f };
        backR = { (float) W - 140.0f, 5.0f, 76.0f, 20.0f };
        undoR = { (float) W - 54.0f, 6.0f, 18.0f, 18.0f };
        redoR = { (float) W - 32.0f, 6.0f, 18.0f, 18.0f };
        amountC = at (272, 377); mixC = at (1228, 377); bigR = 104.0f * S;
        for (int i = 0; i < 5; ++i) modeR[(size_t) i] = box (463.0f + 120.0f * (float) i, 270, 553.0f + 120.0f * (float) i, 360);
        meterR = box (456, 420, 1022, 518);
        inGrC = at (743, 584);
        scSwitchR = box (232, 592, 310, 628); scLedL = at (192, 563); scLedR = at (348, 563);
        powerSwR = box (1186, 592, 1266, 628); powerLed = at (1226, 563);
        lowerR = box (100, 700, 1396, 960);
        front = {};
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        const int n = MaxATypePlugin::numPresets();
        const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
        if (prevR.contains (pos)) { plugin.loadPreset (MaxATypePlugin::nextOffered (jmax (0, cur), -1)); repaint(); return; }
        if (nextR.contains (pos)) { plugin.loadPreset (MaxATypePlugin::nextOffered (jmax (-1, cur), 1)); repaint(); return; }
        if (presetR.contains (pos))
        {
            PopupMenu m;
            for (int i = 0; i < n; ++i) if (MaxATypePlugin::isOffered (i)) m.addItem (maxdsp::atypePresets()[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (aR.contains (pos) || bR.contains (pos)) { MaxAB::switchTo (plugin, bR.contains (pos) ? 1 : 0, { "back" }); repaint(); return; }     // (2026-12-26, plugins-40)
        if (e.mods.isCommandDown())
            if (auto* p = paramAt (pos)) { MaxType::open (*this, plugin, p, pos, "Max A-Type " + p->getParameterName()); return; }
        if (backR.contains (pos)) { plugin.backV = ! plugin.backV.get(); repaint(); return; }
        if (undoR.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (pos.getDistanceFrom (powerC) < 12 || powerSwR.expanded (6).contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        for (int i = 0; i < 5; ++i)
            if (modeR[(size_t) i].expanded (4).contains (pos)) { MaxUndo::begin (plugin, "Max A-Type Mode"); plugin.mode->setParameter ((float) i, sendNotification); repaint(); return; }
        if (scSwitchR.expanded (6).contains (pos))
        {
            MaxUndo::begin (plugin, "Max A-Type SC Filter");
            plugin.scFilter->setParameter ((float) ((roundToInt (plugin.scFilter->getCurrentValue()) + 1) % 3), sendNotification); repaint(); return;
        }
        if (pos.getDistanceFrom (inGrC) < 18) { MaxUndo::begin (plugin, "Max A-Type Meter"); plugin.meterGrV = ! plugin.meterGrV.get(); repaint(); return; }
        if (plugin.backV.get())
        {
            for (auto& c : backControls())
                if (c.r.contains (pos))
                {
                    MaxUndo::begin (plugin, "Max A-Type");
                    if (c.toggle) { c.toggle(); repaint(); return; }
                    startDrag (c.p, pos, c.steps); return;
                }
        }
        if (pos.getDistanceFrom (amountC) < bigR) { MaxUndo::begin (plugin, "Max A-Type Amount"); startDrag (plugin.amount.get(), pos, 0); return; }
        if (pos.getDistanceFrom (mixC) < bigR) { MaxUndo::begin (plugin, "Max A-Type Mix"); startDrag (plugin.mix.get(), pos, 0); return; }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;
        if (drag.p == nullptr) return;
        const float dy = drag.startY - e.position.y;
        const float v = drag.steps > 0 ? drag.start + std::round (dy / 18.0f) / (float) (drag.steps - 1)
                                       : drag.start + FineDrag::up (e) * 0.005f;
        drag.p->setNormalisedParameter (jlimit (0.0f, 1.0f, v), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag.p != nullptr) drag.p->parameterChangeGestureEnd(); drag = {}; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto* p = paramAt (e.position);
        if (p == nullptr) return;
        MaxUndo::begin (plugin, "Max A-Type Default");
        if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        repaint();
    }
    te::AutomatableParameter* paramAt (Point<float> pos)
    {
        if (pos.getDistanceFrom (amountC) < bigR) return plugin.amount.get();
        if (pos.getDistanceFrom (mixC) < bigR) return plugin.mix.get();
        if (plugin.backV.get()) for (auto& c : backControls()) if (c.r.contains (pos) && c.p != nullptr) return c.p;
        return nullptr;
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override        // (2026-12-26, plugins-36)
    {
        auto* p = paramAt (e.position); const float d = Wheel::turn (w);
        if (p == nullptr || d == 0.0f || w.isInertial) return;
        const int steps = p == plugin.headroom.get() ? MaxATypePlugin::numHeadroom : 0;
        static Wheel::Steps notch;                                                     // (2026-12-26, control-18)
        const int notches = steps > 0 ? notch.turn (w) : 0;
        if (steps > 0 && notches == 0) return;
        MaxWheel::step (plugin, p, "Max A-Type " + p->getParameterName());
        p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + (steps > 0 ? (float) notches / (float) (steps - 1) : d * (e.mods.isShiftDown() ? 0.01f : 0.05f))), sendNotification);
        repaint();
    }

private:
    MaxATypePlugin& plugin;
    Image front;
    Point<float> mousePos { -100, -100 }, powerC, amountC, mixC, inGrC, scLedL, scLedR, powerLed;
    MaxUndo::Watch undoWatch; Rectangle<float> aR, bR;
    Rectangle<float> prevR, nextR, presetR, backR, undoR, redoR, meterR, scSwitchR, powerSwR, lowerR;
    std::array<Rectangle<float>, 5> modeR;
    float bigR = 60;
    MaxHW::Needle needle;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; int steps = 0; } drag;

    void startDrag (te::AutomatableParameter* p, Point<float> pos, int steps)
    {
        drag.p = p; drag.steps = steps; drag.startY = pos.y; drag.start = p->getCurrentNormalisedValue();
        p->parameterChangeGestureBegin();
    }

    // the meter: the bottom scale's marks (value -> mockup x); IN shows the input peak, GR the band gain change
    float meterX (float v) const
    {
        static const float val[] = { -60, -30, -15, -8, -4, 0, 3, 6, 8, 10, 12 };
        static const float xs[] = { 494, 547, 596, 639, 681, 741, 792, 839, 890, 937, 990 };
        float x = xs[0];
        if (v >= val[10]) x = xs[10];
        else for (int i = 0; i < 10; ++i) if (v >= val[i] && v <= val[i + 1]) { x = xs[i] + (xs[i + 1] - xs[i]) * (v - val[i]) / (val[i + 1] - val[i]); break; }
        return at (x, 0).x;
    }
    bool changedShown = false; int64 knobsShown = 0;
    void timerCallback() override
    {
        const float target = plugin.meterGrV.get() ? plugin.grShown.load() : plugin.inShown.load();
        needle.step (jlimit (-60.0f, 12.0f, target), 1.0f / 30.0f);
        repaint (meterR.expanded (4).toNearestInt());
        const bool changed = MaxPresets::changed (plugin), undo = undoWatch.moved (plugin); const auto knobs = MaxState::shown (plugin);
        if (undo || changed != changedShown || knobs != knobsShown) { changedShown = changed; knobsShown = knobs; repaint(); }      // (dsp-16: automation)
    }

    void paintBar (Graphics& g)
    {
        using namespace MaxHW;
        g.setColour (Colour (0xff141518)); g.fillRect (0, 0, W, barH);
        const Colour barText (0xffe8e8ec), barDim (0xff8a8b93);
        lamp (g, powerC, Colour (0xffff1a2e), plugin.isEnabled(), 3.6f);
        g.setFont (FontOptions (12.0f));
        g.setColour (prevR.contains (mousePos) ? barText : barDim); g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
        g.setColour (nextR.contains (mousePos) ? barText : barDim); g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
        g.setColour (Colour (0xff202127).brighter (presetR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 4);
        g.setFont (FontOptions (11.0f)); g.setColour (barText);
        g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()), presetR.reduced (10, 0), Justification::centredLeft, true);
        g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
        g.setColour (Colour (0xff202127).brighter (backR.contains (mousePos) ? 0.08f : 0.0f)); g.fillRoundedRectangle (backR, 4);
        g.setColour (plugin.backV.get() ? barText : barDim);
        g.drawText (plugin.backV.get() ? "FRONT" : "BACK", backR, Justification::centred, false);
        g.setFont (FontOptions (12.0f));
        for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", (int) plugin.state.getProperty ("abSlot", 0) == 0 }, { bR, "B", (int) plugin.state.getProperty ("abSlot", 0) == 1 } })
        {
            g.setColour (on ? Colour (0xff34353d) : Colour (0xff202127)); g.fillRoundedRectangle (r, 3); g.setFont (FontOptions (11.0f, Font::bold));
            g.setColour (on ? Colours::white : barDim); g.drawText (t, r, Justification::centred, false);
        }
        g.setFont (FontOptions (12.0f));
        g.setColour (MaxUndo::ink (plugin, false, undoR.contains (mousePos))); g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
        g.setColour (MaxUndo::ink (plugin, true, redoR.contains (mousePos))); g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);
    }

    // the back panel (in the lower slot): small knobs and two switches
    struct Ctl { const char* label; Rectangle<float> r; te::AutomatableParameter* p = nullptr; int steps = 0; std::function<void()> toggle; std::function<bool()> on; };
    std::vector<Ctl> backControls()
    {
        std::vector<Ctl> v;
        const float y = lowerR.getCentreY() + 4.0f, sz = 46.0f;
        auto knob = [&] (const char* l, float x, te::AutomatableParameter* p, int steps) { Ctl c; c.label = l; c.r = Rectangle<float> (sz, sz).withCentre ({ x, y }); c.p = p; c.steps = steps; v.push_back (c); };
        const float x0 = lowerR.getX() + 34.0f, dx = (lowerR.getWidth() - 68.0f) / 13.0f;
        Ctl ratio; ratio.label = "LIMIT"; ratio.r = Rectangle<float> (sz, sz).withCentre ({ x0, y }); ratio.toggle = [this] { plugin.limitV = ! plugin.limitV.get(); }; ratio.on = [this] { return plugin.limitV.get(); }; v.push_back (ratio);
        knob ("KNEE", x0 + dx, plugin.atkKnee.get(), 0);
        knob ("RELEASE", x0 + 2 * dx, plugin.release.get(), 0);
        knob ("LO", x0 + 3.3f * dx, plugin.gain[0].get(), 0);
        knob ("X LO", x0 + 4.3f * dx, plugin.xoverLo.get(), 0);
        knob ("LO MID", x0 + 5.3f * dx, plugin.gain[1].get(), 0);
        knob ("X MID", x0 + 6.3f * dx, plugin.xoverMid.get(), 0);
        knob ("HI MID", x0 + 7.3f * dx, plugin.gain[2].get(), 0);
        knob ("X HI", x0 + 8.3f * dx, plugin.xoverHi.get(), 0);
        knob ("HI", x0 + 9.3f * dx, plugin.gain[3].get(), 0);
        knob ("OUT", x0 + 10.6f * dx, plugin.output.get(), 0);
        knob ("HDRM", x0 + 11.6f * dx, plugin.headroom.get(), MaxATypePlugin::numHeadroom);
        Ctl link; link.label = "LINK"; link.r = Rectangle<float> (sz, sz).withCentre ({ x0 + 12.8f * dx, y }); link.toggle = [this] { plugin.linkV = ! plugin.linkV.get(); }; link.on = [this] { return plugin.linkV.get(); }; v.push_back (link);
        return v;
    }
    void paintBack (Graphics& g)
    {
        using namespace MaxHW;
        auto r = lowerR;
        // the slot: dark recessed steel
        g.setColour (Colour (0xff1d1e21)); g.fillRect (r);
        brushed (g, r.reduced (3.0f), Colour (0xff5d5f63), Colour (0xff46484c), 0.07f, 11);
        g.setColour (Colours::black.withAlpha (0.5f)); g.drawRect (r, 2.0f);
        for (auto& c : backControls())
        {
            g.setOpacity (1.0f);
            const auto ctr = c.r.getCentre();
            if (c.p != nullptr)
            {
                knobAt (g, KnobKind::aluminium, ctr, 15.0f, -225.0f + 270.0f * c.p->getCurrentNormalisedValue());
                labelAt (g, c.p->getCurrentValueAsString(), ctr.translated (0, 27.0f), Colour (0xffe9e6dc), 9.0f, 0.04f, false);
            }
            else
            {
                toggleReal (g, ctr, c.on && c.on());
                labelAt (g, c.on && c.on() ? (String (c.label) == "LIMIT" ? "LIMIT" : "ON") : (String (c.label) == "LIMIT" ? "COMP" : "OFF"),
                         ctr.translated (0, 27.0f), Colour (0xffe9e6dc), 9.0f, 0.04f, false);
            }
            labelAt (g, c.label, ctr.translated (0, -28.0f), Colour (0xfff4f1e8), 10.0f);
        }
    }

    // the static front: steel, wood, the plates, scales and labels (drawn once at 2x)
    Image buildFront() const
    {
        using namespace MaxHW;
        Image img (Image::ARGB, (int) (W * imgScale), (int) ((H - barH) * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale).translated (0, -barH * imgScale));
        const Rectangle<float> panel (0.0f, (float) barH, (float) W, (float) (H - barH));
        brushed (g, panel, Colour (0xffb9bbbe), Colour (0xff8f9195), 0.10f, 3);
        grain (g, panel, 0.04f, 5);
        // the wood cheeks
        for (float x : { 0.0f, (float) W - 18.0f })
        {
            Rectangle<float> c (x, (float) barH, 18.0f, (float) (H - barH));
            g.setGradientFill (ColourGradient (Colour (0xff4a2c18), c.getX(), 0, Colour (0xff2a170c), c.getRight(), 0, false));
            g.fillRect (c);
            Random rnd (x > 1 ? 7 : 3);
            for (int i = 0; i < 30; ++i) { g.setColour (Colours::black.withAlpha (0.15f)); const float xx = c.getX() + rnd.nextFloat() * c.getWidth(); g.drawLine (xx, c.getY(), xx + rnd.nextFloat() * 2 - 1, c.getBottom(), 0.6f); }
        }
        // the split line between the upper and the lower part
        { auto l = box (68, 684, 1428, 692); g.setColour (Colour (0xff4b4c50)); g.fillRect (l); g.setColour (Colours::white.withAlpha (0.4f)); g.fillRect (l.withHeight (1.0f).translated (0, l.getHeight())); }
        // the title plate
        { auto t = box (390, 120, 1105, 180); g.setColour (Colour (0xff111113)); g.fillRect (t); auto w = box (607, 126, 1099, 174); g.setColour (Colour (0xfff2f1ec)); g.fillRect (w);
          label (g, "MAX A-TYPE", box (395, 120, 605, 180), Colour (0xfff2f1ec), 15.0f, 0.12f);
          label (g, "MULTIBAND DYNAMIC ENHANCER", w, Colour (0xff141416), 13.0f, 0.22f); }
        // the knob rings and labels
        for (auto c : { amountC, mixC })
        {
            softShadow (g, Rectangle<float> (bigR * 2.3f, bigR * 2.3f).withCentre (c.translated (4, 8)), 0.35f);
            g.setColour (Colour (0xff17181a)); g.fillEllipse (Rectangle<float> (bigR * 2.12f, bigR * 2.12f).withCentre (c));
            Path arc; arc.addCentredArc (c.x, c.y, bigR * 1.42f, bigR * 1.42f, 0.0f, degreesToRadians (-135.0f), degreesToRadians (135.0f), true);
            g.setColour (Colour (0xff1a1b1d)); g.strokePath (arc, PathStrokeType (1.4f));
        }
        labelAt (g, "AMOUNT", at (272, 210), Colour (0xff1b1c1f), 12.0f);
        labelAt (g, "MIX", at (1228, 210), Colour (0xff1b1c1f), 12.0f);
        labelAt (g, "min", at (122, 498), Colour (0xff2a2b2e), 11.0f, 0.02f, false); labelAt (g, "max", at (424, 498), Colour (0xff2a2b2e), 11.0f, 0.02f, false);
        labelAt (g, "dry", at (1078, 498), Colour (0xff2a2b2e), 11.0f, 0.02f, false); labelAt (g, "wet", at (1380, 498), Colour (0xff2a2b2e), 11.0f, 0.02f, false);
        // the mode labels and the button well
        static const char* names[] = { "EXCITE", "EXPAND", "AIR", "CRUSH", "GATED" };
        for (int i = 0; i < 5; ++i)
        {
            const float cx = 508.0f + 120.0f * (float) i;
            labelAt (g, names[i], at (cx, 224), Colour (0xff1b1c1f), 11.5f);
            g.setColour (Colour (0xff1b1c1f)); g.fillRect (box (cx - 56, 240, cx + 56, 243));
        }
        { auto well = box (442, 254, 1054, 378); g.setColour (Colour (0xff0d0d0f)); g.fillRoundedRectangle (well, 4.0f); g.setColour (Colours::white.withAlpha (0.25f)); g.drawRoundedRectangle (well.translated (0, 1.5f), 4.0f, 0.8f); }
        // the meter: dark bezel, cream face with both scales and the red "+" range
        {
            auto bz = box (446, 410, 1032, 526); g.setColour (Colour (0xff121214)); g.fillRect (bz);
            auto face = box (456, 420, 1022, 518);
            g.setGradientFill (ColourGradient (Colour (0xfff4efe0), face.getX(), face.getY(), Colour (0xffe3dcc6), face.getX(), face.getBottom(), false));
            g.fillRect (face);
            g.setColour (Colours::black.withAlpha (0.18f)); g.fillRect (face.withHeight (6.0f));
            static const char* top[] = { "-40", "-20", "-13", "-10", "-8", "-6", "-4.5", "-3", "-2", "-1", "0" };
            static const char* bot[] = { "-60", "-30", "-15", "-8", "-4", "0", "+3", "+6", "+8", "+10", "+12" };
            static const float xs[] = { 494, 547, 596, 639, 681, 741, 792, 839, 890, 937, 990 };
            for (int i = 0; i < 11; ++i)
            {
                const bool red = i >= 5;
                labelAt (g, top[i], at (xs[i], 441), Colour (0xff1f1f21), 9.5f, 0.0f, false);
                labelAt (g, bot[i], at (xs[i], 499), red ? Colour (0xffd81e1e) : Colour (0xff1f1f21), 9.5f, 0.0f, false);
                g.setColour (Colour (0xff1f1f21)); g.drawLine (at (xs[i], 456).x, at (0, 456).y, at (xs[i], 0).x, at (0, 470).y, 1.0f);
            }
            g.setColour (Colour (0xffd81e1e)); g.fillRect (box (741, 476, 990, 480));
        }
        labelAt (g, "IN", at (692, 584), Colour (0xff1b1c1f), 11.5f); labelAt (g, "GR", at (808, 584), Colour (0xff1b1c1f), 11.5f);
        // SC FILTER and POWER: dark rocker keys
        for (auto r : { scSwitchR, powerSwR })
        {
            softShadow (g, r.translated (2, 4), 0.4f, 4);
            g.setGradientFill (ColourGradient (Colour (0xff3a3b3f), r.getX(), r.getY(), Colour (0xff141416), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 2.5f);
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillRect (r.reduced (5.0f, 0).withHeight (2.0f).translated (0, 4.0f));
        }
        labelAt (g, "SC FILTER", at (254, 660), Colour (0xff1b1c1f), 11.5f);
        labelAt (g, "POWER", at (1226, 660), Colour (0xff1b1c1f), 11.5f);
        // the lower slot and the name plate (the front; the back panel covers it when shown)
        {
            auto slot = box (188, 750, 1308, 932); g.setColour (Colour (0xff1b1c1f)); g.drawRect (slot, 2.0f);
            auto tube = box (330, 780, 1200, 892);
            g.setColour (Colour (0xff0f0f11)); g.fillRoundedRectangle (tube, 10.0f);
            auto inner = tube.reduced (14.0f, 12.0f);
            g.setGradientFill (ColourGradient (Colour (0xffeeeeee), inner.getX(), inner.getY(), Colour (0xff9a9b9e), inner.getX(), inner.getBottom(), false));
            g.fillRoundedRectangle (inner, 8.0f);
            label (g, "MAX STUDIO", inner.withWidth (inner.getWidth() * 0.45f), Colour (0xff3a3b3f), 17.0f, 0.3f);
            g.setColour (Colour (0xff3a3b3f)); g.drawLine (inner.getX() + inner.getWidth() * 0.45f, inner.getY() + 8, inner.getX() + inner.getWidth() * 0.45f, inner.getBottom() - 8, 1.2f);
            label (g, "MAX A-TYPE MULTIBAND DYNAMIC ENHANCER", inner.withTrimmedLeft (inner.getWidth() * 0.45f).withTrimmedBottom (inner.getHeight() * 0.45f).translated (0, 6), Colour (0xff1f1f21), 9.0f, 0.06f);
            label (g, "Max Studio", inner.withTrimmedLeft (inner.getWidth() * 0.45f).withTrimmedTop (inner.getHeight() * 0.5f), Colour (0xff1f1f21), 9.0f, 0.02f);
            screw (g, at (248, 834), 5.5f); screw (g, at (1252, 834), 5.5f);
        }
        return img;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxATypePlugin::createEditor() { return std::make_unique<MaxATypeEditor> (*this); }
