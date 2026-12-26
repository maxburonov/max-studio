#pragma once
#include "Common.h"
#include <deque>
#include <map>

//==============================================================================
// The look every Max Studio plugin window shares (2026): near-black, rounded cards with a faint edge, spaced capitals,
// ring knobs; colour only where it means something (a band, a mode).
namespace MaxLook
{
    const Colour bg (0xff09090a), card (0xff121213), card2 (0xff171718), line (0x12ffffff), text (0xffececee), dim (0xff8c8c92), faint (0xff5a5a60);
    inline Colour bandColour (int b)
    {
        const uint32 c[] = { 0xffff5a6e, 0xffff9a4a, 0xffff4fa0, 0xff4fe07a, 0xff2fd6b4, 0xff38b6ff, 0xff9b7bff, 0xffef62e6 };
        return Colour (c[(size_t) (jmax (0, b) % 8)]);
    }
    inline Font caps (float size, float spacing = 0.22f)
    {
        Font f (FontOptions (UI::fs (size), Font::bold));
        f.setExtraKerningFactor (spacing);
        return f;
    }
    inline void cardFill (Graphics& g, Rectangle<float> r, float radius, Colour fill = card)
    {
        g.setColour (fill); g.fillRoundedRectangle (r, radius);
        g.setColour (Colour (line)); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }
    // a pill-shaped group of choices; returns the rectangles of the items
    inline Array<Rectangle<float>> segmented (Graphics& g, Rectangle<float> r, const StringArray& items, int on, Colour onTint = Colours::white)
    {
        cardFill (g, r, 10.0f, Colour (0x0affffff));
        Array<Rectangle<float>> out;
        auto in = r.reduced (2.0f);
        float total = 0; Array<float> w;
        for (auto& s : items) { auto x = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), s) + 22.0f; w.add (x); total += x; }
        const float k = in.getWidth() / jmax (1.0f, total);        // the items share the whole pill
        float x = in.getX();
        for (int i = 0; i < items.size(); ++i)
        {
            auto ir = Rectangle<float> (x, in.getY(), w[i] * k, in.getHeight());
            if (i == on)
            {
                g.setColour (onTint.withAlpha (0.13f)); g.fillRoundedRectangle (ir, 8.0f);
                g.setColour (onTint.withAlpha (0.28f)); g.drawRoundedRectangle (ir.reduced (0.5f), 8.0f, 1.0f);
            }
            g.setColour (i == on ? text : dim); g.setFont (FontOptions (UI::fs (11.5f), i == on ? Font::bold : Font::plain));
            g.drawText (items[i], ir, Justification::centred, false);
            out.add (ir);
            x += w[i] * k;
        }
        return out;
    }
    // a ring knob: dotted scale, a lit arc in its colour, a dark body and a white pointer
    // hover 0..1: the pointer is over it (it lifts); active 0..1: it is being turned (the light grows)
    inline void knob (Graphics& g, Rectangle<float> area, const String& label, const String& value, float frac, Colour col, bool enabled = true,
                      float hover = 0.0f, float active = 0.0f)
    {
        auto top = area.removeFromTop (area.getWidth());
        const auto c = top.getCentre();
        const float r = top.getWidth() * 0.5f - 2.0f;
        const float a0 = MathConstants<float>::pi * 1.25f, a1 = MathConstants<float>::pi * 2.75f;
        const float ang = a0 + (a1 - a0) * jlimit (0.0f, 1.0f, frac);
        auto at = [&] (float a, float rr) { return Point<float> (c.x + rr * std::sin (a), c.y - rr * std::cos (a)); };
        const auto lit = enabled ? col : faint;
        for (int k = 0; k <= 24; ++k)
        {
            const float a = a0 + (a1 - a0) * (float) k / 24.0f;
            g.setColour (a <= ang + 0.001f ? lit.withAlpha (0.9f) : Colour (0xff2c2c2f));
            g.drawLine (Line<float> (at (a, r - 1.0f), at (a, r + 1.5f)), 1.4f);
        }
        Path track; track.addCentredArc (c.x, c.y, r - 7.0f, r - 7.0f, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff232325)); g.strokePath (track, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        Path arc; arc.addCentredArc (c.x, c.y, r - 7.0f, r - 7.0f, 0.0f, a0, ang, true);
        if (enabled)
        {
            g.setColour (lit.withAlpha (0.25f + 0.15f * hover + 0.2f * active)); g.strokePath (arc, PathStrokeType (8.0f + 6.0f * active, PathStrokeType::curved, PathStrokeType::rounded));
            if (active > 0.01f) { g.setColour (lit.withAlpha (0.12f * active)); g.strokePath (arc, PathStrokeType (16.0f, PathStrokeType::curved, PathStrokeType::rounded)); }
        }
        g.setColour (lit); g.strokePath (arc, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        if (enabled && frac > 0.005f)                  // a small light at the end of the arc
        {
            const float d = 4.6f + 1.8f * active;
            if (active > 0.01f) { g.setColour (lit.withAlpha (0.5f * active)); g.fillEllipse (Rectangle<float> (d * 2.4f, d * 2.4f).withCentre (at (ang, r - 7.0f))); }
            g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (d, d).withCentre (at (ang, r - 7.0f)));
        }
        const float br = r - 14.0f;
        g.setGradientFill (ColourGradient (Colour (0xff2a2a2d), c.x - br * 0.4f, c.y - br * 0.5f, Colour (0xff111113), c.x + br * 0.6f, c.y + br, true));
        g.fillEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c));
        g.setColour (Colours::white.withAlpha (0.10f + 0.12f * hover + 0.1f * active)); g.drawEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c), 1.0f);
        g.setColour (enabled ? Colours::white : faint);
        g.drawLine (Line<float> (c, at (ang, br * 0.82f)), 2.2f);
        area.removeFromTop (4);
        // the names may be wider than the knob: they spill a little into the gap
        g.setColour (faint); g.setFont (caps (8.5f, 0.12f));
        g.drawText (label, area.removeFromTop (12).expanded (14.0f, 0.0f), Justification::centred, false);
        g.setColour (enabled ? (active > 0.01f ? text.interpolatedWith (lit.brighter (0.6f), 0.4f * active) : text) : faint); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (value, area.removeFromTop (16).expanded (14.0f, 0.0f), Justification::centred, false);
    }

    //==========================================================================
    // icons, drawn as lines (never font glyphs: the same crisp shape on every Mac and at every size)
    enum class Icon { prev, next, undo, redo, power, menu, freeze, random };
    inline void drawIcon (Graphics& g, Icon icon, Point<float> c, Colour col, float scale = 1.0f)
    {
        Path p;
        const float k = scale;
        auto P = [&] (float x, float y) { return Point<float> (c.x + x * k, c.y + y * k); };
        switch (icon)
        {
            case Icon::prev:  p.startNewSubPath (P (2.5f, -5)); p.lineTo (P (-2.5f, 0)); p.lineTo (P (2.5f, 5)); break;
            case Icon::next:  p.startNewSubPath (P (-2.5f, -5)); p.lineTo (P (2.5f, 0)); p.lineTo (P (-2.5f, 5)); break;
            case Icon::undo:
                p.addCentredArc (c.x, c.y + 1.5f * k, 5.0f * k, 5.0f * k, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi * 1.4f, true);
                p.startNewSubPath (P (-8.0f, -1.0f)); p.lineTo (P (-5.0f, 2.5f)); p.lineTo (P (-2.0f, -1.0f));
                break;
            case Icon::redo:
                p.addCentredArc (c.x, c.y + 1.5f * k, 5.0f * k, 5.0f * k, 0.0f, -MathConstants<float>::halfPi * 1.4f, MathConstants<float>::halfPi, true);
                p.startNewSubPath (P (8.0f, -1.0f)); p.lineTo (P (5.0f, 2.5f)); p.lineTo (P (2.0f, -1.0f));
                break;
            case Icon::power:
                p.addCentredArc (c.x, c.y + 0.8f * k, 5.6f * k, 5.6f * k, 0.0f, MathConstants<float>::pi * 0.2f, MathConstants<float>::pi * 1.8f, true);
                p.startNewSubPath (P (0, -6.2f)); p.lineTo (P (0, -0.5f));
                break;
            case Icon::menu:  for (int i = -1; i <= 1; ++i) p.addEllipse (c.x + i * 5.0f * k - 1.2f * k, c.y - 1.2f * k, 2.4f * k, 2.4f * k); break;
            case Icon::freeze:
                for (int i = 0; i < 3; ++i)
                {
                    const float a = MathConstants<float>::pi * (float) i / 3.0f;
                    p.startNewSubPath (P (-6.0f * std::cos (a), -6.0f * std::sin (a))); p.lineTo (P (6.0f * std::cos (a), 6.0f * std::sin (a)));
                }
                break;
            case Icon::random:
                p.addCentredArc (c.x, c.y, 5.0f * k, 5.0f * k, 0.0f, 0.5f, MathConstants<float>::twoPi - 0.3f, true);
                p.startNewSubPath (P (5.5f, -5.5f)); p.lineTo (P (4.8f, -1.6f)); p.lineTo (P (1.2f, -2.6f));
                break;
        }
        g.setColour (col);
        if (icon == Icon::menu) g.fillPath (p);
        else g.strokePath (p, PathStrokeType (1.6f * jmax (0.8f, k), PathStrokeType::curved, PathStrokeType::rounded));
    }
    // a square button with an icon; lit = on (it glows in the tint), hover 0..1 lifts it
    inline void iconButton (Graphics& g, Rectangle<float> r, Icon icon, bool lit = false, Colour tint = Colours::white, float hover = 0.0f)
    {
        cardFill (g, r, 9.0f, Colour::fromFloatRGBA (1, 1, 1, 0.04f + 0.04f * hover + (lit ? 0.04f : 0.0f)));
        if (lit) { g.setColour (tint.withAlpha (0.30f)); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f); }
        if (lit) drawIcon (g, icon, r.getCentre(), tint.withAlpha (0.35f), 1.15f);          // the glow
        drawIcon (g, icon, r.getCentre(), lit ? Colours::white : dim.interpolatedWith (text, hover));
    }

    //==========================================================================
    // light motion: values that ease to where they should be (about 120-250 ms), redrawn at 30 frames a second
    struct Smooth
    {
        float v = 0.0f; bool started = false;
        // returns true while it is still moving
        bool step (float target, float k = 0.25f)
        {
            if (! started) { v = target; started = true; return false; }
            const float d = target - v;
            if (std::abs (d) < 1.0e-4f) { v = target; return false; }
            v += d * k; return true;
        }
    };
    struct SmoothColour
    {
        Colour c; bool started = false;
        bool step (Colour target, float k = 0.22f)
        {
            if (! started || c == target) { c = target; started = true; return false; }
            c = c.interpolatedWith (target, k);
            if (std::abs (c.getFloatRed() - target.getFloatRed()) + std::abs (c.getFloatGreen() - target.getFloatGreen()) + std::abs (c.getFloatBlue() - target.getFloatBlue()) < 0.004f) c = target;
            return true;
        }
    };
    // the aura: a ribbon of thin lines drifting slowly; it swells with the sound (level 0..1) and holds still when frozen
    inline void aura (Graphics& g, Rectangle<float> area, Colour c, float level, double t, int lines = 14)
    {
        const float lv = jlimit (0.0f, 1.0f, level);
        const float amp = area.getHeight() * (0.10f + 0.30f * lv);
        for (int k = 0; k < lines; ++k)
        {
            Path p;
            const float off = (float) (k - lines / 2) * area.getHeight() * 0.012f;
            for (float x = area.getX(); x <= area.getRight() + 0.5f; x += 4.0f)
            {
                const float u = (x - area.getX()) / area.getWidth();
                const float env = std::pow (std::sin (u * MathConstants<float>::pi), 1.3f);
                const float y = area.getCentreY() + env * ((float) std::sin (u * 6.2 + t * 0.9 + k * 0.22) * amp
                                                       + (float) std::sin (u * 13.1 - t * 1.4 + k * 0.31) * amp * 0.33f + off);
                if (x == area.getX()) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            const float mid = 1.0f - std::abs ((float) k - lines * 0.5f) / (lines * 0.5f);
            g.setColour (c.withAlpha ((0.05f + 0.06f * mid) * (0.6f + 0.6f * lv)));
            g.strokePath (p, PathStrokeType (1.1f));
        }
    }
    // a small rounded label over a knob while it is turned
    inline void bubble (Graphics& g, Point<float> at, const String& t, float alpha)
    {
        if (alpha <= 0.01f) return;
        g.setFont (FontOptions (UI::fs (11.5f)));
        const float w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), t) + 18.0f;
        auto r = Rectangle<float> (w, 22.0f).withCentre (at);
        g.setColour (Colour (0xff141416).withAlpha (0.94f * alpha)); g.fillRoundedRectangle (r, 8.0f);
        g.setColour (Colours::white.withAlpha (0.10f * alpha)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (text.withAlpha (alpha)); g.drawText (t, r, Justification::centred, false);
    }
}

