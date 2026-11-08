#pragma once
#include "Common.h"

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
// A / B for our plug-ins (one implementation for every window): the slot's settings are the plug-in's own state
// properties; the host's (power, name, window place, side chain, freeze...) are never swapped. A setting that is
// missing from the stored slot was at its default there, so it is removed (back to the default), not left as it is.
// Switching is not an undo step (undo after it would mix the two slots).
// A run of mouse-wheel turns on one control is one undo step: a new step starts when the control changes or
// the wheel was still for 0.6 s (without this a wheel change merged into whatever was done before it)
namespace MaxWheel
{
    inline void step (UndoManager& um, const void* control, const String& name)
    {
        static const void* last = nullptr;
        static double lastMs = 0;
        const double now = Time::getMillisecondCounterHiRes();
        if (control != last || now - lastMs > 600.0) um.beginNewTransaction (name);
        last = control; lastMs = now;
    }
}

namespace MaxAB
{
    inline const StringArray& hostProps()
    {
        static const StringArray s { "enabled", "customName", "sidechainSourceID", "windowX", "windowY", "windowLocked", "frozen", "process", "id", "type",
                                     "macroParameters", "remapOnTempoChange" };
        return s;
    }
    inline bool skipped (const String& id, const StringArray& extra) { return id.startsWith ("ab") || hostProps().contains (id) || extra.contains (id); }
    inline String snapshot (const ValueTree& state, const StringArray& extra)
    {
        DynamicObject::Ptr o = new DynamicObject();
        for (int i = 0; i < state.getNumProperties(); ++i)
        {
            const auto id = state.getPropertyName (i);
            if (! skipped (id.toString(), extra)) o->setProperty (id, state.getProperty (id));
        }
        return JSON::toString (var (o.get()), true);
    }
    // to = 0 (A) or 1 (B); before: called just before the other slot is put in (e.g. to clear derived state)
    inline void switchTo (te::Plugin& p, int to, const StringArray& extra = {}, std::function<void()> before = {})
    {
        auto& state = p.state;
        const int cur = (int) state.getProperty ("abSlot", 0);
        if (to == cur) return;
        state.setProperty (cur == 0 ? "abA" : "abB", snapshot (state, extra), nullptr);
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
            for (auto& id : gone) state.removeProperty (Identifier (id), nullptr);
            for (auto& nv : obj->getProperties()) state.setProperty (nv.name, nv.value, nullptr);
            for (auto prm : p.getAutomatableParameters()) prm->updateFromAttachedValue();
        }
        state.setProperty ("abSlot", to, nullptr);
    }
}
