#pragma once
// Max Breath (built-in plug-in): breaths in a vocal brought down while it plays. The work is mspitch::BreathControl
// (standard C++, the same core goes into the V2 plug-in); this file is the Tracktion plug-in and its window
// (the approved mockup design/maxbreath_mock2.png: the app's dark greys, violet only where a breath is).
#include "Common.h"
#include "MaxLook.h"
#include "mspitch/dsp/BreathControl.h"

class MaxBreathPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Breath"; }
    static const char* xmlTypeName;

    MaxBreathPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, num);
            p->attachToCurrentValue (v);
        };
        add (under, underV, "under", "Under the voice", { 15.0f, 50.0f, 0.5f }, 30.0f, [] (float v) { return String (v, 1) + " dB"; });
        add (maxCut, maxCutV, "maxCut", "Max cut", { 0.0f, 30.0f, 0.5f }, 24.0f, [] (float v) { return "-" + String (v, 1) + " dB"; });
        add (sensitivity, sensitivityV, "sensitivity", "Sensitivity", { 0.0f, 1.0f }, 0.5f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
        listenV.referTo (state, "listen", um, false);
        learnV.referTo (state, "learn", um, true);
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
    double getLatencySeconds() override                 { return mspitch::BreathControl::lookaheadSeconds; }
    double getTailLength() const override               { return mspitch::BreathControl::lookaheadSeconds; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        core.set (settings());
        core.prepare (info.sampleRate, info.blockSizeSamples);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;
        core.set (settings());
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        core.process (ch, nch, rc.bufferNumSamples);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, underV, maxCutV, sensitivityV, listenV, learnV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    mspitch::BreathControl::Settings settings() const
    {
        mspitch::BreathControl::Settings s;
        s.underDb = under->getCurrentValue();
        s.maxCutDb = maxCut->getCurrentValue();
        s.sensitivity = sensitivity->getCurrentValue();
        s.listen = listenV.get();
        s.learn = learnV.get();
        return s;
    }

    struct Preset { const char* name; float under, maxCut, sensitivity; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Natural Vocal", 30.0f, 24.0f, 0.50f },
            { "Gentle",        24.0f, 12.0f, 0.40f },
            { "Clean Pop",     35.0f, 24.0f, 0.55f },
            { "Rap Tight",     40.0f, 30.0f, 0.60f },
            { "Podcast",       32.0f, 24.0f, 0.50f },
            { "Ballad Air",    20.0f, 10.0f, 0.45f },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        edit.getUndoManager().beginNewTransaction (String ("Max Breath Preset: ") + p.name);
        under->setParameter (p.under, sendNotification);
        maxCut->setParameter (p.maxCut, sendNotification);
        sensitivity->setParameter (p.sensitivity, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        state.setProperty ("presetIndex", i, nullptr);
    }
    mspitch::BreathControl& getCore() { return core; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr under, maxCut, sensitivity;
    CachedValue<float> underV, maxCutV, sensitivityV;
    CachedValue<bool> listenV, learnV;

private:
    mspitch::BreathControl core;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxBreathPlugin)
};

inline const char* MaxBreathPlugin::xmlTypeName = "MaxBreath";


//==============================================================================
// The window (design/maxbreath_mock2.png): a top bar (presets, A | B, undo, power), the breath level as a big orb with
// a lit ring, Max cut and Sensitivity, a live Breath map, four numbers, Listen and Auto-learn. Everything moves softly
// (30 frames a second): the ring eases to its value, the orb breathes with the voice and glows when a breath is taken
// down, new breaths fade in on the map, the AI light blinks while it is still learning the voice.
class MaxBreathEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxBreathEditor (MaxBreathPlugin& p) : plugin (p)
    {
        constrainer.setMinimumSize (900, 560);
        setSize (984, 600);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    // the app's dark theme greys; violet = a breath
    struct C
    {
        static Colour win()    { return Colour (0xff1d1d1d); }
        static Colour bar()    { return Colour (0xff262626); }
        static Colour card()   { return Colour (0xff141414); }
        static Colour well()   { return Colour (0xff1a1a1a); }
        static Colour edge()   { return Colour (0xff2a2a2a); }
        static Colour edge2()  { return Colour (0xff3a3a3a); }
        static Colour text()   { return Colour (0xffeaeaea); }
        static Colour text2()  { return Colour (0xffb6b6b6); }
        static Colour text3()  { return Colour (0xff868686); }
        static Colour violet() { return Colour (0xff9d7bff); }
        static Colour lav()    { return Colour (0xffb9a7ff); }
        static Colour green()  { return Colour (0xff4cc37a); }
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
            aiB = t.removeFromRight (190);
            titleR = t;
        }
        auto b = r.reduced (18.0f);
        leftCard = b.removeFromLeft (jmin (340.0f, b.getWidth() * 0.36f)); b.removeFromLeft (18.0f);
        actions = b.removeFromBottom (52.0f); b.removeFromBottom (14.0f);
        stats = b.removeFromBottom (72.0f); b.removeFromBottom (14.0f);
        mapCard = b;
        {
            auto a = actions;
            listenB = a.removeFromLeft ((a.getWidth() - 12.0f) * 0.5f); a.removeFromLeft (12.0f);
            learnB = a;
        }
        {
            auto l = leftCard.reduced (18.0f);
            leftHead = l.removeFromTop (20.0f);
            note = l.removeFromBottom (40.0f); l.removeFromBottom (12.0f);
            auto minis = l.removeFromBottom (62.0f); l.removeFromBottom (12.0f);
            maxCutB = minis.removeFromLeft ((minis.getWidth() - 14.0f) * 0.5f); minis.removeFromLeft (14.0f);
            sensB = minis;
            const float d = jmin (l.getWidth(), l.getHeight()) - 6.0f;
            orbArea = l.withSizeKeepingCentre (d, d);
        }
        {
            auto m = mapCard.reduced (18.0f, 16.0f);
            mapHead = m.removeFromTop (30.0f);
            segB = mapHead.withLeft (mapHead.getRight() - 132.0f).withSizeKeepingCentre (132.0f, 28.0f);
            m.removeFromTop (8.0f);
            tagsRow = m.removeFromBottom (30.0f);
            mapArea = m;
        }
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        auto& core = plugin.getCore();
        g.fillAll (C::win());
        // a faint violet light behind the orb
        {
            const auto c = orbArea.getCentre();
            ColourGradient gl (C::violet().withAlpha (0.07f), c.x, c.y, C::violet().withAlpha (0.0f), c.x + 300.0f, c.y, true);
            g.setGradientFill (gl); g.fillEllipse (Rectangle<float> (600, 600).withCentre (c));
        }
        paintTop (g, core);
        paintLeft (g);
        paintMap (g, core);
        paintStats (g, core);
        paintActions (g);
    }

    //==========================================================================
    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        auto& um = plugin.edit.getUndoManager();
        drag = {};
        if (prevB.contains (pos) || nextB.contains (pos))
        {
            const int n = (int) MaxBreathPlugin::presets().size();
            int i = (int) plugin.state.getProperty ("presetIndex", -1);
            i = ((i < 0 ? 0 : i) + (prevB.contains (pos) ? n - 1 : 1)) % n;
            plugin.loadPreset (i); repaint(); return;
        }
        if (presetB.contains (pos))
        {
            PopupMenu m;
            const auto& ps = MaxBreathPlugin::presets();
            const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
            for (int i = 0; i < (int) ps.size(); ++i) m.addItem (ps[(size_t) i].name, true, i == cur, [this, i] { plugin.loadPreset (i); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (abB.contains (pos)) { switchAB(); repaint(); return; }
        if (undoB.contains (pos)) { um.undo(); repaint(); return; }
        if (redoB.contains (pos)) { um.redo(); repaint(); return; }
        if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (listenB.contains (pos)) { um.beginNewTransaction ("Max Breath Listen"); plugin.listenV = ! plugin.listenV.get(); repaint(); return; }
        if (learnB.contains (pos)) { um.beginNewTransaction ("Max Breath Auto-learn"); plugin.learnV = ! plugin.learnV.get(); repaint(); return; }
        for (int i = 0; i < 3; ++i)
            if (segItems[(size_t) i].contains (pos)) { plugin.state.setProperty ("mapSeconds", segSeconds (i), nullptr); repaint(); return; }
        if (auto* p = paramAt (pos))
        {
            um.beginNewTransaction ("Max Breath " + p->getParameterName());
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
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (drag.p != nullptr) drag.p->parameterChangeGestureEnd();
        drag = {};
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* p = paramAt (e.position))
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max Breath Default");
            if (auto d = p->getDefaultValue()) p->setParameter (*d, sendNotification);
            repaint();
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (auto* p = paramAt (e.position))
        {
            const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
            p->setNormalisedParameter (jlimit (0.0f, 1.0f, p->getCurrentNormalisedValue() + step), sendNotification);
            repaint();
        }
    }

private:
    MaxBreathPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<float> topBar, prevB, nextB, presetB, titleR, aiB, abB, undoB, redoB, powerB;
    Rectangle<float> leftCard, leftHead, orbArea, maxCutB, sensB, note;
    Rectangle<float> mapCard, mapHead, segB, mapArea, tagsRow, stats, actions, listenB, learnB;
    std::array<Rectangle<float>, 3> segItems;
    Point<float> mousePos { -100, -100 };
    struct Drag { te::AutomatableParameter* p = nullptr; float startY = 0, start = 0; } drag;
    // motion
    MaxLook::Smooth ringS, maxCutS, sensS, glowS, waveS, breathGlowS, listenS, learnS;
    std::map<int, MaxLook::Smooth> hovers;
    double t = 0.0;

    static int segSeconds (int i) { return i == 0 ? 3 : i == 1 ? 6 : 12; }
    int mapSeconds() const { const int s = (int) plugin.state.getProperty ("mapSeconds", 6); return s == 3 || s == 12 ? s : 6; }

    te::AutomatableParameter* paramAt (Point<float> pos) const
    {
        if (pos.getDistanceFrom (orbArea.getCentre()) < orbArea.getWidth() * 0.5f) return plugin.under.get();
        if (maxCutB.contains (pos)) return plugin.maxCut.get();
        if (sensB.contains (pos)) return plugin.sensitivity.get();
        return nullptr;
    }
    float hov (int id, Rectangle<float> r) { auto& s = hovers[id]; (void) r; return s.v; }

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
    static String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }
    static void caps (Graphics& g, const String& s, Rectangle<float> r, Colour c, float size = 10.5f, Justification j = Justification::centredLeft)
    {
        g.setColour (c); g.setFont (MaxLook::caps (size, 0.18f)); g.drawText (s.toUpperCase(), r, j, false);
    }
    static String dbText (float v, int decimals = 1)
    {
        if (std::abs (v) < 0.05f) return "0";
        const String num = decimals <= 0 ? String (roundToInt (std::abs (v))) : String (std::abs (v), decimals);
        return (v < 0 ? String (CharPointer_UTF8 ("\xe2\x88\x92")) : String ("+")) + num;
    }

    //==========================================================================
    void paintTop (Graphics& g, mspitch::BreathControl& core)
    {
        using namespace MaxLook;
        g.setColour (C::bar()); g.fillRect (topBar);
        g.setColour (C::edge()); g.fillRect (topBar.removeFromBottom (1.0f));
        auto iconPill = [&] (Rectangle<float> r, Icon ic, int id, bool lit = false)
        {
            pill (g, r, hov (id, r));
            drawIcon (g, ic, r.getCentre(), lit ? C::lav() : C::text2().interpolatedWith (C::text(), hov (id, r)));
        };
        iconPill (prevB, Icon::prev, 1); iconPill (nextB, Icon::next, 2);
        pill (g, presetB, hov (3, presetB));
        g.setColour (C::text()); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (plugin.state.getProperty ("presetName", "Natural Vocal").toString(), presetB.reduced (14, 0), Justification::centredLeft, true);
        g.setColour (C::text3()); g.drawText (String (CharPointer_UTF8 ("\xe2\x96\xbe")), presetB.reduced (12, 0), Justification::centredRight, false);
        // the title: MAX in white, BREATH in lavender
        {
            auto f = MaxLook::caps (14.0f, 0.32f);
            const String a ("MAX "), b ("BREATH");
            const float wa = GlyphArrangement::getStringWidth (f, a), wb = GlyphArrangement::getStringWidth (f, b);
            const float x = titleR.getCentreX() - (wa + wb) * 0.5f;
            g.setFont (f);
            g.setColour (C::text()); g.drawText (a, Rectangle<float> (x, titleR.getY(), wa + 4, titleR.getHeight()), Justification::centredLeft, false);
            g.setColour (C::lav()); g.drawText (b, Rectangle<float> (x + wa, titleR.getY(), wb + 8, titleR.getHeight()), Justification::centredLeft, false);
        }
        // AI: blinks while it learns the voice, steady once it knows it
        {
            pill (g, aiB, hov (4, aiB));
            const bool learned = core.learned.load();
            const bool held = ! plugin.learnV.get();
            const float a = learned ? 1.0f : 0.35f + 0.65f * (0.5f + 0.5f * (float) std::sin (t * 6.0));
            const auto dotC = (held ? C::text3() : learned ? C::green() : C::lav()).withAlpha (a);
            const auto dc = Point<float> (aiB.getX() + 18.0f, aiB.getCentreY());
            g.setColour (dotC.withAlpha (0.25f * a)); g.fillEllipse (Rectangle<float> (14, 14).withCentre (dc));
            g.setColour (dotC); g.fillEllipse (Rectangle<float> (7, 7).withCentre (dc));
            caps (g, held ? u8 ("AI \xc2\xb7 levels held") : learned ? u8 ("AI \xc2\xb7 voice learned") : u8 ("AI \xc2\xb7 learning voice"),
                  aiB.withTrimmedLeft (30.0f), C::text(), 10.5f);
        }
        pill (g, abB, hov (5, abB));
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

    void paintLeft (Graphics& g)
    {
        card (g, leftCard);
        g.setColour (C::text3()); g.fillEllipse (Rectangle<float> (7, 7).withCentre ({ leftHead.getX() + 4.0f, leftHead.getCentreY() }));
        caps (g, "Breath level", leftHead.withTrimmedLeft (16.0f), C::text2());
        caps (g, u8 ("drag \xc2\xb7 scroll"), leftHead, C::text3(), 10.5f, Justification::centredRight);

        // the ring: 48 ticks over 270 degrees, lit up to the value (eased), the last ones brighter, a white handle
        const auto c = orbArea.getCentre();
        const float R = orbArea.getWidth() * 0.5f;
        const int n = 48;
        const float lit = ringS.v * (float) (n - 1);
        const float a0 = degreesToRadians (-225.0f), span = degreesToRadians (270.0f);
        for (int i = 0; i < n; ++i)
        {
            const float a = a0 + span * (float) i / (float) (n - 1);
            const float r1 = R * 0.905f, r2 = R * 0.975f;
            const float on = jlimit (0.0f, 1.0f, lit - (float) i + 1.0f);
            const bool tip = (float) i > lit - 3.0f;
            const auto col = C::edge2().interpolatedWith (tip ? Colour (0xffe2d8ff) : C::violet(), on);
            g.setColour (col);
            g.drawLine ({ c.x + r1 * std::cos (a), c.y + r1 * std::sin (a), c.x + r2 * std::cos (a), c.y + r2 * std::sin (a) }, 4.0f * R / 130.0f);
        }
        {
            const float ah = a0 + span * ringS.v, rr = R * 0.94f;
            const Point<float> hp (c.x + rr * std::cos (ah), c.y + rr * std::sin (ah));
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillEllipse (Rectangle<float> (20, 20).withCentre (hp));
            g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (11, 11).withCentre (hp));
        }
        // the orb: graphite, a violet glow that breathes with the voice and lifts when a breath is taken down
        const float ro = R * 0.77f;
        auto orb = Rectangle<float> (ro * 2, ro * 2).withCentre (c);
        {
            const float glow = 0.10f + 0.10f * glowS.v + 0.25f * breathGlowS.v + 0.06f * hov (20, orb);
            for (int k = 6; k >= 1; --k)
            {
                g.setColour (C::violet().withAlpha (glow * 0.16f));
                g.fillEllipse (orb.expanded ((float) k * 2.6f));
            }
            ColourGradient og (Colour (0xff3a3a3e), c.x - ro * 0.3f, c.y - ro * 0.45f, Colour (0xff181819), c.x + ro * 0.7f, c.y + ro * 0.9f, true);
            og.addColour (0.6, Colour (0xff242426));
            g.setGradientFill (og); g.fillEllipse (orb);
            g.setColour (Colour (0xff4a4a4a)); g.drawEllipse (orb.reduced (0.75f), 1.5f);
        }
        // a breathing wave inside
        {
            Path w;
            const float amp = ro * (0.03f + 0.07f * waveS.v), y0 = c.y + ro * 0.38f;
            for (float x = -ro * 0.7f; x <= ro * 0.7f; x += 2.0f)
            {
                const float y = y0 + amp * std::sin (x / (ro * 0.09f) + (float) t * 2.2f) * std::cos (x / (ro * 0.45f));
                if (x <= -ro * 0.7f) w.startNewSubPath (c.x + x, y); else w.lineTo (c.x + x, y);
            }
            g.setColour (C::lav().withAlpha (0.55f)); g.strokePath (w, PathStrokeType (2.0f));
        }
        const float k = ro / 100.0f;
        caps (g, "Under the voice", Rectangle<float> (orb.getWidth(), 16).withCentre ({ c.x, c.y - ro * 0.38f }), C::text2(), 10.5f * k, Justification::centred);
        {
            const String v (roundToInt (plugin.under->getCurrentValue() * 2.0f) % 2 == 0 ? String (roundToInt (plugin.under->getCurrentValue())) : String (plugin.under->getCurrentValue(), 1));
            auto f = FontOptions (UI::fs (46.0f * k), Font::bold);
            g.setFont (f); g.setColour (C::text());
            g.drawText (v, Rectangle<float> (orb.getWidth(), 56 * k).withCentre ({ c.x, c.y - 2.0f * k }), Justification::centred, false);
            const float w = GlyphArrangement::getStringWidth (Font (f), v);
            g.setFont (FontOptions (UI::fs (16.0f * k), Font::bold)); g.setColour (C::text2());
            g.drawText ("dB", Rectangle<float> (c.x + w * 0.5f + 6.0f * k, c.y - 6.0f * k, 40.0f * k, 22.0f * k), Justification::centredLeft, false);
        }
        caps (g, plugin.listenV.get() ? "Listening to breaths" : u8 ("Even \xc2\xb7 natural"), Rectangle<float> (orb.getWidth(), 16).withCentre ({ c.x, c.y + ro * 0.62f }),
              plugin.listenV.get() ? C::lav() : C::text3(), 10.0f * k, Justification::centred);

        // the two small ones
        auto mini = [&] (Rectangle<float> r, float frac, const String& value, const String& name, int id)
        {
            card (g, r, 14.0f, C::win(), C::edge().brighter (0.3f * hov (id, r)));
            auto kr = Rectangle<float> (40, 40).withCentre ({ r.getX() + 32.0f, r.getCentreY() });
            const float a1 = MathConstants<float>::pi * 1.25f, a2 = MathConstants<float>::pi * 2.75f;
            Path bg; bg.addCentredArc (kr.getCentreX(), kr.getCentreY(), 15, 15, 0, a1, a2, true);
            g.setColour (Colour (0xff333333)); g.strokePath (bg, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            Path fg; fg.addCentredArc (kr.getCentreX(), kr.getCentreY(), 15, 15, 0, a1, a1 + (a2 - a1) * jlimit (0.001f, 1.0f, frac), true);
            g.setColour (C::violet()); g.strokePath (fg, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (C::edge()); g.fillEllipse (Rectangle<float> (18, 18).withCentre (kr.getCentre()));
            auto tr = r.withTrimmedLeft (58.0f);
            g.setColour (C::text()); g.setFont (FontOptions (UI::fs (17.0f), Font::bold));
            g.drawText (value, tr.withTrimmedBottom (tr.getHeight() * 0.42f), Justification::bottomLeft, false);
            caps (g, name, tr.withTrimmedTop (tr.getHeight() * 0.58f).withHeight (16), C::text3(), 9.5f, Justification::topLeft);
        };
        mini (maxCutB, maxCutS.v, String (CharPointer_UTF8 ("\xe2\x88\x92")) + String (plugin.maxCut->getCurrentValue(), 0) + " dB", "Max cut", 21);
        mini (sensB, sensS.v, String (roundToInt (plugin.sensitivity->getCurrentValue() * 100.0f)) + " %", "Sensitivity", 22);
        g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawFittedText (String (CharPointer_UTF8 ("A breath is never removed \xe2\x80\x94 only brought down,\nwith soft edges, so the phrase still breathes.")),
                          note.toNearestInt(), Justification::centred, 2);
    }

    void paintMap (Graphics& g, mspitch::BreathControl& core)
    {
        card (g, mapCard);
        caps (g, "Breath map", mapHead.withWidth (120), C::text2());
        g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText ("last " + String (mapSeconds()) + " s " + String (CharPointer_UTF8 ("\xc2\xb7")) + " live", mapHead.withTrimmedLeft (124).withWidth (140), Justification::centredLeft, false);
        {
            pill (g, segB, 0.0f, C::win(), C::edge());
            auto s = segB.reduced (3.0f);
            const float w = s.getWidth() / 3.0f;
            for (int i = 0; i < 3; ++i)
            {
                auto ir = s.removeFromLeft (w);
                segItems[(size_t) i] = ir;
                const bool on = segSeconds (i) == mapSeconds();
                if (on) { g.setColour (C::edge2()); g.fillRoundedRectangle (ir, ir.getHeight() * 0.5f); }
                g.setColour (on ? C::text() : C::text3()); g.setFont (FontOptions (UI::fs (11.0f), on ? Font::bold : Font::plain));
                g.drawText (String (segSeconds (i)) + " s", ir, Justification::centred, false);
            }
        }
        // the history, oldest on the left; the newest column is what is heard now
        const int N = mapSeconds() * 100, H = mspitch::BreathControl::historySize, pos = core.historyPos.load();
        auto ent = [&] (int i) { return (pos - N + i + H * 4) % H; };
        const float top = mapArea.getY(), bot = mapArea.getBottom(), mid = (top + bot) * 0.5f + 8.0f, half = (bot - top) * 0.5f - 14.0f;
        auto ampOf = [&] (float db) { return half * jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        const float x0 = mapArea.getX(), W = mapArea.getWidth();
        auto xOf = [&] (int i) { return x0 + W * (float) i / (float) N; };
        // breath capsules (a mask run) with their deepest cut
        struct Run { int a, b; float minDb; };
        std::vector<Run> runs;
        for (int i = 0; i < N; ++i)
        {
            const int e = ent (i);
            if (core.historyMask[e].load() > 0.5f)
            {
                if (runs.empty() || runs.back().b != i - 1) runs.push_back ({ i, i, 0.0f });
                runs.back().b = i; runs.back().minDb = jmin (runs.back().minDb, core.history[e].load());
            }
        }
        for (auto& r : runs)
        {
            auto cap = Rectangle<float> (xOf (r.a) - 3.0f, top, xOf (r.b + 1) - xOf (r.a) + 6.0f, bot - top);
            // a new breath fades in as it comes in from the right
            const float fade = jlimit (0.0f, 1.0f, (x0 + W - cap.getRight() + 50.0f) / 60.0f);
            g.setGradientFill (ColourGradient (C::violet().withAlpha (0.34f * fade), 0, top, C::violet().withAlpha (0.04f * fade), 0, bot, false));
            g.fillRoundedRectangle (cap, jmin (12.0f, cap.getWidth() * 0.5f));
            g.setColour (C::lav().withAlpha (0.45f * fade)); g.drawRoundedRectangle (cap.reduced (0.5f), jmin (12.0f, cap.getWidth() * 0.5f), 1.0f);
            auto tag = Rectangle<float> (58, 22).withCentre ({ cap.getCentreX(), tagsRow.getCentreY() });
            tag.setX (jlimit (mapArea.getX(), mapArea.getRight() - tag.getWidth(), tag.getX()));
            g.setColour (C::violet().withAlpha (0.25f * fade)); g.fillRoundedRectangle (tag.expanded (3.0f), 14.0f);
            g.setColour (Colour (0xff2b2540).withAlpha (fade)); g.fillRoundedRectangle (tag, 11.0f);
            g.setColour (C::lav().withAlpha (0.7f * fade)); g.drawRoundedRectangle (tag.reduced (0.5f), 11.0f, 1.0f);
            g.setColour (Colour (0xffe9e2ff).withAlpha (fade)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (dbText (r.minDb) + " dB", tag, Justification::centred, false);
        }
        // the waveform: one bar every 3 px (the loudest 10 ms in it), violet inside a breath
        for (float x = x0; x < x0 + W - 1.0f; x += 3.0f)
        {
            const int i0 = (int) ((x - x0) / W * (float) N), i1 = jmax (i0 + 1, (int) ((x + 3.0f - x0) / W * (float) N));
            float pk = -100.0f, mk = 0.0f;
            for (int i = i0; i < jmin (N, i1); ++i) { const int e = ent (i); pk = jmax (pk, core.historyPeak[e].load()); mk = jmax (mk, core.historyMask[e].load()); }
            const float a = ampOf (pk);
            if (a < 0.5f) continue;
            g.setColour (mk > 0.5f ? Colour (0xffc9b9ff) : Colour (0xffd6d6d6).withAlpha (0.85f));
            g.fillRoundedRectangle (x, mid - a, 2.0f, a * 2.0f, 1.0f);
        }
        // the gain line: 0 dB at the top, a dip where a breath is taken down
        {
            Path gp;
            const float gy0 = top + 4.0f, depth = (bot - top) * 0.4f / 30.0f;
            for (int i = 0; i < N; i += 2)
            {
                const float y = gy0 + depth * jlimit (0.0f, 30.0f, -core.history[ent (i)].load());
                if (i == 0) gp.startNewSubPath (xOf (i), y); else gp.lineTo (xOf (i), y);
            }
            g.setColour (Colours::white.withAlpha (0.10f)); g.strokePath (gp, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (C::text()); g.strokePath (gp, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        // the voice level and where the breaths go
        if (core.learned.load())
        {
            const float vdb = core.voiceDb.load(), tdb = vdb - plugin.under->getCurrentValue();
            const float yv = mid - ampOf (vdb + 3.0f), yt = mid - ampOf (tdb + 3.0f);
            g.setColour (Colours::white.withAlpha (0.10f)); g.drawHorizontalLine ((int) yv, x0, x0 + W);
            const float dash[] = { 4.0f, 5.0f };
            g.setColour (C::lav().withAlpha (0.45f)); g.drawDashedLine ({ x0, yt, x0 + W, yt }, dash, 2, 1.0f);
            auto label = [&] (const String& s, float y, Colour col)
            {
                auto f = MaxLook::caps (10.0f, 0.12f);
                auto r = Rectangle<float> (GlyphArrangement::getStringWidth (f, s) + 16.0f, 20.0f).withPosition (x0 + 4.0f, y);
                g.setColour (C::win()); g.fillRoundedRectangle (r, 9.0f);
                g.setColour (C::edge2()); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f);
                g.setColour (col); g.setFont (f); g.drawText (s, r, Justification::centred, false);
            };
            label ("VOICE " + dbText (vdb, 0) + " dB", yv - 22.0f, C::text2());
            label (u8 ("BREATHS \xe2\x86\x92 ") + dbText (tdb, 0) + " dB", yt + 4.0f, C::lav());
        }
        else
        {
            g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Play the vocal: it learns the voice in about a second of singing", mapArea, Justification::centred, false);
        }
        g.setColour (Colours::white.withAlpha (0.5f)); g.drawVerticalLine ((int) (x0 + W - 1.0f), top, bot);
    }

    void paintStats (Graphics& g, mspitch::BreathControl& core)
    {
        const float w = (stats.getWidth() - 36.0f) / 4.0f;
        auto s = stats;
        auto one = [&] (const String& name, const String& value, const String& unit)
        {
            auto r = s.removeFromLeft (w); s.removeFromLeft (12.0f);
            card (g, r, 16.0f);
            auto in = r.reduced (16.0f, 12.0f);
            caps (g, name, in.removeFromTop (14.0f), C::text3(), 10.5f);
            auto f = FontOptions (UI::fs (22.0f), Font::bold);
            g.setFont (f); g.setColour (C::text());
            g.drawText (value, in, Justification::bottomLeft, false);
            if (unit.isNotEmpty())
            {
                const float vw = GlyphArrangement::getStringWidth (Font (f), value);
                g.setFont (FontOptions (UI::fs (12.0f))); g.setColour (C::text3());
                g.drawText (unit, in.withTrimmedLeft (vw + 4.0f).withTrimmedBottom (3.0f), Justification::bottomLeft, false);
            }
        };
        const bool learned = core.learned.load();
        const String dash (CharPointer_UTF8 ("\xe2\x80\x94"));
        const int n = core.breathsFound.load();
        one ("Breaths", String (n), {});
        one ("Avg cut", n > 0 ? dbText (core.avgCutDb.load()) : dash, n > 0 ? "dB" : "");
        one ("Voice", learned ? dbText (core.voiceDb.load()) : dash, learned ? "dB" : "");
        one ("Room", learned ? dbText (core.floorDb.load(), 0) : dash, learned ? "dB" : "");
    }

    void paintActions (Graphics& g)
    {
        auto toggle = [&] (Rectangle<float> r, bool on, float slide, const String& title, const String& sub, int icon, int id)
        {
            const float h = hov (id, r);
            card (g, r, 14.0f, on ? C::win() : C::card(), (on ? Colour (0xff4a4a4a) : C::edge()).brighter (0.25f * h));
            // icon
            const auto ic = Point<float> (r.getX() + 26.0f, r.getCentreY());
            g.setColour (C::lav());
            if (icon == 0)
            {
                const float hs[] = { 2, 8, 14, 6, 2 };
                for (int i = 0; i < 5; ++i) g.fillRoundedRectangle (ic.x - 8.0f + 4.0f * (float) i - 1.0f, ic.y - hs[i] * 0.5f - 1.0f, 2.0f, hs[i] + 2.0f, 1.0f);
            }
            else
            {
                Path p; p.addStar (ic, 4, 2.2f, 8.5f, 0.0f);
                g.fillPath (p);
            }
            auto tr = r.withTrimmedLeft (52.0f).withTrimmedRight (60.0f);
            g.setColour (C::text()); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (title, tr.withTrimmedBottom (tr.getHeight() * 0.5f), Justification::bottomLeft, false);
            g.setColour (C::text3()); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (sub, tr.withTrimmedTop (tr.getHeight() * 0.5f + 1.0f), Justification::topLeft, false);
            // the switch slides
            auto sw = Rectangle<float> (34, 20).withCentre ({ r.getRight() - 34.0f, r.getCentreY() });
            g.setColour (C::edge2().interpolatedWith (C::violet(), slide)); g.fillRoundedRectangle (sw, 10.0f);
            g.setColour (C::text2().interpolatedWith (Colours::white, slide));
            g.fillEllipse (Rectangle<float> (14, 14).withCentre ({ sw.getX() + 10.0f + 14.0f * slide, sw.getCentreY() }));
        };
        toggle (listenB, plugin.listenV.get(), listenS.v, "Listen", "hear only the breaths", 0, 30);
        toggle (learnB, plugin.learnV.get(), learnS.v, "Auto-learn voice", "voice & room level, live", 1, 31);
    }

    //==========================================================================
    void timerCallback() override
    {
        auto& core = plugin.getCore();
        t += 1.0 / 30.0;
        ringS.step (plugin.under->getCurrentNormalisedValue(), 0.3f);
        maxCutS.step (plugin.maxCut->getCurrentNormalisedValue(), 0.3f);
        sensS.step (plugin.sensitivity->getCurrentNormalisedValue(), 0.3f);
        const float lvl = core.levelDb.load(), voice = core.voiceDb.load();
        const float near = core.learned.load() ? jlimit (0.0f, 1.0f, (lvl - (voice - 30.0f)) / 30.0f) : jlimit (0.0f, 1.0f, (lvl + 60.0f) / 50.0f);
        glowS.step (near, 0.12f);
        waveS.step (near, 0.15f);
        breathGlowS.step (core.gainDb.load() < -0.5f ? 1.0f : 0.0f, 0.12f);
        listenS.step (plugin.listenV.get() ? 1.0f : 0.0f, 0.3f);
        learnS.step (plugin.learnV.get() ? 1.0f : 0.0f, 0.3f);
        const std::pair<int, Rectangle<float>> hv[] = { { 1, prevB }, { 2, nextB }, { 3, presetB }, { 4, aiB }, { 5, abB }, { 6, undoB }, { 7, redoB }, { 8, powerB },
                                                        { 20, orbArea }, { 21, maxCutB }, { 22, sensB }, { 30, listenB }, { 31, learnB } };
        for (auto& [id, r] : hv)
        {
            const bool in = id == 20 ? mousePos.getDistanceFrom (r.getCentre()) < r.getWidth() * 0.5f : r.contains (mousePos);
            hovers[id].step (in || (drag.p != nullptr && id == 20 && drag.p == plugin.under.get()) ? 1.0f : 0.0f, 0.3f);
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
                if (id.toString().startsWith ("ab") || id.toString() == "presetName" || id.toString() == "presetIndex" || id.toString() == "mapSeconds") continue;
                o->setProperty (id, plugin.state.getProperty (id));
            }
            return JSON::toString (var (o.get()), true);
        };
        plugin.state.setProperty (cur == 0 ? "abA" : "abB", snapshot(), nullptr);
        auto other = JSON::parse (plugin.state.getProperty (cur == 0 ? "abB" : "abA").toString());
        if (auto* obj = other.getDynamicObject())
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max Breath A / B");
            for (auto& nv : obj->getProperties()) plugin.state.setProperty (nv.name, nv.value, plugin.getUndoManager());
            for (auto p : plugin.getAutomatableParameters()) p->updateFromAttachedValue();
        }
        plugin.state.setProperty ("abSlot", cur == 0 ? 1 : 0, nullptr);
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxBreathPlugin::createEditor() { return std::make_unique<MaxBreathEditor> (*this); }
