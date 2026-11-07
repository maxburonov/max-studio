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
        g.setColour (c); g.setFont (MaxLook::caps (size, 0.22f)); g.drawText (s.toUpperCase(), r, j, false);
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