//==============================================================================
// (2026-12-26) the sound version of one of our plug-ins: a new instance has "maxVersion" (PluginManager writes it); a
// project, chain or preset saved before has none and keeps its old sound. 2 (dsp-21): the rack compressors' Mix is a real blend.
// 3 (c8-1): the rack's compressors and gates as opened are their measured default
// 4 (app6): Max Voice's Mix is in phase, a switched band / card / IN crossfades and the last level knobs glide, automated too
namespace MaxState { inline int version (const ValueTree& state) { return (int) state.getProperty ("maxVersion", 0); }
                     inline bool fixed (const ValueTree& state) { return (int) state.getProperty ("maxVersion", 0) >= 1; }
                     // (2026-12-26, dsp-16) what a window's knobs show, as one number: its timer draws them again when automation moves them
                     inline int64 shown (te::Plugin& p) { uint64 h = p.isEnabled() ? 1 : 0; for (auto* a : p.getAutomatableParameters()) h = h * 31 + (uint64) (int64) roundToInt (a->getCurrentNormalisedValue() * 2000.0f); return (int64) h; } }

// (2026-12-26, plugins-12) whose an undo step is: the arrows in a plug-in's window take back only that plug-in's steps.
// begin() opens the step and remembers the plug-in; the step on top is found again by its name and time.
namespace MaxUndo
{
    struct Step { const void* um; String name; te::EditItemID id; int64 at; };
    inline std::deque<Step>& steps() { static std::deque<Step> s; return s; }
    inline void begin (te::Plugin& p, const String& name)
    {
        auto& um = p.edit.getUndoManager();
        um.beginNewTransaction (name);
        steps().push_back ({ &um, name, p.itemID, Time::getCurrentTime().toMilliseconds() });
        if (steps().size() > 2000) steps().pop_front();
    }
    inline bool isMine (te::Plugin& p, bool redo)
    {
        auto& um = p.edit.getUndoManager();
        if (redo ? ! um.canRedo() : ! um.canUndo()) return false;
        const auto name = redo ? um.getRedoDescription() : um.getUndoDescription();
        const auto at = (redo ? um.getTimeOfRedoTransaction() : um.getTimeOfUndoTransaction()).toMilliseconds();
        for (auto s = steps().rbegin(); s != steps().rend(); ++s)
            if (s->um == &um && s->at <= at && s->name == name) return s->id == p.itemID;
        return false;
    }
    // a window asks in its timer whether its undo arrows look different now
    struct Watch { int last = -1; bool moved (te::Plugin& p) { const int now = (isMine (p, false) ? 1 : 0) + (isMine (p, true) ? 2 : 0); return std::exchange (last, now) != now; } };
    // the arrows' colour in the slim bars: grey when the last step is not this plug-in's
    inline Colour ink (te::Plugin& p, bool redo, bool hover)
    { return isMine (p, redo) ? (hover ? Colour (0xffe8e8ec) : Colour (0xff8a8b93)) : Colour (0xff8a8b93).withAlpha (0.35f); }
    // the undo / redo pair of the icon windows, faint when there is nothing of this plug-in to take back
    inline void buttons (Graphics& g, te::Plugin& p, Rectangle<float> u, Rectangle<float> r, Colour tint, float hoverU = 0.0f, float hoverR = 0.0f)
    {
        for (bool redo : { false, true })
        {
            const bool can = isMine (p, redo);
            if (! can) g.beginTransparencyLayer (0.35f);
            MaxLook::iconButton (g, redo ? r : u, redo ? MaxLook::Icon::redo : MaxLook::Icon::undo, false, tint, can ? (redo ? hoverR : hoverU) : 0.0f);
            if (! can) g.endTransparencyLayer();
        }
    }
    inline bool run (te::Plugin& p, bool redo)       // false: the last step is not this plug-in's, nothing is done
    {
        if (! isMine (p, redo)) return false;
        auto& um = p.edit.getUndoManager();
        return redo ? um.redo() : um.undo();
    }
}

