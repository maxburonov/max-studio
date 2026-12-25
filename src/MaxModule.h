#pragma once
// The Max Studio plug-in look chosen by the user (2026-11-07, design/style_module.png): a black module with a thin lit
// line along its top, a glass display, knobs with a ring of LED dots (lit up to the value) around a dark cap with a
// white pointer, segment buttons that light up, one saturated accent colour per plug-in (never yellow / amber).
// Shared by every built-in plug-in window.
#include "Common.h"
#include "MaxLook.h"

namespace MaxModule
{
    inline Colour text()  { return Colour (0xffeaeaea); }
    inline Colour text2() { return Colour (0xff8a8d94); }
    inline Colour text3() { return Colour (0xff6f7279); }
    inline Colour edge()  { return Colour (0xff2a2b2e); }
    inline Colour well()  { return Colour (0xff0b0c0d); }
    inline Colour key()   { return Colour (0xff1d1e21); }
    inline Colour keyEdge() { return Colour (0xff303237); }

    inline String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }

    inline void background (Graphics& g, Rectangle<float> r, Colour accent)
    {
        g.setGradientFill (ColourGradient (Colour (0xff18191b), 0, r.getY(), Colour (0xff0f1011), 0, r.getBottom(), false));
        g.fillRect (r);
        // the lit line along the top
        ColourGradient line (accent.withAlpha (0.0f), r.getX(), 0, accent.withAlpha (0.0f), r.getRight(), 0, false);
        line.addColour (0.5, accent.withAlpha (0.95f));
        g.setGradientFill (line); g.fillRect (r.withHeight (3.0f));
        g.setColour (Colours::white.withAlpha (0.05f)); g.drawHorizontalLine ((int) r.getY() + 3, r.getX(), r.getRight());
    }

    inline void caps (Graphics& g, const String& s, Rectangle<float> r, Colour c, float size = 9.0f, Justification j = Justification::centred)
    {
        // capitals, but units keep their own case ("-6 dB", "120 ms", "2.0 kHz", not "DB" / "KHZ")
        auto u = s.toUpperCase().replace (" DB", " dB").replace (" MS", " ms").replace (" KHZ", " kHz").replace (" HZ", " Hz");
        if (u.endsWith ("DB") && ! u.endsWith (" DB")) u = u.dropLastCharacters (2) + "dB";
        g.setColour (c); g.setFont (MaxLook::caps (size, 0.22f)); g.drawText (u, r, j, false);
    }

    // a square-ish key (preset arrows, undo, A | B ...)
    inline void key (Graphics& g, Rectangle<float> r, float hover = 0.0f, bool lit = false, Colour accent = Colours::white)
    {
        g.setColour (key().brighter (0.10f * hover)); g.fillRoundedRectangle (r, 8.0f);
        g.setColour ((lit ? accent.withAlpha (0.8f) : keyEdge()).brighter (0.2f * hover)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    }

    // the glass display
    inline void glass (Graphics& g, Rectangle<float> r, Colour accent)
    {
        g.setGradientFill (ColourGradient (Colour (0xff0c0e13), 0, r.getY(), Colour (0xff07080b), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 12.0f);
        g.setGradientFill (ColourGradient (accent.withAlpha (0.10f), r.getCentreX(), r.getBottom(), accent.withAlpha (0.0f), r.getCentreX(), r.getY(), false));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (r.withHeight (r.getHeight() * 0.4f).reduced (2.0f, 2.0f), 10.0f);
        g.setColour (accent.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }

    // a group of lit segment buttons; returns the item rectangles. `slide` 0..n-1 eases the light between items
    inline Array<Rectangle<float>> segment (Graphics& g, Rectangle<float> r, const StringArray& items, int on, float slide, Colour accent)
    {
        g.setColour (well()); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (edge()); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        auto in = r.reduced (3.0f);
        const float w = in.getWidth() / (float) jmax (1, items.size());
        Array<Rectangle<float>> out;
        if (on >= 0)
        {
            auto lit = Rectangle<float> (in.getX() + w * slide, in.getY(), w, in.getHeight());
            for (int k = 3; k >= 1; --k) { g.setColour (accent.withAlpha (0.10f)); g.fillRoundedRectangle (lit.expanded ((float) k * 1.5f), 9.0f); }
            g.setColour (accent); g.fillRoundedRectangle (lit, 7.0f);
        }
        for (int i = 0; i < items.size(); ++i)
        {
            auto ir = Rectangle<float> (in.getX() + w * (float) i, in.getY(), w, in.getHeight());
            g.setColour (i == on ? Colours::white : text3()); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (items[i], ir, Justification::centred, false);
            out.add (ir);
        }
        return out;
    }

    // a knob: a ring of LED dots lit up to the value, a dark cap, a white pointer; the label and value under it.
    // `area` is the knob's square (the dots sit just outside the cap); hover lifts it a little
    inline void knob (Graphics& g, Rectangle<float> area, float frac, Colour accent, const String& label, const String& value, bool big = false, float hover = 0.0f)
    {
        const auto c = area.getCentre();
        const float R = area.getWidth() * 0.5f;
        const float a0 = degreesToRadians (-225.0f), span = degreesToRadians (270.0f);
        const int n = big ? 33 : 19;
        const float rr = R + (big ? 14.0f : 10.0f);
        for (int i = 0; i < n; ++i)
        {
            const float f = (float) i / (float) (n - 1), a = a0 + span * f;
            const Point<float> p (c.x + rr * std::cos (a), c.y + rr * std::sin (a));
            const float on = jlimit (0.0f, 1.0f, (frac - f) * (float) (n - 1) + 1.0f);
            if (on > 0.0f)
            {
                g.setColour (accent.withAlpha (0.28f * on)); g.fillEllipse (Rectangle<float> (big ? 9.0f : 7.0f, big ? 9.0f : 7.0f).withCentre (p));
            }
            const float d = big ? 4.8f : 3.6f;
            g.setColour (Colour (0xff2b2d31).interpolatedWith (accent.brighter (0.6f), on));
            g.fillEllipse (Rectangle<float> (d, d).withCentre (p));
        }
        // shadow, cap, a faint inner ring
        for (int k = 4; k >= 1; --k) { g.setColour (Colours::black.withAlpha (0.18f)); g.fillEllipse (area.expanded ((float) k).translated (0, 4.0f)); }
        ColourGradient cap (Colour (0xff3a3c41).brighter (0.15f * hover), c.x - R * 0.2f, c.y - R * 0.5f, Colour (0xff0c0c0d), c.x + R * 0.4f, c.y + R, true);
        cap.addColour (0.6, Colour (0xff1a1b1e));
        g.setGradientFill (cap); g.fillEllipse (area);
        g.setColour (Colour (0xff3a3c41)); g.drawEllipse (area.reduced (0.5f), 1.0f);
        g.setColour (Colours::white.withAlpha (0.06f)); g.drawEllipse (area.reduced (R * 0.14f), 1.0f);
        const float a = a0 + span * jlimit (0.0f, 1.0f, frac);
        g.setColour (Colours::white);
        g.drawLine ({ c.x + R * 0.45f * std::cos (a), c.y + R * 0.45f * std::sin (a), c.x + R * 0.85f * std::cos (a), c.y + R * 0.85f * std::sin (a) }, big ? 3.0f : 2.0f);
        caps (g, label, Rectangle<float> (area.getX() - 40.0f, area.getBottom() + (big ? 22.0f : 16.0f), area.getWidth() + 80.0f, 14.0f), text2(), 9.0f);
        g.setColour (text()); g.setFont (FontOptions (UI::fs (big ? 14.0f : 12.0f), Font::bold));
        g.drawText (value, Rectangle<float> (area.getX() - 40.0f, area.getBottom() + (big ? 38.0f : 31.0f), area.getWidth() + 80.0f, 18.0f), Justification::centred, false);
    }
}

namespace MaxModule
{
    //==========================================================================
    // A plug-in window in the module look: the top bar (presets, A | B, undo, redo, power), knobs, lit buttons and
    // segments are registered once; the subclass draws its display (and anything special) in paintDisplay().
    class Editor : public te::Plugin::EditorComponent, protected Timer
    {
    public:
        Editor (te::Plugin& p, const String& name, Colour accentColour, int w, int h) : plugin (p), title (name), accent (accentColour)
        {
            setSize (w, h);
            startTimerHz (30);
        }
        bool allowWindowResizing() override                         { return false; }
        ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

        // presets: names, the current index, and how to load one
        std::function<StringArray()> presetNames;
        std::function<void (int)> loadPreset;
        StringArray abSkip { "enabled", "customName", "sidechainSourceID", "windowX", "windowY", "windowLocked", "frozen", "process", "id", "type" };

        struct Knob { Rectangle<float> area; te::AutomatableParameter* param = nullptr; String label; std::function<String()> value; bool big = false;
                      std::function<float()> frac; std::function<void (float)> setFrac; std::function<bool()> shown;
                      std::function<void()> reset; std::function<void (const String&)> typed;       /* the default / a typed value of a knob that is no parameter */ MaxLook::Smooth s, hover;
                      bool visible() const { return ! shown || shown(); } };
        struct Button { Rectangle<float> r; std::function<String()> text; std::function<bool()> lit; std::function<void()> click; String caption; std::function<bool()> shown; MaxLook::Smooth s, hover;
                        bool visible() const { return ! shown || shown(); } };
        struct Segment { Rectangle<float> r; StringArray items; std::function<int()> get; std::function<void (int)> set; String caption; MaxLook::Smooth s; };

        Knob& addKnob (Rectangle<float> area, te::AutomatableParameter* p, const String& label, bool big = false)
        {
            auto k = std::make_unique<Knob>(); k->area = area; k->param = p; k->label = label; k->big = big;
            k->value = [p] { return p->getCurrentValueAsString(); };
            knobs.push_back (std::move (k)); return *knobs.back();
        }
        Button& addButton (Rectangle<float> r, std::function<String()> text, std::function<bool()> lit, std::function<void()> click, const String& caption = {})
        {
            auto b = std::make_unique<Button>(); b->r = r; b->text = std::move (text); b->lit = std::move (lit); b->click = std::move (click); b->caption = caption;
            buttons.push_back (std::move (b)); return *buttons.back();
        }
        Segment& addSegment (Rectangle<float> r, const StringArray& items, std::function<int()> get, std::function<void (int)> set, const String& caption = {})
        {
            auto s = std::make_unique<Segment>(); s->r = r; s->items = items; s->get = std::move (get); s->set = std::move (set); s->caption = caption;
            segments.push_back (std::move (s)); return *segments.back();
        }

        void paint (Graphics& g) override
        {
            background (g, getLocalBounds().toFloat(), accent);
            paintTop (g);
            paintDisplay (g);
            for (auto& s : segments)
            {
                segment (g, s->r, s->items, s->get(), s->s.v, accent);
                if (s->caption.isNotEmpty()) caps (g, s->caption, s->r.translated (0, s->r.getHeight() + 8).withHeight (14), text2());
            }
            for (auto& b : buttons)
            {
                if (! b->visible()) continue;
                const float on = b->s.v;
                g.setColour (well()); g.fillRoundedRectangle (b->r, 9.0f);
                if (on > 0.01f) for (int k = 3; k >= 1; --k) { g.setColour (accent.withAlpha (0.08f * on)); g.drawRoundedRectangle (b->r.expanded ((float) k), 10.0f, 2.0f); }
                g.setColour (edge().interpolatedWith (accent, on).brighter (0.25f * b->hover.v)); g.drawRoundedRectangle (b->r.reduced (0.5f), 9.0f, 1.0f);
                caps (g, b->text(), b->r, text3().interpolatedWith (Colours::white, jmax (on, 0.4f * b->hover.v)), 9.5f);
                if (b->caption.isNotEmpty()) caps (g, b->caption, b->r.translated (0, b->r.getHeight() + 8).withHeight (14), text2());
            }
            for (auto& k : knobs)
                if (k->visible()) knob (g, k->area, k->s.v, accent, k->label, k->value(), k->big, k->hover.v);
            paintOver (g);
        }

        void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
        void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; }
        void mouseDown (const MouseEvent& e) override
        {
            const auto pos = e.position;
            drag = {};
            if (prevB.contains (pos) || nextB.contains (pos))
            {
                if (presetNames && loadPreset)
                {
                    const int n = presetNames().size();
                    int i = (int) plugin.state.getProperty ("presetIndex", -1);
                    i = ((i < 0 ? 0 : i) + (prevB.contains (pos) ? n - 1 : 1)) % jmax (1, n);
                    loadPreset (i);
                }
                repaint(); return;
            }
            if (presetB.contains (pos) && presetNames && loadPreset)
            {
                PopupMenu m;
                const auto names = presetNames();
                const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
                for (int i = 0; i < names.size(); ++i) m.addItem (names[i], true, i == cur, [this, i] { loadPreset (i); repaint(); });
                MaxPresets::addTo (m, plugin, *this);
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
                return;
            }
            if (abB.contains (pos)) { switchAB(); repaint(); return; }
            if (undoB.contains (pos)) { MaxUndo::run (plugin, false); repaint(); return; }
            if (redoB.contains (pos)) { MaxUndo::run (plugin, true); repaint(); return; }
            if (powerB.contains (pos)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
            for (auto& s : segments)
                if (s->r.contains (pos))
                {
                    const int i = jlimit (0, s->items.size() - 1, (int) ((pos.x - s->r.getX()) / s->r.getWidth() * (float) s->items.size()));
                    MaxUndo::begin (plugin, title + " " + s->caption);
                    s->set (i); repaint(); return;
                }
            for (auto& b : buttons) if (b->visible() && b->r.contains (pos)) { MaxUndo::begin (plugin, title + " " + b->text()); b->click(); repaint(); return; }
            if (mouseDownExtra (e)) return;
            if (auto* k = knobAt (pos); k != nullptr && e.mods.isCommandDown())          // (2026-12-26, plugins-41) type the value
            {
                const String step = title + " " + k->label;
                if (k->typed) MaxType::open (*this, pos, k->value(), [this, step, f = k->typed] (const String& t) { MaxUndo::begin (plugin, step); f (t); repaint(); });
                else if (k->param != nullptr) MaxType::open (*this, plugin, k->param, pos, step);
                return;
            }
            if (auto* k = knobAt (pos))
            {
                MaxUndo::begin (plugin, title + " " + k->label);
                drag.k = k; drag.startY = pos.y; drag.start = fracOf (*k);
                if (k->param != nullptr) k->param->parameterChangeGestureBegin();
            }
        }
        void mouseDrag (const MouseEvent& e) override
        {
            mousePos = e.position;
            if (drag.k == nullptr) { mouseDragExtra (e); return; }
            if (e.mods.isShiftDown() != drag.fine) { drag.fine = ! drag.fine; drag.start = fracOf (*drag.k); drag.startY = e.position.y; }    // (no jump when Shift changes)
            const float dy = (drag.startY - e.position.y) * (e.mods.isShiftDown() ? 0.001f : 0.005f);
            setFrac (*drag.k, jlimit (0.0f, 1.0f, drag.start + dy));
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (drag.k != nullptr && drag.k->param != nullptr) drag.k->param->parameterChangeGestureEnd();
            if (drag.k == nullptr) mouseUpExtra (e);
            drag = {};
        }
        void mouseDoubleClick (const MouseEvent& e) override
        {
            if (auto* k = knobAt (e.position); k != nullptr && k->param != nullptr)
            {
                MaxUndo::begin (plugin, title + " Default");
                if (auto d = k->param->getDefaultValue()) k->param->setParameter (*d, sendNotification);
            }
            else if (k != nullptr && k->reset) { MaxUndo::begin (plugin, title + " Default"); k->reset(); }
        }
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            if (auto* k = knobAt (e.position))
            {
                MaxWheel::step (plugin, k, title + " " + k->label);
                const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
                setFrac (*k, jlimit (0.0f, 1.0f, fracOf (*k) + step));
            }
        }

    protected:
        te::Plugin& plugin;
        String title;
        Colour accent;
        Rectangle<float> prevB { 16, 15, 26, 26 }, presetB { 48, 15, 124, 26 }, nextB { 178, 15, 26, 26 }, abB, undoB, redoB, powerB;
        Point<float> mousePos { -100, -100 };
        std::vector<std::unique_ptr<Knob>> knobs;
        std::vector<std::unique_ptr<Button>> buttons;
        std::vector<std::unique_ptr<Segment>> segments;
        struct Drag { Knob* k = nullptr; float startY = 0, start = 0; bool fine = false; } drag;
        std::map<int, MaxLook::Smooth> hovers;

        virtual void paintDisplay (Graphics&) {}
        virtual void paintOver (Graphics&) {}
        virtual bool mouseDownExtra (const MouseEvent&) { return false; }
        virtual void mouseDragExtra (const MouseEvent&) {}
        virtual void mouseUpExtra (const MouseEvent&) {}
        virtual void tick() {}

        void resized() override
        {
            const float w = (float) getWidth();
            powerB = { w - 42, 15, 26, 26 }; redoB = { w - 74, 15, 26, 26 }; undoB = { w - 106, 15, 26, 26 }; abB = { w - 166, 15, 54, 26 };
        }
        static float fracOf (Knob& k) { return k.frac ? k.frac() : (k.param != nullptr ? k.param->getCurrentNormalisedValue() : 0.0f); }
        static void setFrac (Knob& k, float v) { if (k.setFrac) k.setFrac (v); else if (k.param != nullptr) k.param->setNormalisedParameter (v, sendNotification); }
        Knob* knobAt (Point<float> pos)
        {
            for (auto& k : knobs) if (k->visible() && pos.getDistanceFrom (k->area.getCentre()) < k->area.getWidth() * 0.5f + 12.0f) return k.get();
            return nullptr;
        }
        float hov (int id) { return hovers[id].v; }

        void paintTop (Graphics& g)
        {
            auto keyIcon = [&] (Rectangle<float> r, MaxLook::Icon ic, int id, bool lit = false)
            {
                key (g, r, hov (id), lit, accent);
                MaxLook::drawIcon (g, ic, r.getCentre(), lit ? accent : text2().interpolatedWith (text(), hov (id)), 0.85f);
            };
            if (presetNames)
            {
                keyIcon (prevB, MaxLook::Icon::prev, 1); keyIcon (nextB, MaxLook::Icon::next, 2);
                key (g, presetB, hov (3));
                g.setColour (text()); g.setFont (FontOptions (UI::fs (11.5f)));
                g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Default").toString()), presetB.reduced (10, 0), Justification::centredLeft, true);
                g.setColour (text3()); g.drawText (u8 ("\xe2\x96\xbe"), presetB.reduced (9, 0), Justification::centredRight, false);
            }
            {
                auto f = MaxLook::caps (13.0f, 0.34f);
                const String a ("MAX "), b = title.toUpperCase();
                const float wa = GlyphArrangement::getStringWidth (f, a), wb = GlyphArrangement::getStringWidth (f, b);
                const float x = (float) getWidth() * 0.5f - (wa + wb) * 0.5f;
                g.setFont (f);
                g.setColour (text()); g.drawText (a, Rectangle<float> (x, 15, wa + 4, 26), Justification::centredLeft, false);
                g.setColour (accent); g.drawText (b, Rectangle<float> (x + wa, 15, wb + 8, 26), Justification::centredLeft, false);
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
            for (bool redo : { false, true })          // (2026-12-26, plugins-12: faint when the last step is not this plug-in's)
            {
                const bool can = MaxUndo::isMine (plugin, redo); if (! can) g.beginTransparencyLayer (0.35f);
                keyIcon (redo ? redoB : undoB, redo ? MaxLook::Icon::redo : MaxLook::Icon::undo, redo ? 7 : 6); if (! can) g.endTransparencyLayer();
            }
            keyIcon (powerB, MaxLook::Icon::power, 8, plugin.isEnabled());
        }

        void timerCallback() override
        {
            bool moving = false;
            for (auto& k : knobs) { moving |= k->s.step (fracOf (*k), 0.3f); moving |= k->hover.step (mousePos.getDistanceFrom (k->area.getCentre()) < k->area.getWidth() * 0.5f + 12.0f ? 1.0f : 0.0f, 0.3f); }
            for (auto& b : buttons) { moving |= b->s.step (b->lit() ? 1.0f : 0.0f, 0.3f); moving |= b->hover.step (b->r.contains (mousePos) ? 1.0f : 0.0f, 0.3f); }
            for (auto& s : segments) moving |= s->s.step ((float) jmax (0, s->get()), 0.3f);
            const std::pair<int, Rectangle<float>> hv[] = { { 1, prevB }, { 2, nextB }, { 3, presetB }, { 5, abB }, { 6, undoB }, { 7, redoB }, { 8, powerB } };
            for (auto& [id, r] : hv) moving |= hovers[id].step (r.contains (mousePos) ? 1.0f : 0.0f, 0.3f);
            tick();
            // the whole window only while something moves or the state changed; else just the live display
            // (the whole editor was repainted 30 times a second, at rest too)
            // (review DS4) the state is hashed 10 times a second, not 30
            const auto h = (++hashTick % 3 == 0) ? UI::treeHash (plugin.state) * 31 + (plugin.isEnabled() ? 1 : 0) + (MaxUndo::isMine (plugin, false) ? 2 : 0) + (MaxUndo::isMine (plugin, true) ? 4 : 0) + (MaxPresets::changed (plugin) ? 8 : 0) : stateHash;
            if (moving || h != stateHash) { stateHash = h; repaint(); }
            else if (! liveArea().isEmpty()) repaint (liveArea().getSmallestIntegerContainer());
        }
        // the part that changes by itself (a meter, a display): repainted every frame
        virtual Rectangle<float> liveArea() const { return {}; }
        int64 stateHash = 0; int hashTick = 0;

        void switchAB() { MaxAB::switchTo (plugin, (int) plugin.state.getProperty ("abSlot", 0) == 0 ? 1 : 0, abSkip); }
    };
}
