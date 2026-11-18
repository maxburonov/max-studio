#pragma once
// The Max AI sign (user 2026-11-18 10:28, design/max_ai_icons.png option B "Wave M"): the M of Max drawn as one sound
// wave, a dot under it (the voice). Ours. flow (0..1, moving) slides a light along the wave while Max AI works.
namespace MaxAiGlyph
{
    inline Path wave (Rectangle<float> r)
    {
        // drawn in a 48 x 48 box
        const float s = jmin (r.getWidth(), r.getHeight()) / 48.0f, x0 = r.getCentreX() - 24.0f * s, y0 = r.getCentreY() - 24.0f * s;
        auto P = [&] (float x, float y) { return Point<float> (x0 + x * s, y0 + y * s); };
        Path p;
        p.startNewSubPath (P (6, 33));
        p.cubicTo (P (10, 33), P (11, 14), P (15, 14));
        p.cubicTo (P (19, 14), P (20, 30), P (24, 30));
        p.cubicTo (P (28, 30), P (29, 14), P (33, 14));
        p.cubicTo (P (37, 14), P (38, 33), P (42, 33));
        return p;
    }

    // a: the wave's colour, b: its light; flow < 0 = still (a soft gradient a -> b)
    inline void draw (Graphics& g, Rectangle<float> r, float flow, Colour a, Colour b, bool withDot = true)
    {
        const float s = jmin (r.getWidth(), r.getHeight()) / 48.0f;
        auto w = wave (r);
        const auto bb = w.getBounds();
        if (flow < 0.0f) g.setGradientFill (ColourGradient (a, bb.getX(), 0, b, bb.getRight(), 0, false));
        else
        {
            const double f = flow - std::floor (flow);
            ColourGradient cg (a, bb.getX(), 0, a, bb.getRight(), 0, false);
            cg.addColour (jlimit (0.01, 0.99, f), b);
            cg.addColour (jlimit (0.0, 1.0, f - 0.18), a);
            cg.addColour (jlimit (0.0, 1.0, f + 0.18), a);
            g.setGradientFill (cg);
        }
        g.strokePath (w, PathStrokeType (jmax (1.4f, 4.2f * s), PathStrokeType::curved, PathStrokeType::rounded));
        if (withDot && s > 0.3f)
        {
            g.setColour (b);
            const float d = 5.4f * s;
            g.fillEllipse (r.getCentreX() - d / 2, r.getCentreY() - 24.0f * s + 38.5f * s - d / 2, d, d);
        }
    }
}