// (2026-12-26, plugins-41) a value typed in: a small box over the control (Cmd-click). Return takes it, Esc or a click
// outside leaves it as it was
namespace MaxType
{
    struct Box : public TextEditor
    {
        Box (const String& now, std::function<void (const String&)> f) : take (std::move (f))
        {
            setJustification (Justification::centred); setSelectAllWhenFocused (true); setText (now, dontSendNotification);
            setColour (backgroundColourId, Colour (0xff101012)); setColour (textColourId, Colours::white); setColour (outlineColourId, Colour (0xff3d8bff));
            setColour (focusedOutlineColourId, Colour (0xff3d8bff)); setColour (highlightColourId, Colour (0x663d8bff));
            setFont (FontOptions (UI::fs (12.0f)));
            onReturnKey = [this] { end (true); }; onEscapeKey = [this] { end (false); }; onFocusLost = [this] { end (false); };
        }
        void end (bool ok)
        {
            if (std::exchange (done, true)) return;
            setVisible (false);
            const auto t = getText().trim(); auto f = take;
            MessageManager::callAsync ([sp = SafePointer<Box> (this)] { delete sp.getComponent(); });
            if (ok && t.isNotEmpty() && f) f (t);
        }
        std::function<void (const String&)> take; bool done = false;
    };
    inline void open (Component& owner, Point<float> at, const String& now, std::function<void (const String&)> f)
    {
        auto* b = new Box (now, std::move (f));
        owner.addAndMakeVisible (b);
        b->setBounds (Rectangle<int> (84, 24).withCentre (at.toInt()).constrainedWithin (owner.getLocalBounds()));
        b->grabKeyboardFocus();
    }
    inline void open (Component& owner, te::Plugin& p, te::AutomatableParameter::Ptr prm, Point<float> at, const String& step)
    {
        if (prm == nullptr) return;
        open (owner, at, prm->getCurrentValueAsString(), [&p, prm, step, sp = Component::SafePointer<Component> (&owner)] (const String& t)
        {
            if (sp == nullptr) return;
            MaxUndo::begin (p, step);
            prm->parameterChangeGestureBegin(); prm->setParameter (prm->stringToValue (t), sendNotification); prm->parameterChangeGestureEnd();
            sp->repaint();
        });
    }
    // what a typed text means (2026-12-26, plugins-14): "25 %" -> 0.25 for the parameters that go 0 .. 1; "1.2 k" -> 1200; "1.5 s" -> 1500 ms
    inline float number (const String& s) { return s.retainCharacters ("0123456789.,-").replaceCharacter (',', '.').getFloatValue(); }
    inline float percent (const String& s) { return number (s) / 100.0f; }
    inline float hertz (const String& s)   { return number (s) * (s.containsIgnoreCase ("k") ? 1000.0f : 1.0f); }
    inline float millis (const String& s)  { const auto t = s.trim().toLowerCase(); return number (t) * (t.endsWith ("s") && ! t.endsWith ("ms") ? 1000.0f : 1.0f); }
    // a knob with n steps: the step with that text, else the one whose number is nearest
    inline std::function<float (const String&)> steps (int n, std::function<String (float)> text)
    {
        return [n, text] (const String& s)
        {
            int best = 0; float d = 1.0e9f;
            for (int i = 0; i < n; ++i) if (text ((float) i).trim().equalsIgnoreCase (s.trim())) return (float) i;
            for (int i = 0; i < n; ++i) if (const auto t = text ((float) i); t.containsAnyOf ("0123456789")) if (const float e = std::abs (number (t) - number (s)); e < d) { d = e; best = i; }
            return (float) best;
        };
    }
}

