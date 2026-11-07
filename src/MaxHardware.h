#pragma once
// The hardware look for plug-in windows (approved with Max Comp, design/real_comp.png, 2026-11-07): brushed metal
// faceplates, knobs that look like real ones (light from the upper left: spun aluminium caps on knurled skirts,
// fluted bakelite with a gloss), screws, bat toggles, engraved labels. Static parts are drawn once into images;
// only pointers, needles and lamps are drawn live. Our own drawing - no other product's graphics.
#include "Common.h"
#include "MaxLook.h"

namespace MaxHW
{
    constexpr float imgScale = 2.0f;     // static images are drawn at 2x (sharp on Retina)
    inline constexpr float lightAngle = -2.356f;   // the light: upper left (radians, y down)
    inline String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }

    inline Font font (float size, bool bold = true, float kern = 0.16f)
    {
        Font f (FontOptions (size, bold ? Font::bold : Font::plain));
        f.setExtraKerningFactor (kern);
        return f;
    }
    // an engraved label: a 1 px shadow (dark on a dark plate, light on a light one) under the text
    inline void label (Graphics& g, const String& t, Rectangle<float> r, Colour c, float size, float kern = 0.16f,
                       Justification j = Justification::centred, bool bold = true)
    {
        g.setFont (font (size, bold, kern));
        const bool darkText = c.getPerceivedBrightness() < 0.4f;
        g.setColour (darkText ? Colours::white.withAlpha (0.35f) : Colours::black.withAlpha (0.45f));
        g.drawText (t, r.translated (0, 0.8f), j, false);
        g.setColour (c);
        g.drawText (t, r, j, false);
    }
    inline void labelAt (Graphics& g, const String& t, Point<float> centre, Colour c, float size, float kern = 0.16f, bool bold = true)
    {
        label (g, t, Rectangle<float> (200.0f, size + 6.0f).withCentre (centre), c, size, kern, Justification::centred, bold);
    }

    // a brushed plate: a vertical gradient with fine vertical streaks
    inline void brushed (Graphics& g, Rectangle<float> r, Colour top, Colour bottom, float streak = 0.09f, int seed = 3)
    {
        g.setGradientFill (ColourGradient (top, 0, r.getY(), bottom, 0, r.getBottom(), false));
        g.fillRect (r);
        Random rnd (seed);
        for (float x = r.getX(); x < r.getRight(); x += 0.5f)
        {
            const float v = rnd.nextFloat();
            if (v < 0.35f) continue;
            g.setColour ((v > 0.7f ? Colours::white : Colours::black).withAlpha (streak * rnd.nextFloat() * 0.6f));
            const float y0 = r.getY() + rnd.nextFloat() * r.getHeight() * 0.4f, len = r.getHeight() * (0.3f + 0.7f * rnd.nextFloat());
            g.fillRect (x, y0, 0.5f, jmin (len, r.getBottom() - y0));
        }
    }
    // fine grain (matt plates)
    inline void grain (Graphics& g, Rectangle<float> r, float amount = 0.05f, int seed = 9)
    {
        Random rnd (seed);
        const int n = (int) (r.getWidth() * r.getHeight() * 0.25f);
        for (int i = 0; i < n; ++i)
        {
            g.setColour ((rnd.nextBool() ? Colours::white : Colours::black).withAlpha (amount * rnd.nextFloat()));
            g.fillRect (r.getX() + rnd.nextFloat() * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight(), 0.5f, 0.5f);
        }
    }

    inline void softShadow (Graphics& g, Rectangle<float> e, float alpha, int layers = 6)
    {
        for (int k = layers; k >= 1; --k)
        {
            g.setColour (Colours::black.withAlpha (alpha / (float) layers));
            g.fillEllipse (e.expanded ((float) k * 1.2f));
        }
    }

    inline void screw (Graphics& g, Point<float> c, float r = 5.5f)
    {
        g.setColour (Colours::black.withAlpha (0.6f)); g.fillEllipse (Rectangle<float> (2 * r + 1, 2 * r + 1).withCentre (c.translated (0, 1)));
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), 0, c.y - r, Colour (0xff2f3338), 0, c.y + r, false));
        g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c));
        g.setGradientFill (ColourGradient (Colour (0xffd9dde2), c.x - r * 0.3f, c.y - r * 0.3f, Colour (0xff8d939b), c.x + r, c.y + r, true));
        g.fillEllipse (Rectangle<float> (1.6f * r, 1.6f * r).withCentre (c));
        g.setColour (Colour (0xff3a3d42));
        g.drawLine (c.x - r * 0.6f, c.y - r * 0.25f, c.x + r * 0.6f, c.y + r * 0.25f, 1.4f);
    }

    // a scale around a knob: ticks (and labels) from -225 to +45 degrees
    inline void scale (Graphics& g, Point<float> c, float R, int n, const StringArray& labels, Colour col, Array<int> major = {})
    {
        for (int i = 0; i < n; ++i)
        {
            const float f = (float) i / (float) (n - 1), a = degreesToRadians (-225.0f + 270.0f * f);
            const bool M = major.contains (i) || labels.size() > 0;
            g.setColour (col.withAlpha (0.8f));
            g.drawLine (c.x + (R + 3) * std::cos (a), c.y + (R + 3) * std::sin (a), c.x + (R + (M ? 8.0f : 6.0f)) * std::cos (a), c.y + (R + (M ? 8.0f : 6.0f)) * std::sin (a), M ? 1.1f : 0.7f);
            if (i < labels.size() && labels[i].isNotEmpty())
                labelAt (g, labels[i], { c.x + (R + 17) * std::cos (a), c.y + (R + 17) * std::sin (a) }, col.withAlpha (0.85f), 8.0f, 0.0f, false);
        }
    }

    //==========================================================================
    // knobs: the static body as an image (cached by size), the pointer live
    enum class KnobKind { aluminium, bakelite };

    inline void drawAluBody (Graphics& g, Point<float> c, float R)
    {
        // knurled black skirt, its ridges lit from the upper left
        g.setColour (Colour (0xff0c0c0d)); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
        for (int i = 0; i < 90; ++i)
        {
            const float a = degreesToRadians ((float) i * 4.0f), lit = jmax (0.0f, std::cos (a - lightAngle));
            const uint8 v = (uint8) (18 + 60 * lit * lit);
            g.setColour (Colour (v, v, (uint8) (v + 2)));
            g.drawLine (c.x + R * 0.86f * std::cos (a), c.y + R * 0.86f * std::sin (a), c.x + R * 0.995f * std::cos (a), c.y + R * 0.995f * std::sin (a), 1.3f);
        }
        g.setColour (Colours::black); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
        // the spun aluminium cap: brightness by angle (two lobes along the light), fine rings
        const float r2 = R * 0.74f;
        g.setColour (Colour (0xff050505)); g.fillEllipse (Rectangle<float> (2 * r2 + 3, 2 * r2 + 3).withCentre (c));
        g.setColour (Colour (0xff9aa0a6).withAlpha (0.6f)); g.drawEllipse (Rectangle<float> (2 * r2 + 1.6f, 2 * r2 + 1.6f).withCentre (c), 0.8f);
        const int n = 144;
        for (int i = 0; i < n; ++i)
        {
            const float a0 = MathConstants<float>::twoPi * (float) i / (float) n, a1 = MathConstants<float>::twoPi * (float) (i + 1) / (float) n, m = 0.5f * (a0 + a1);
            const float l = std::pow (std::abs (std::cos (m - lightAngle)), 2.2f) * 105.0f * (std::cos (m - lightAngle) > 0 ? 1.0f : 0.55f);
            const uint8 v = (uint8) jmin (255.0f, 128.0f + l);
            Path p; p.startNewSubPath (c); p.addCentredArc (c.x, c.y, r2, r2, 0, a0 + MathConstants<float>::halfPi, a1 + MathConstants<float>::halfPi + 0.004f); p.closeSubPath();
            g.setColour (Colour (v, v, (uint8) jmin (255, v + 3))); g.fillPath (p);
        }
        for (int k = 2; k < 8; ++k)
        {
            g.setColour ((k % 2 ? Colours::white : Colours::black).withAlpha (0.03f));
            g.drawEllipse (Rectangle<float> (2 * r2 * k / 8.0f, 2 * r2 * k / 8.0f).withCentre (c), 0.5f);
        }
        ColourGradient sh (Colours::white.withAlpha (0.18f), c.x - r2 * 0.3f, c.y - r2 * 0.4f, Colours::black.withAlpha (0.35f), c.x + r2, c.y + r2, true);
        sh.addColour (0.6, Colours::transparentBlack);
        g.setGradientFill (sh); g.fillEllipse (Rectangle<float> (2 * r2, 2 * r2).withCentre (c));
        g.setColour (Colour (0xffc9cdd2)); g.fillEllipse (Rectangle<float> (r2 * 0.24f, r2 * 0.24f).withCentre (c));
    }
    inline void drawBakeliteBody (Graphics& g, Point<float> c, float R)
    {
        // the flange
        {
            ColourGradient fl (Colour (0xff3a3b3e), c.x - R * 0.24f, c.y - R * 0.4f, Colour (0xff060606), c.x + R, c.y + R, true);
            fl.addColour (0.55, Colour (0xff151517));
            g.setGradientFill (fl); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
            g.setColour (Colours::black); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
        }
        // the fluted body, its own shadow on the flange
        const float rb = R * 0.8f;
        softShadow (g, Rectangle<float> (2 * rb, 2 * rb).withCentre (c.translated (1, 2)), 0.6f, 4);
        for (int i = 0; i < 24; ++i)
        {
            const float a0 = degreesToRadians ((float) i * 15.0f), a1 = degreesToRadians ((float) (i + 1) * 15.0f), m = 0.5f * (a0 + a1);
            const float lit = jmax (0.0f, std::cos (m - lightAngle));
            const uint8 v = (uint8) (16 + 38 * lit * lit + (i % 2 ? 6 : 0));
            Path p; p.startNewSubPath (c); p.addCentredArc (c.x, c.y, rb, rb, 0, a0 + MathConstants<float>::halfPi, a1 + MathConstants<float>::halfPi + 0.004f); p.closeSubPath();
            g.setColour (Colour (v, v, (uint8) (v + 1))); g.fillPath (p);
        }
        // the top with a gloss
        const float rt = R * 0.62f;
        ColourGradient top (Colour (0xff2c2d30), c.x - rt * 0.2f, c.y - rt * 0.36f, Colour (0xff0a0a0b), c.x + rt, c.y + rt, true);
        top.addColour (0.7, Colour (0xff131315));
        g.setGradientFill (top); g.fillEllipse (Rectangle<float> (2 * rt, 2 * rt).withCentre (c));
        g.setColour (Colours::black.withAlpha (0.7f)); g.drawEllipse (Rectangle<float> (2 * rt, 2 * rt).withCentre (c), 1.0f);
        {
            Graphics::ScopedSaveState ss (g);
            const Point<float> gc (c.x - rt * 0.3f, c.y - rt * 0.42f);
            g.addTransform (AffineTransform::rotation (degreesToRadians (-28.0f), gc.x, gc.y));
            const auto ge = Rectangle<float> (rt, rt * 0.48f).withCentre (gc);
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.32f), gc.x, gc.y, Colours::white.withAlpha (0.0f), ge.getRight(), gc.y, true));
            g.fillEllipse (ge);
        }
    }

    // the cached body of a knob (with its drop shadow) at 2x
    inline const Image& knobImage (KnobKind kind, float R)
    {
        static std::map<int, Image> cache;
        const int key = (kind == KnobKind::bakelite ? 100000 : 0) + roundToInt (R * 10.0f);
        auto it = cache.find (key);
        if (it != cache.end()) return it->second;
        const float pad = R * 0.45f + 8.0f, side = 2.0f * (R + pad);
        Image img (Image::ARGB, (int) std::ceil (side * imgScale), (int) std::ceil (side * imgScale), true);
        {
            Graphics g (img);
            g.addTransform (AffineTransform::scale (imgScale));
            const Point<float> c (side * 0.5f, side * 0.5f);
            softShadow (g, Rectangle<float> (2.1f * R, 2.0f * R).withCentre (c.translated (R * 0.13f, R * 0.29f)), 0.7f, 8);
            if (kind == KnobKind::bakelite) drawBakeliteBody (g, c, R); else drawAluBody (g, c, R);
        }
        return cache.emplace (key, img).first->second;
    }
    // a knob: body + pointer at `angleDeg` (0 = right, clockwise, y down)
    inline void knobAt (Graphics& g, KnobKind kind, Point<float> c, float R, float angleDeg)
    {
        const auto& img = knobImage (kind, R);
        const float side = (float) img.getWidth() / imgScale;
        g.drawImage (img, Rectangle<float> (side, side).withCentre (c), RectanglePlacement::stretchToFit);
        const float a = degreesToRadians (angleDeg);
        if (kind == KnobKind::bakelite)
        {
            const Line<float> l (c.x + R * 0.3f * std::cos (a), c.y + R * 0.3f * std::sin (a), c.x + R * 0.97f * std::cos (a), c.y + R * 0.97f * std::sin (a));
            g.setColour (Colours::black); g.drawLine (l, R * 0.085f);
            g.setColour (Colour (0xffece6da)); g.drawLine (l, R * 0.05f);
        }
        else
        {
            const float r2 = R * 0.74f;
            const Line<float> l (c.x + r2 * 0.32f * std::cos (a), c.y + r2 * 0.32f * std::sin (a), c.x + r2 * 0.94f * std::cos (a), c.y + r2 * 0.94f * std::sin (a));
            // an engraved line: a light edge below, the dark groove
            g.setColour (Colours::white.withAlpha (0.6f)); g.drawLine (Line<float> (l.getStart().translated (0.6f, 0.8f), l.getEnd().translated (0.6f, 0.8f)), jmax (1.6f, R * 0.07f));
            g.setColour (Colour (0xff141414)); g.drawLine (l, jmax (1.6f, R * 0.07f));
        }
    }
    inline float knobAngle (float frac) { return -225.0f + 270.0f * jlimit (0.0f, 1.0f, frac); }

    // a chrome bat toggle; up = true
    inline void toggle (Graphics& g, Point<float> c, bool up)
    {
        g.setColour (Colours::black.withAlpha (0.6f)); g.fillEllipse (Rectangle<float> (22, 22).withCentre (c.translated (0, 1.5f)));
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), 0, c.y - 10, Colour (0xff2f3338), 0, c.y + 10, false));
        g.fillEllipse (Rectangle<float> (20, 20).withCentre (c));
        g.setColour (Colour (0xff1a1b1d)); g.fillEllipse (Rectangle<float> (13, 13).withCentre (c));
        const float dy = up ? -18.0f : 18.0f;
        g.setColour (Colours::black.withAlpha (0.35f)); g.drawLine (c.x + 2, c.y + 2, c.x + 2, c.y + dy + 4, 5.0f);
        g.setGradientFill (ColourGradient (Colour (0xffeef1f4), c.x - 2.5f, 0, Colour (0xff8a8f96), c.x + 2.5f, 0, false));
        g.drawLine (c.x, c.y, c.x, c.y + dy, 4.5f);
        g.setColour (Colour (0xfff2f4f6)); g.fillEllipse (Rectangle<float> (8.4f, 8.4f).withCentre (c.translated (0, dy)));
        g.setColour (Colour (0xff5a5e64)); g.drawEllipse (Rectangle<float> (8.4f, 8.4f).withCentre (c.translated (0, dy)), 0.6f);
    }

    // a lamp (LED)
    inline void lamp (Graphics& g, Point<float> c, Colour col, bool on, float r = 4.0f)
    {
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.07f)); g.fillEllipse (Rectangle<float> (2 * (r + 2.5f * k), 2 * (r + 2.5f * k)).withCentre (c)); }
        g.setColour (on ? col : col.withMultipliedBrightness (0.25f)); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c));
        if (on) { g.setColour (Colours::white.withAlpha (0.5f)); g.fillEllipse (Rectangle<float> (r, r * 0.7f).withCentre (c.translated (-r * 0.25f, -r * 0.3f))); }
    }

    // a red jewel pilot lamp in a chrome bezel (power)
    inline void jewel (Graphics& g, Point<float> c, bool on, float r = 7.0f)
    {
        const Colour red (0xffe3102b);
        if (on) for (int k = 5; k >= 1; --k) { g.setColour (red.withAlpha (0.06f)); g.fillEllipse (Rectangle<float> (2 * (r + 3.0f * k), 2 * (r + 3.0f * k)).withCentre (c)); }
        g.setColour (Colours::black.withAlpha (0.6f)); g.fillEllipse (Rectangle<float> (2 * r + 6, 2 * r + 6).withCentre (c.translated (0, 1.2f)));
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), c.x - r, c.y - r, Colour (0xff2f3338), c.x + r, c.y + r, false));
        g.fillEllipse (Rectangle<float> (2 * r + 5, 2 * r + 5).withCentre (c));
        ColourGradient lens (on ? Colour (0xffffe0e4) : Colour (0xff6a2a32), c.x - r * 0.3f, c.y - r * 0.35f, on ? Colour (0xff6a0010) : Colour (0xff1a0507), c.x + r, c.y + r, true);
        lens.addColour (0.3, on ? Colour (0xffff5a6e) : Colour (0xff4a1018)); lens.addColour (0.65, on ? red : Colour (0xff2c080d));
        g.setGradientFill (lens); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c));
        g.setColour (Colours::white.withAlpha (on ? 0.18f : 0.08f));     // the facets
        for (int i = 0; i < 12; ++i) { const float a = (float) i * MathConstants<float>::pi / 6.0f; g.drawLine (c.x + r * 0.3f * std::cos (a), c.y + r * 0.3f * std::sin (a), c.x + r * 0.85f * std::cos (a), c.y + r * 0.85f * std::sin (a), 0.6f); }
        g.setColour (Colours::white.withAlpha (0.7f)); g.fillEllipse (Rectangle<float> (r * 0.6f, r * 0.38f).withCentre (c.translated (-r * 0.32f, -r * 0.4f)));
    }

    // the Max Studio badge for the lower left corner of every plug-in: a small enamel plaque in a chrome rim with our
    // mark (the ring and the M of the app icon) and the name
    inline void badge (Graphics& g, Point<float> topLeft)
    {
        const auto r = Rectangle<float> (topLeft.x, topLeft.y, 104, 18);
        g.setColour (Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (r.translated (0, 1.2f).expanded (1), 4);
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), 0, r.getY(), Colour (0xff4a4f55), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 4);
        const auto in = r.reduced (1.2f);
        g.setGradientFill (ColourGradient (Colour (0xff1b1e26), 0, in.getY(), Colour (0xff0b0c10), 0, in.getBottom(), false));
        g.fillRoundedRectangle (in, 3);
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (in.withHeight (in.getHeight() * 0.45f), 3);
        // the mark
        const Point<float> c (in.getX() + 9.5f, in.getCentreY());
        const float R = 5.6f;
        Path ring; ring.addEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
        g.setGradientFill (ColourGradient (Colour (0xff2f7bff), c.x - R, c.y - R, Colour (0xff8a4dff), c.x + R, c.y + R, false));
        g.strokePath (ring, PathStrokeType (1.5f));
        Path m;
        m.startNewSubPath (c.x - 2.6f, c.y + 2.4f); m.lineTo (c.x - 2.6f, c.y - 1.6f);
        m.quadraticTo (c.x - 1.3f, c.y - 2.9f, c.x, c.y - 0.4f);
        m.quadraticTo (c.x + 1.3f, c.y - 2.9f, c.x + 2.6f, c.y - 1.6f); m.lineTo (c.x + 2.6f, c.y + 2.4f);
        g.setColour (Colours::white); g.strokePath (m, PathStrokeType (1.3f, PathStrokeType::curved, PathStrokeType::rounded));
        // the name
        g.setFont (font (7.5f, true, 0.3f)); g.setColour (Colour (0xffe8eaed));
        g.drawText ("MAX", Rectangle<float> (in.getX() + 20, in.getY(), 30, in.getHeight()), Justification::centredLeft, false);
        g.setFont (font (7.5f, false, 0.3f)); g.setColour (Colour (0xffa9aeb6));
        g.drawText ("STUDIO", Rectangle<float> (in.getX() + 45, in.getY(), 50, in.getHeight()), Justification::centredLeft, false);
    }

    // needle ballistics: a damped spring, like a moving coil
    struct Needle
    {
        float pos = 0, vel = 0;
        void step (float target, float dt)
        {
            const float k = 120.0f, d = 16.0f;       // natural ~1.7 Hz, a little under critical damping
            vel += (k * (target - pos) - d * vel) * dt;
            pos += vel * dt;
        }
    };
}
