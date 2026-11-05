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
        const uint32 c[] = { 0xffff5a6e, 0xffff9a4a, 0xffffd23f, 0xff4fe07a, 0xff2fd6b4, 0xff38b6ff, 0xff9b7bff, 0xffef62e6 };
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
    inline void knob (Graphics& g, Rectangle<float> area, const String& label, const String& value, float frac, Colour col, bool enabled = true)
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
            g.setColour (lit.withAlpha (0.25f)); g.strokePath (arc, PathStrokeType (8.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (lit); g.strokePath (arc, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        const float br = r - 14.0f;
        g.setGradientFill (ColourGradient (Colour (0xff2a2a2d), c.x - br * 0.4f, c.y - br * 0.5f, Colour (0xff111113), c.x + br * 0.6f, c.y + br, true));
        g.fillEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c));
        g.setColour (Colours::white.withAlpha (0.10f)); g.drawEllipse (Rectangle<float> (br * 2, br * 2).withCentre (c), 1.0f);
        g.setColour (enabled ? Colours::white : faint);
        g.drawLine (Line<float> (c, at (ang, br * 0.82f)), 2.2f);
        area.removeFromTop (4);
        // the names may be wider than the knob: they spill a little into the gap
        g.setColour (faint); g.setFont (caps (8.5f, 0.12f));
        g.drawText (label, area.removeFromTop (12).expanded (14.0f, 0.0f), Justification::centred, false);
        g.setColour (enabled ? text : faint); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (value, area.removeFromTop (16).expanded (14.0f, 0.0f), Justification::centred, false);
    }
}