//==============================================================================
// A / B for our plug-ins (one implementation for every window): the slot's settings are the plug-in's own state
// properties; the host's (power, name, window place, side chain, freeze...) are never swapped. A setting that is
// missing from the stored slot was at its default there, so it is removed (back to the default), not left as it is.
// (2026-12-26, app6-4) Switching is an undo step of its own: Undo first goes back to the other slot and only then takes back what was
// done there. It was none, and Undo wrote the other slot's values into the one that is heard.
// A run of mouse-wheel turns on one control is one undo step: a new step starts when the control changes or
// the wheel was still for 0.6 s (without this a wheel change merged into whatever was done before it)
namespace MaxWheel
{
    inline void step (te::Plugin& p, const void* control, const String& name)
    {
        static const void* last = nullptr; static String lastName;
        static double lastMs = 0;
        const double now = Time::getMillisecondCounterHiRes();
        if (control != last || name != lastName || now - lastMs > 600.0) MaxUndo::begin (p, name);
        last = control; lastName = name; lastMs = now;
    }
}

namespace MaxAB
{
    inline const StringArray& hostProps()
    {
        static const StringArray s { "enabled", "customName", "sidechainSourceID", "windowX", "windowY", "windowLocked", "frozen", "process", "id", "type",
                                     "macroParameters", "remapOnTempoChange", "maxPinned" };       // (2026-12-26, c7-8: Keep on top is no part of the sound)
        return s;
    }
    inline bool skipped (const String& id, const StringArray& extra) { return id.startsWith ("ab") || id.startsWith ("maxEditor") || hostProps().contains (id) || extra.contains (id); }
    inline String snapshot (const ValueTree& state, const StringArray& extra)
    {
        DynamicObject::Ptr o = new DynamicObject();
        for (int i = 0; i < state.getNumProperties(); ++i)
        {
            const auto id = state.getPropertyName (i);
            if (! skipped (id.toString(), extra)) o->setProperty (id, state.getProperty (id));
        }
        return JSON::toString (var (o.get()), true, 0);          // (2026-12-26, c7-8: every digit, as the state writes them; one digit less was "changed" after A - B - A)
    }
    // to = 0 (A) or 1 (B); before: called just before the other slot is put in (e.g. to clear derived state)
    inline void switchTo (te::Plugin& p, int to, const StringArray& extra = {}, std::function<void()> before = {})
    {
        auto& state = p.state;
        const int cur = (int) state.getProperty ("abSlot", 0);
        if (to == cur) return;
        auto* um = &p.edit.getUndoManager(); MaxUndo::begin (p, p.getName() + " A / B");
        state.setProperty (cur == 0 ? "abA" : "abB", snapshot (state, extra), um);
        auto other = JSON::parse (state.getProperty (to == 0 ? "abA" : "abB").toString());
        if (auto* obj = other.getDynamicObject())
        {
            if (before) before();
            StringArray gone;
            for (int i = 0; i < state.getNumProperties(); ++i)
            {
                const auto id = state.getPropertyName (i);
                if (! skipped (id.toString(), extra) && ! obj->hasProperty (id)) gone.add (id.toString());
            }
            for (auto& id : gone) state.removeProperty (Identifier (id), um);
            for (auto& nv : obj->getProperties()) if (! skipped (nv.name.toString(), extra)) state.setProperty (nv.name, nv.value, um);     // (c7-8: a slot stored before has the pin in it)
            for (auto prm : p.getAutomatableParameters()) prm->updateFromAttachedValue();
        }
        state.setProperty ("abSlot", to, um);
    }
    // the "A | B" key of the icon windows: a click goes to the other one (2026-12-26, dsp-19: Sampler and Remix FX too)
    inline void flip (te::Plugin& p) { switchTo (p, (int) p.state.getProperty ("abSlot", 0) == 0 ? 1 : 0); }
    inline void key (Graphics& g, te::Plugin& p, Rectangle<float> r)
    {
        const bool b = (int) p.state.getProperty ("abSlot", 0) == 1;
        MaxLook::cardFill (g, r, 9.0f, MaxLook::card2); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.setColour (b ? MaxLook::faint : MaxLook::text); g.drawText ("A", r.withTrimmedRight (r.getWidth() * 0.5f).translated (3.0f, 0.0f), Justification::centred);
        g.setColour (b ? MaxLook::text : MaxLook::faint); g.drawText ("B", r.withTrimmedLeft (r.getWidth() * 0.5f).translated (-3.0f, 0.0f), Justification::centred);
    }
}

