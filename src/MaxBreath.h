#pragma once
// Max Breath (built-in plug-in): breaths in a vocal brought down while it plays. The work is maxdsp::BreathControl
// (standard C++, the same core goes into the V2 plug-in); this file is the Tracktion plug-in and its window
// (the approved mockup design/maxbreath_mock2.png: the app's dark greys, violet only where a breath is).
#include "Common.h"
#include "MaxLook.h"
#include "MaxFresh.h"
#include "maxdsp/BreathControl.h"

class MaxBreathPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Breath"; }
    static const char* xmlTypeName;

    MaxBreathPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();

        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            // (2026-12-26, plugins-14) "50 %" is 0.5, "-12.0 dB" of Reduce is 12
            p = addParam (id, name, r, toS, r.end <= 1.0f ? std::function<float (const String&)> (MaxType::percent) : [] (const String& s) { return std::abs (MaxType::number (s)); });
            p->attachToCurrentValue (v);
        };
        add (under, underV, "under", "Under the voice", { 15.0f, 50.0f, 0.5f }, 30.0f, [] (float v) { return String (v, 1) + " dB"; });
        // "maxCut" (the id old projects keep) is now Reduce: every breath goes down at least this much (2026-11-08: the
        // old meaning - only a cap - left most breaths as they were)
        add (maxCut, maxCutV, "maxCut", "Reduce", { 0.0f, 30.0f, 0.5f }, 12.0f, [] (float v) { return "-" + String (v, 1) + " dB"; });
        add (sensitivity, sensitivityV, "sensitivity", "Sensitivity", { 0.0f, 1.0f }, 0.5f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        listenV.referTo (state, "listen", um, false);
        learnV.referTo (state, "learn", um, true);
        keepLearnt = keepAtStart();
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
    double getLatencySeconds() override                 { return maxdsp::BreathControl::lookaheadSeconds; }
    double getTailLength() const override               { return maxdsp::BreathControl::lookaheadSeconds; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        core.set (settings());
        core.prepare (info.sampleRate, info.blockSizeSamples);
        if (! learnV.get() && state.hasProperty ("learnedVoice")) core.recall ((double) state["learnedVoice"], (double) state["learnedFloor"]);
        for (auto& d : bypassLine) d.assign ((size_t) jmax (1, core.latencySamples()), 0.0f);
        bypassPos = 0;
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }
    // (2026-12-26, plugins-23) Auto-learn off holds the learnt levels: they are saved with the project
    void storeLearnt()
    {
        if (learnV.get() || ! core.learned.load() || ! (MaxState::fixed (state) || state.hasProperty ("learnedVoice"))) return;
        state.setProperty ("learnedVoice", core.voiceDb.load(), nullptr); state.setProperty ("learnedFloor", core.floorDb.load(), nullptr);
    }
    void setLearn (bool on)
    {
        learnV = on; keepLearnt = true;
        if (on) { state.removeProperty ("learnedVoice", nullptr); state.removeProperty ("learnedFloor", nullptr); }
        else if (core.learned.load()) { state.setProperty ("learnedVoice", core.voiceDb.load(), nullptr); state.setProperty ("learnedFloor", core.floorDb.load(), nullptr); }
    }
    void flushPluginStateToValueTree() override { storeLearnt(); te::Plugin::flushPluginStateToValueTree(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        ScopedNoDenormals noDenormals;
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        // the look-ahead is reported as latency even when bypassed, so bypassed the dry signal is just as late
        // (fed all the time, so switching is clean)
        const int L = core.latencySamples();
        for (auto& d : bypassLine) if ((int) d.size() != L) { d.assign ((size_t) jmax (1, L), 0.0f); bypassPos = 0; }
        if (! isEnabled())
        {
            int p = bypassPos;
            for (int i = 0; i < rc.bufferNumSamples; ++i, p = (p + 1) % (int) bypassLine[0].size())
                for (int c = 0; c < nch; ++c)
                {
                    auto& d = bypassLine[(size_t) c];
                    const float v = buf.getSample (c, rc.bufferStartSample + i);
                    buf.setSample (c, rc.bufferStartSample + i, d[(size_t) p]); d[(size_t) p] = v;
                }
            bypassPos = p;
            return;
        }
        {
            int p = bypassPos;
            for (int i = 0; i < rc.bufferNumSamples; ++i, p = (p + 1) % (int) bypassLine[0].size())
                for (int c = 0; c < nch; ++c) bypassLine[(size_t) c][(size_t) p] = buf.getSample (c, rc.bufferStartSample + i);
            bypassPos = p;
        }
        { auto s = settings(); s.listen = s.listen && ! rc.isRendering; core.set (s); }       // (2026-12-26, plugins-9: LISTEN is for the ear, never in a render)
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, underV, maxCutV, sensitivityV, listenV, learnV);
        for (auto* n : { "learnedVoice", "learnedFloor" }) if (v.hasProperty (n)) state.setProperty (n, v[n], nullptr);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    maxdsp::BreathControl::Settings settings() const
    {
        maxdsp::BreathControl::Settings s;
        s.underDb = under->getCurrentValue();
        s.reduceDb = maxCut->getCurrentValue();
        s.sensitivity = sensitivity->getCurrentValue();
        s.listen = listenV.get();
        s.learn = learnV.get(); s.keep = keepLearnt.load();
        return s;
    }

    struct Preset { const char* name; float under, maxCut, sensitivity; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Natural Vocal", 30.0f, 12.0f, 0.50f },
            { "Gentle",        24.0f,  6.0f, 0.40f },
            { "Clean Pop",     35.0f, 15.0f, 0.55f },
            { "Rap Tight",     40.0f, 20.0f, 0.60f },
            { "Podcast",       32.0f, 15.0f, 0.50f },
            { "Ballad Air",    20.0f,  4.0f, 0.45f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        MaxUndo::begin (*this, String ("Max Breath Preset: ") + p.name);
        under->setParameter (p.under, sendNotification);
        maxCut->setParameter (p.maxCut, sendNotification);
        sensitivity->setParameter (p.sensitivity, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
        MaxPresets::mark (*this);
    }
    maxdsp::BreathControl& getCore() { return core; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr under, maxCut, sensitivity;
    CachedValue<float> underV, maxCutV, sensitivityV;
    CachedValue<bool> listenV, learnV;

private:
    std::atomic<bool> keepLearnt { false };
    bool keepAtStart() const { return MaxState::fixed (state) || state.hasProperty ("learnedVoice"); }
    maxdsp::BreathControl core;
    std::array<std::vector<float>, 2> bypassLine;
    int bypassPos = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxBreathPlugin)
};

inline const char* MaxBreathPlugin::xmlTypeName = "MaxBreath";


//==============================================================================
// The Max Breath window (design/maxbreath_fresh.png, approved 2026-11-08 13:46), in the family of Max Glow: a night
// display with the analyser - the vocal's level over the last 6 s (grey = in; over each breath the original as a
// dotted ghost and what goes out in violet, the cut hanging from the top with its depth), the learnt voice level and
// the target under it (Under the voice) as two dotted guides - Auto-learn with the learnt voice and room levels on the
// left; on the frosted deck Reduce, Under the voice (big), Sensitivity, and Power / Listen as round keys.
class MaxBreathEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxBreathEditor (MaxBreathPlugin& p) : plugin (p)
    {
        setSize (720, 456);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override
    {
        using namespace MaxHW;
        if (back.isNull()) { back = buildBack(); bar.lampCol = accent; }
        g.drawImage (back, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        bar.paint (g, mousePos, plugin.isEnabled(), MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Natural Vocal").toString()),
                   (int) plugin.state.getProperty ("abSlot", 0) == 1, &plugin);

        auto& core = plugin.getCore();
        // left: Auto-learn and what it learnt
        MaxFresh::pill (g, learnR, "AUTO-LEARN", plugin.learnV.get(), accent, learnR.contains (mousePos));
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff5a5487));
        g.drawText (u8 ("VOICE & ROOM"), learnR.translated (0, 26).withHeight (10), Justification::centred, false);
        const bool learned = core.learned.load();
        g.setFont (font (8.0f, false, 0.2f));
        auto lv = [&] (const String& name, float db, float y)
        {
            g.setColour (Colour (0xff6f6896)); g.drawText (name, Rectangle<float> (24, y, 44, 12), Justification::centredLeft, false);
            g.setColour (Colour (0xffc9c2f0));
            g.drawText (learned ? dbText (db, 1) + " dB" : String (u8 ("\xe2\x80\x93")), Rectangle<float> (64, y, 70, 12), Justification::centredLeft, false);
        };
        lv ("VOICE", core.voiceDb.load(), 180);
        lv ("ROOM", core.floorDb.load(), 194);

        paintAnalyser (g, core);

        // the knobs
        for (auto& k : knobs())
            MaxFresh::knob (g, k.c, k.r, k.p->getCurrentNormalisedValue(), k.value(), k.name, k.unit, accent);
        // Power, Listen
        MaxFresh::roundKey (g, powerKey, keyR, plugin.isEnabled(), accent);
        MaxFresh::powerIcon (g, powerKey, plugin.isEnabled() ? accent : Colour (0xffa3a9c2));
        MaxFresh::roundKey (g, listenKey, keyR, plugin.listenV.get(), accent);
        MaxFresh::speakerIcon (g, listenKey, plugin.listenV.get() ? accent : Colour (0xffa3a9c2));
    }

    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        drag = {};
        if (bar.click (*this, plugin, pos)) { repaint(); return; }
        if (pos.getDistanceFrom (powerKey) < keyR + 4) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (pos.getDistanceFrom (listenKey) < keyR + 4) { MaxUndo::begin (plugin, "Max Breath Listen"); plugin.listenV = ! plugin.listenV.get(); repaint(); return; }
        if (learnR.expanded (4).contains (pos)) { MaxUndo::begin (plugin, "Max Breath Auto-learn"); plugin.setLearn (! plugin.learnV.get()); repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            if (e.mods.isCommandDown()) { MaxType::open (*this, plugin, p, pos, "Max Breath " + p->getParameterName()); return; }
            MaxUndo::begin (plugin, "Max Breath");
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
            MaxUndo::begin (plugin, "Max Breath Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position))
            MaxWheel::step (plugin, p, "Max Breath " + p->getParameterName()),
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f)), sendNotification);
    }

private:
    MaxBreathPlugin& plugin;
    const Colour accent { 0xff7a3cff };
    Image back;
    Point<float> mousePos { -100, -100 };
    MaxFresh::TopBar bar;
    const Rectangle<float> display { 0, 30, 720, 196 }, deck { 0, 226, 720, 230 };
    const Rectangle<float> learnR { 24, 100, 92, 22 };
    // the analyser's plot (window coordinates)
    static constexpr float px0 = 150, px1 = 612, pyTop = 96, pyBot = 206, dbRange = 66;
    const Point<float> powerKey { 54, 404 }, listenKey { 666, 404 };
    static constexpr float keyR = 19.0f;
    struct Drag { te::AutomatableParameter* p = nullptr; float start = 0, startY = 0; bool fine = false; } drag; MaxUndo::Watch undoWatch;
    struct K { Point<float> c; float r; te::AutomatableParameter* p; String name, unit; std::function<String()> value; String lo, hi; };

    static String dbText (float v, int dec)
    {
        const String mag = dec == 0 ? String (roundToInt (std::abs (v))) : String (std::abs (v), dec);
        if (mag == "0" || std::abs (v) < 0.05f) return dec == 0 ? String ("0") : String ("0.0");
        return (v < 0 ? MaxHW::u8 ("\xe2\x88\x92") : String()) + mag;
    }
    std::vector<K> knobs() const
    {
        const float y = 332;
        auto* u = plugin.under.get(); auto* m = plugin.maxCut.get(); auto* s = plugin.sensitivity.get();
        return { { { 205, y }, 42, m, "REDUCE", "dB", [m] { return dbText (-m->getCurrentValue(), 0); }, "0", MaxHW::u8 ("\xe2\x88\x92" "30") },
                 { { 360, y }, 62, u, "UNDER THE VOICE", "dB", [u] { return String (roundToInt (u->getCurrentValue())); }, "15", "50" },
                 { { 515, y }, 42, s, "SENSITIVITY", "%", [s] { return String (roundToInt (s->getCurrentValue() * 100.0f)); }, "0", "100" } };
    }
    te::AutomatableParameter* paramAt (Point<float> p) const
    {
        for (auto& k : knobs()) if (p.getDistanceFrom (k.c) < k.r + 8) return k.p;
        return nullptr;
    }
    static float dbY (float db) { return pyTop + (pyBot - pyTop) * jlimit (0.0f, 1.0f, -db / dbRange); }

    void paintAnalyser (Graphics& g, maxdsp::BreathControl& core)
    {
        using namespace MaxHW;
        const int N = 600, H = maxdsp::BreathControl::historySize, pos = core.historyPos.load();
        auto ent = [&] (int i) { return (pos - N + i + H * 4) % H; };
        const int cols = (int) ((px1 - px0) / 2.0f);
        std::vector<float> in ((size_t) cols + 1), out ((size_t) cols + 1), cut ((size_t) cols + 1);
        std::vector<bool> br ((size_t) cols + 1);
        for (int c = 0; c <= cols; ++c)
        {
            const int i0 = c * N / cols, i1 = jmax (i0 + 1, (c + 1) * N / cols);
            float lvl = -120.0f, gmin = 0.0f, mk = 0.0f;
            for (int i = i0; i < jmin (N, i1); ++i)
            {
                const int e = ent (i);
                lvl = jmax (lvl, core.historyLevel[e].load()); gmin = jmin (gmin, core.history[e].load()); mk = jmax (mk, core.historyMask[e].load());
            }
            in[(size_t) c] = jmax (-dbRange, lvl);
            out[(size_t) c] = jmax (-dbRange, lvl + gmin);
            cut[(size_t) c] = gmin;
            br[(size_t) c] = mk > 0.5f && gmin < -0.5f;
        }
        auto X = [] (int c) { return px0 + 2.0f * (float) c; };
        auto area = [&] (const std::vector<float>& lv, int a, int b)
        {
            Path p; p.startNewSubPath (X (a), pyBot);
            for (int c = a; c <= b; ++c) p.lineTo (X (c), dbY (lv[(size_t) c]));
            p.lineTo (X (b), pyBot); p.closeSubPath(); return p;
        };
        // what comes in
        g.setGradientFill (ColourGradient (Colour (0xffdcd8f0).withAlpha (0.55f), 0, pyTop, Colour (0xffdcd8f0).withAlpha (0.04f), 0, pyBot, false));
        g.fillPath (area (in, 0, cols));
        // the breaths: the input there covered, its outline as a dotted ghost, the output in violet, the cut on top
        for (int a = 0; a <= cols; ++a)
        {
            if (! br[(size_t) a]) continue;
            int b = a; while (b + 1 <= cols && br[(size_t) b + 1]) ++b;
            g.setColour (Colour (0xff0e0b22)); g.fillPath (area (in, a, b));
            Path ghost; ghost.startNewSubPath (X (a), dbY (in[(size_t) a]));
            for (int c = a; c <= b; ++c) ghost.lineTo (X (c), dbY (in[(size_t) c]));
            Path dashed; const float dl[] = { 2.0f, 2.0f };
            PathStrokeType (1.0f).createDashedStroke (dashed, ghost, dl, 2);
            g.setColour (Colour (0xffdcd8f0).withAlpha (0.35f)); g.fillPath (dashed);
            g.setGradientFill (ColourGradient (Colour (0xffa06eff).withAlpha (0.95f), 0, pyTop, accent.withAlpha (0.10f), 0, pyBot, false));
            g.fillPath (area (out, a, b));
            float deepest = 0; for (int c = a; c <= b; ++c) deepest = jmin (deepest, cut[(size_t) c]);
            const auto tag = Rectangle<float> (X (a), pyTop - 9, jmax (4.0f, X (b) - X (a)), 7.0f);
            g.setColour (accent.withAlpha (0.35f)); g.fillRoundedRectangle (tag.expanded (2), 4);
            g.setColour (Colour (0xff9b6bff)); g.fillRoundedRectangle (tag, 3);
            if (tag.getWidth() > 16)
            {
                g.setFont (font (7.5f, true, 0.0f)); g.setColour (Colour (0xffc9b6ff));
                g.drawText (dbText (deepest, 0), Rectangle<float> (60, 10).withCentre ({ tag.getCentreX(), pyTop + 7 }), Justification::centred, false);
            }
            a = b;
        }
        // the outline of what goes out
        {
            Path o; o.startNewSubPath (X (0), dbY (out[0]));
            for (int c = 1; c <= cols; ++c) o.lineTo (X (c), dbY (out[(size_t) c]));
            g.setColour (Colour (0xffece9fa).withAlpha (0.8f)); g.strokePath (o, PathStrokeType (1.0f));
        }
        // the guides: the voice learnt, the target under it
        if (core.learned.load())
        {
            auto guide = [&] (float db, Colour col, const String& label)
            {
                Path l; l.startNewSubPath (px0, dbY (db)); l.lineTo (px1, dbY (db));
                Path d; const float dl[] = { 4.0f, 4.0f }; PathStrokeType (1.0f).createDashedStroke (d, l, dl, 2);
                g.setColour (col); g.fillPath (d);
                g.setFont (font (7.5f, true, 0.25f));
                g.drawText (label, Rectangle<float> (px1 + 10, dbY (db) - 6, 100, 12), Justification::centredLeft, false);
            };
            const float v = core.voiceDb.load(), t = v - plugin.under->getCurrentValue();
            guide (v, Colour (0xffdcd8f0).withAlpha (0.55f), "VOICE " + dbText (v, 0));
            guide (t, Colour (0xffa07cff), "TARGET " + dbText (t, 0));
        }
        else
        {
            g.setFont (font (8.5f, true, 0.3f)); g.setColour (Colour (0xff8a80b8));
            g.drawText ("LEARNING THE VOICE", Rectangle<float> (px0, pyTop, px1 - px0, pyBot - pyTop), Justification::centred, false);
        }
    }

    Image buildBack() const
    {
        using namespace MaxHW;
        const int W = getWidth(), H = getHeight();
        Image img (Image::ARGB, (int) (W * imgScale), (int) (H * imgScale), true);
        Graphics g (img);
        g.addTransform (AffineTransform::scale (imgScale));
        MaxFresh::paintBar (g, W);
        MaxFresh::paintDisplay (g, display, Colour (0xff22164a), Colour (0xff0d0b22));
        MaxFresh::title (g, display, "M A X   B R E A T H", "BREATH CONTROL", Colour (0xff8a80b8));
        // the analyser's grid and its dB numbers (left of the plot), the caption under it
        g.setFont (FontOptions (8.0f));
        for (float db : { 0.0f, -20.0f, -40.0f, -60.0f })
        {
            g.setColour (Colour (0xffaa96ff).withAlpha (0.08f)); g.fillRect (px0, dbY (db), px1 - px0, 1.0f);
            g.setColour (Colour (0xff5a5487));
            g.drawText (db == 0 ? String ("0") : u8 ("\xe2\x88\x92") + String ((int) -db), Rectangle<float> (px0 - 36, dbY (db) - 6, 30, 12), Justification::centredRight, false);
        }
        g.setFont (font (7.5f, true, 0.4f)); g.setColour (Colour (0xff5f5890));
        g.drawText (u8 ("ANALYSER \xc2\xb7 6 s"), Rectangle<float> (px0, pyBot + 6, px1 - px0, 10), Justification::centred, false);
        MaxFresh::paintDeck (g, deck, Colour (0xffebe9f6), Colour (0xffdcd9ee));
        // the scale ends under the knobs, the key captions
        g.setFont (FontOptions (9.0f)); g.setColour (Colour (0xff918db2));
        for (auto& k : knobs())
        {
            const float yy = k.c.y + k.r + 8;
            g.drawText (k.lo, Rectangle<float> (40, 12).withCentre ({ k.c.x - k.r * 0.85f, yy }), Justification::centred, false);
            g.drawText (k.hi, Rectangle<float> (40, 12).withCentre ({ k.c.x + k.r * 0.85f, yy }), Justification::centred, false);
        }
        MaxFresh::keyCaption (g, powerKey, keyR, "POWER");
        MaxFresh::keyCaption (g, listenKey, keyR, "LISTEN");
        return img;
    }

    int lastPos = -1; float lastSig = -1;
    void timerCallback() override
    {
        auto& core = plugin.getCore();
        const int p = core.historyPos.load();
        if (p != lastPos) { lastPos = p; repaint (display.toNearestInt()); }
        const float sig = plugin.under->getCurrentNormalisedValue() + plugin.maxCut->getCurrentNormalisedValue() * 3.0f + plugin.sensitivity->getCurrentNormalisedValue() * 7.0f
                        + (plugin.listenV.get() ? 100.0f : 0.0f) + (plugin.learnV.get() ? 200.0f : 0.0f) + (plugin.isEnabled() ? 400.0f : 0.0f)
                        + (core.learned.load() ? 800.0f : 0.0f) + (MaxPresets::changed (plugin) ? 50.0f : 0.0f) + (undoWatch.moved (plugin) ? 25.0f : 0.0f) + std::round (core.voiceDb.load() * 10.0f) * 1000.0f + std::round (core.floorDb.load()) * 1.0e6f;
        if (sig != lastSig) { lastSig = sig; repaint(); }
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxBreathPlugin::createEditor() { return std::make_unique<MaxBreathEditor> (*this); }