//==============================================================================
// (2026-12-26, plugins-40) your own presets for our plug-ins: a preset is the plug-in's state as a small file in
// app-data/Presets/Max/<plug-in>/ (the host's own properties and A / B stay out)
namespace MaxPresets
{
    inline bool kept (const String& id) { return ! id.startsWith ("heard") && ! MaxAB::skipped (id, { "presetUser", "rackAB", "rackA", "rackB", "analyzerMode", "learnedVoice", "learnedFloor", "chainName",
                                                                                                            "voiceSpec", "learnt", "tDelta", "listen" }); }     // (what was learnt from one voice is no setting)
    inline File dirFor (te::Plugin& p)
    {
        auto d = Settings::appDataDir().getChildFile ("Presets").getChildFile ("Max").getChildFile (File::createLegalFileName (p.getPluginType()));
        d.createDirectory(); return d;
    }
    inline Array<File> list (te::Plugin& p) { auto a = dirFor (p).findChildFiles (File::findFiles, false, "*.maxpreset"); a.sort(); return a; }
    inline ValueTree snapshot (te::Plugin& p)
    {
        ValueTree v ("MAXPLUGIN"); StringArray ids;
        for (int i = 0; i < p.state.getNumProperties(); ++i) if (const auto n = p.state.getPropertyName (i).toString(); kept (n)) ids.add (n);
        ids.sort (false);
        for (auto& n : ids) v.setProperty (n, p.state.getProperty (n), nullptr);
        for (auto c : p.state) if (c.hasType ("SLOT") && ! v.getChildWithProperty ("index", c.getProperty ("index")).isValid()) v.appendChild (c.createCopy(), nullptr);         // (the rack's slots)
        return v;
    }
    inline String sum (te::Plugin& p) { return String::toHexString (snapshot (p).toXmlString().hashCode64()); }
    // the settings as they are now are the preset's (the name gets a dot when they change)
    // (2026-12-26, app6-11) part of the undo step that chose the preset: the name goes back with the settings (saving one is no step)
    inline void mark (te::Plugin& p, const String& userName = {}, bool undoable = true)
    {
        auto* um = undoable ? &p.edit.getUndoManager() : nullptr;
        if (userName.isEmpty()) p.state.removeProperty ("presetUser", um); else p.state.setProperty ("presetUser", userName, um);
        p.state.setProperty ("abPresetSum", sum (p), um);
    }
    inline bool changed (te::Plugin& p)             // (looked at 3 times a second at most: a window asks at every paint)
    {
        struct Seen { uint32 at = 0; bool is = false; }; static std::map<uint64, Seen> seen;
        const auto want = p.state.getProperty ("abPresetSum").toString(); if (want.isEmpty()) return false;
        auto& s = seen[p.itemID.getRawID()]; const auto now = Time::getMillisecondCounter();
        if (now - s.at > 330) { s.at = now; s.is = sum (p) != want; }
        return s.is;
    }
    // the name shown in a preset box
    inline String shown (te::Plugin& p, const String& factoryName)
    {
        const auto u = p.state.getProperty ("presetUser").toString();
        return (u.isNotEmpty() ? u : factoryName) + (changed (p) ? String (CharPointer_UTF8 (" \xe2\x80\xa2")) : String());
    }
    inline bool save (te::Plugin& p, const String& name)
    {
        auto f = dirFor (p).getChildFile (File::createLegalFileName (name) + ".maxpreset");
        if (f.existsAsFile()) f = f.getNonexistentSibling (false);                // never over a preset that is there: "name2"
        auto x = snapshot (p).createXml();
        if (x == nullptr || ! x->writeTo (f)) return false;
        mark (p, f.getFileNameWithoutExtension(), false); return true;
    }
    inline void load (te::Plugin& p, const File& f)
    {
        auto x = parseXML (f); if (x == nullptr) return;
        const auto v = ValueTree::fromXml (*x); if (! v.hasType ("MAXPLUGIN")) return;
        auto* um = &p.edit.getUndoManager(); MaxUndo::begin (p, p.getName() + " Preset");
        StringArray gone;
        for (int i = 0; i < p.state.getNumProperties(); ++i) if (const auto n = p.state.getPropertyName (i).toString(); kept (n) && ! v.hasProperty (n)) gone.add (n);
        for (auto& n : gone) p.state.removeProperty (Identifier (n), um);
        for (int i = 0; i < v.getNumProperties(); ++i) if (const auto n = v.getPropertyName (i); kept (n.toString())) p.state.setProperty (n, v.getProperty (n), um);
        for (auto c : v) if (auto s = p.state.getChildWithProperty ("index", c.getProperty ("index")); s.isValid() && v.getChildWithProperty ("index", c.getProperty ("index")) == c)
        {                                                    // (2026-12-26, dsp-2: a chain saved with an empty second slot of the same place - the first one is the real one)
            auto from = c.createCopy(); if (s.hasProperty ("uid")) from.setProperty ("uid", s.getProperty ("uid"), nullptr);   // (the slot's own number: its automation)
            s.copyPropertiesFrom (from, um);
        }
        for (auto prm : p.getAutomatableParameters()) prm->updateFromAttachedValue();
        mark (p, f.getFileNameWithoutExtension());
    }
    inline void askSave (te::Plugin& p, Component& owner)
    {
        auto* aw = new AlertWindow ("Save preset", "A name for this preset of " + p.getName() + ":", MessageBoxIconType::NoIcon);
        aw->addTextEditor ("name", p.state.getProperty ("presetUser").toString());
        aw->addButton ("Save", 1, KeyPress (KeyPress::returnKey)); aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([aw, &p, sp = Component::SafePointer<Component> (&owner)] (int r)
        {
            const auto name = aw->getTextEditorContents ("name").trim();
            if (r != 1 || sp == nullptr || name.isEmpty()) return;
            if (! save (p, name)) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save preset", "The preset could not be written to " + dirFor (p).getFullPathName());
            sp->repaint();
        }), true);
    }
    // the lines every preset menu of ours ends with
    inline void addTo (PopupMenu& m, te::Plugin& p, Component& owner)
    {
        Component::SafePointer<Component> sp (&owner);
        const auto files = list (p); const auto now = p.state.getProperty ("presetUser").toString();
        m.addSeparator();
        if (! files.isEmpty()) m.addSectionHeader ("Your presets");
        for (auto& f : files) m.addItem (f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == now, [&p, f, sp] { if (sp != nullptr) { load (p, f); sp->repaint(); } });
        if (! files.isEmpty()) m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Save preset\xe2\x80\xa6")), [&p, sp] { if (sp != nullptr) askSave (p, *sp); });
        m.addItem ("Show presets folder", ! files.isEmpty(), false, [&p, sp] { if (sp != nullptr) dirFor (p).revealToUser(); });
    }
}
