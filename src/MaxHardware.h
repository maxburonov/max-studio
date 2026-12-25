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
        // (2026-12-26, design-29) widely spaced captions of 6 - 9 px could not be read: 9.5 px, set closer, so a word stays as wide
        // as it was drawn. Numbers of a dial (hardly any spacing) keep their size
        if (size < 9.5f && kern >= 0.1f) { kern = jmax (0.0f, size * (0.56f + kern) / 9.5f - 0.56f); size = 9.5f; }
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

    // a real bat-handle toggle switch, seen from the front and a little above: a chrome hex nut on a threaded
    // bushing, a tapered chrome lever with a ball tip, its shadow on the panel. Down = the lever comes towards you
    // (shorter, bigger tip), up = away (longer, smaller tip)
    inline void toggleReal (Graphics& g, Point<float> c, bool up)
    {
        // the nut: a hexagon, light from the top left
        Path hex;
        for (int i = 0; i < 6; ++i)
        {
            const float a = MathConstants<float>::pi / 6.0f + (float) i * MathConstants<float>::pi / 3.0f;
            const Point<float> p (c.x + 11.5f * std::cos (a), c.y + 11.5f * std::sin (a));
            if (i == 0) hex.startNewSubPath (p); else hex.lineTo (p);
        }
        hex.closeSubPath();
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillPath (hex, AffineTransform::translation (1.2f, 2.2f));
        g.setGradientFill (ColourGradient (Colour (0xfff3f4f6), c.x - 9, c.y - 10, Colour (0xff3c4046), c.x + 9, c.y + 10, false));
        g.fillPath (hex);
        // the facets of the hexagon: each a slightly different shade
        for (int i = 0; i < 6; ++i)
        {
            const float a0 = MathConstants<float>::pi / 6.0f + (float) i * MathConstants<float>::pi / 3.0f, a1 = a0 + MathConstants<float>::pi / 3.0f;
            Path f;
            f.startNewSubPath (c.x + 11.5f * std::cos (a0), c.y + 11.5f * std::sin (a0));
            f.lineTo (c.x + 11.5f * std::cos (a1), c.y + 11.5f * std::sin (a1));
            f.lineTo (c.x + 8.2f * std::cos (a1), c.y + 8.2f * std::sin (a1));
            f.lineTo (c.x + 8.2f * std::cos (a0), c.y + 8.2f * std::sin (a0));
            f.closeSubPath();
            const float lightA = std::cos ((a0 + a1) * 0.5f + 2.356f);     // facing the light (top left) = brighter
            g.setColour (lightA > 0 ? Colours::white.withAlpha (0.22f * lightA) : Colours::black.withAlpha (-0.28f * lightA));
            g.fillPath (f);
        }
        g.setColour (Colours::black.withAlpha (0.55f)); g.strokePath (hex, PathStrokeType (0.7f));
        // the threaded bushing
        const auto bush = Rectangle<float> (12.4f, 12.4f).withCentre (c);
        g.setGradientFill (ColourGradient (Colour (0xff9aa0a7), c.x - 6, c.y - 6, Colour (0xff23262a), c.x + 6, c.y + 6, false));
        g.fillEllipse (bush);
        g.setColour (Colours::black.withAlpha (0.35f));
        for (float k = 0.0f; k < 3.0f; k += 1.0f) g.drawEllipse (bush.reduced (1.2f + k * 1.4f), 0.5f);
        g.setColour (Colour (0xff0d0e10)); g.fillEllipse (Rectangle<float> (5.6f, 5.6f).withCentre (c));

        // the lever
        const float len = up ? 19.0f : 13.5f, tipR = up ? 4.3f : 5.3f, dir = up ? -1.0f : 1.0f;
        const Point<float> tip (c.x, c.y + dir * len);
        // its shadow on the panel (down and to the right, soft)
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (Colours::black.withAlpha (0.10f));
            g.drawLine (c.x + 2.0f, c.y + 2.0f, tip.x + 3.0f + (float) k, tip.y + 4.0f + (float) k, 4.5f + (float) k * 1.6f);
        }
        // a tapered rod with a cylinder's shading
        Path rod;
        rod.startNewSubPath (c.x - 2.8f, c.y); rod.lineTo (tip.x - 1.9f, tip.y); rod.lineTo (tip.x + 1.9f, tip.y); rod.lineTo (c.x + 2.8f, c.y); rod.closeSubPath();
        ColourGradient cyl (Colour (0xff4a4f55), c.x - 2.8f, 0, Colour (0xff2a2d31), c.x + 2.8f, 0, false);
        cyl.addColour (0.30, Colour (0xfff7f8fa)); cyl.addColour (0.48, Colour (0xffc9ced4)); cyl.addColour (0.75, Colour (0xff6b7077));
        g.setGradientFill (cyl); g.fillPath (rod);
        // the ball tip: a sphere lit from the top left
        const auto ball = Rectangle<float> (tipR * 2.0f, tipR * 2.0f).withCentre (tip);
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (ball.translated (0.8f, 1.2f));
        ColourGradient sph (Colours::white, tip.x - tipR * 0.45f, tip.y - tipR * 0.5f, Colour (0xff33373c), tip.x + tipR, tip.y + tipR, true);
        sph.addColour (0.35, Colour (0xffd9dde2)); sph.addColour (0.7, Colour (0xff7d838a));
        g.setGradientFill (sph); g.fillEllipse (ball);
        g.setColour (Colours::black.withAlpha (0.4f)); g.drawEllipse (ball, 0.5f);
    }

    // a real red LED: a chrome bezel, a domed lens. Off: dark wine red glass. On: a hot core, the dome lit
    // through, a little red light on the panel around it
    inline void ledReal (Graphics& g, Point<float> c, bool on, float r = 4.5f)
    {
        if (on)
            for (int k = 5; k >= 1; --k) { g.setColour (Colour (0xffff1e12).withAlpha (0.045f)); g.fillEllipse (Rectangle<float> (2 * (r + 2.2f * k), 2 * (r + 2.2f * k)).withCentre (c)); }
        // the bezel
        const float br = r + 2.2f;
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillEllipse (Rectangle<float> (2 * br, 2 * br).withCentre (c.translated (0.6f, 1.2f)));
        g.setGradientFill (ColourGradient (Colour (0xffeef0f3), c.x - br, c.y - br, Colour (0xff2c2f34), c.x + br, c.y + br, false));
        g.fillEllipse (Rectangle<float> (2 * br, 2 * br).withCentre (c));
        g.setColour (Colour (0xff0a0b0c)); g.fillEllipse (Rectangle<float> (2 * r + 1.2f, 2 * r + 1.2f).withCentre (c));
        // the lens
        const auto lens = Rectangle<float> (2 * r, 2 * r).withCentre (c);
        if (on)
        {
            ColourGradient gl (Colour (0xffffd2c4), c.x - r * 0.1f, c.y - r * 0.05f, Colour (0xff6e0203), c.x + r, c.y + r, true);
            gl.addColour (0.18, Colour (0xffff6a4a)); gl.addColour (0.45, Colour (0xffff1a10)); gl.addColour (0.8, Colour (0xffb5060a));
            g.setGradientFill (gl);
        }
        else
        {
            ColourGradient gl (Colour (0xff5a1418), c.x - r * 0.3f, c.y - r * 0.35f, Colour (0xff120203), c.x + r, c.y + r, true);
            gl.addColour (0.5, Colour (0xff330709));
            g.setGradientFill (gl);
        }
        g.fillEllipse (lens);
        // the dome's reflection (the room light) and a rim at the bottom
        g.setColour (Colours::white.withAlpha (on ? 0.55f : 0.35f));
        g.fillEllipse (Rectangle<float> (r * 0.85f, r * 0.5f).withCentre (c.translated (-r * 0.28f, -r * 0.45f)));
        g.setColour ((on ? Colour (0xffff8a70) : Colour (0xff6a2024)).withAlpha (0.5f));
        g.drawEllipse (lens.reduced (0.6f), 0.6f);
    }

    // a lamp (LED)
    inline void lamp (Graphics& g, Point<float> c, Colour col, bool on, float r = 4.0f)
    {
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.07f)); g.fillEllipse (Rectangle<float> (2 * (r + 2.5f * k), 2 * (r + 2.5f * k)).withCentre (c)); }
        g.setColour (on ? col : col.withMultipliedBrightness (0.25f)); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c));
        if (on) { g.setColour (Colours::white.withAlpha (0.5f)); g.fillEllipse (Rectangle<float> (r, r * 0.7f).withCentre (c.translated (-r * 0.25f, -r * 0.3f))); }
    }

    // a jewel lamp in a chrome bezel; `glow` 0 (dark) .. 1 (fully lit), so it can follow a level
    inline void jewel (Graphics& g, Point<float> c, float glow, float r = 7.0f, Colour col = Colour (0xffe3102b))
    {
        glow = jlimit (0.0f, 1.0f, glow);
        for (int k = 6; k >= 1; --k) { g.setColour (col.withAlpha (0.07f * glow)); g.fillEllipse (Rectangle<float> (2 * (r + 3.2f * k), 2 * (r + 3.2f * k)).withCentre (c)); }
        g.setColour (Colours::black.withAlpha (0.6f)); g.fillEllipse (Rectangle<float> (2 * r + r * 0.9f, 2 * r + r * 0.9f).withCentre (c.translated (0, 1.5f)));
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), c.x - r, c.y - r, Colour (0xff2f3338), c.x + r, c.y + r, false));
        g.fillEllipse (Rectangle<float> (2 * r + r * 0.8f, 2 * r + r * 0.8f).withCentre (c));
        auto mix = [&] (Colour off, Colour on) { return off.interpolatedWith (on, glow); };
        ColourGradient lens (mix (Colour (0xff6a2a32), Colour (0xfffff0f3)), c.x - r * 0.3f, c.y - r * 0.35f, mix (Colour (0xff1a0507), col.withMultipliedBrightness (0.45f)), c.x + r, c.y + r, true);
        lens.addColour (0.3, mix (Colour (0xff4a1018), col.brighter (0.5f))); lens.addColour (0.65, mix (Colour (0xff2c080d), col));
        g.setGradientFill (lens); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c));
        g.setColour (Colours::white.withAlpha (0.08f + 0.12f * glow));     // the facets
        for (int i = 0; i < 12; ++i) { const float a = (float) i * MathConstants<float>::pi / 6.0f; g.drawLine (c.x + r * 0.3f * std::cos (a), c.y + r * 0.3f * std::sin (a), c.x + r * 0.85f * std::cos (a), c.y + r * 0.85f * std::sin (a), 0.6f); }
        g.setColour (Colours::white.withAlpha (0.7f)); g.fillEllipse (Rectangle<float> (r * 0.6f, r * 0.38f).withCentre (c.translated (-r * 0.32f, -r * 0.4f)));
    }

    // a slide switch: a dark slot, a knurled aluminium thumb at the left (false) or the right (true)
    inline void slideSwitch (Graphics& g, Point<float> c, float pos)
    {
        const auto slot = Rectangle<float> (52, 16).withCentre (c);
        g.setColour (Colour (0xff1a0209).darker (0.3f)); g.fillRoundedRectangle (slot, 3);
        g.setColour (Colours::black); g.drawRoundedRectangle (slot, 3, 1);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (slot.reduced (1).withHeight (3));
        const float x = c.x - 12 + 24 * jlimit (0.0f, 1.0f, pos);
        const auto th = Rectangle<float> (24, 12).withCentre ({ x, c.y });
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (th.translated (0, 1.5f), 2);
        g.setGradientFill (ColourGradient (Colour (0xffe9ecef), 0, th.getY(), Colour (0xff6f757c), 0, th.getBottom(), false));
        g.fillRoundedRectangle (th, 2);
        g.setColour (Colour (0xff2a2d31));
        for (int i = -2; i <= 2; ++i) g.drawLine (x + 3.0f * i, th.getY() + 2, x + 3.0f * i, th.getBottom() - 2, 0.8f);
    }

    // the preset window: recessed smoked glass lit warm from behind, cream text, arrows at the ends
    inline void presetWindow (Graphics& g, Rectangle<float> r, const String& name)
    {
        g.setGradientFill (ColourGradient (Colour (0xff050505), 0, r.getY(), Colour (0xff3a3d42), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r.expanded (2), 3);
        const auto w = r.reduced (1);
        g.setGradientFill (ColourGradient (Colour (0xff3b2610), w.getCentreX(), w.getCentreY() + 4, Colour (0xff0d0905), w.getRight(), w.getCentreY(), true));
        g.fillRoundedRectangle (w, 2);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (w.withHeight (3));
        const Colour cream (0xfff6e7c8);
        const String t = name.toUpperCase();
        g.setFont (font (9.0f, true, 0.14f));
        g.setColour (Colour (0xffffc46b).withAlpha (0.18f));
        for (auto d : { Point<float> (-0.8f, 0), Point<float> (0.8f, 0), Point<float> (0, -0.8f), Point<float> (0, 0.8f) })
            g.drawText (t, r.reduced (22, 0).translated (d.x, d.y), Justification::centred, true);
        g.setColour (cream.withAlpha (0.55f));
        g.drawText (u8 ("\xe2\x97\x82"), r.withWidth (22), Justification::centred, false);
        g.drawText (u8 ("\xe2\x96\xb8"), r.withTrimmedLeft (r.getWidth() - 22), Justification::centred, false);
        g.setColour (cream); g.drawText (t, r.reduced (22, 0), Justification::centred, true);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), w.getX(), w.getY(), Colours::transparentWhite, w.getX() + w.getWidth() * 0.5f, w.getBottom(), false));
        g.fillRoundedRectangle (w, 2);
    }

    // a brushed aluminium key (pressed = a little lower, the light along its top edge shorter)
    inline void aluKey (Graphics& g, Rectangle<float> r, const String& text, bool pressed, float hover = 0.0f)
    {
        g.setColour (Colour (0xff050505)); g.fillRoundedRectangle (r.expanded (2), 4);
        const auto k = r.translated (0, pressed ? 1.5f : 0.0f);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (k.translated (0, 2), 3);
        g.setGradientFill (ColourGradient (Colour (0xffe3e6e9).brighter (0.06f * hover), 0, k.getY(), Colour (0xffa9aeb4), 0, k.getBottom(), false));
        g.fillRoundedRectangle (k, 3);
        Random rnd ((int) (r.getX() * 7 + r.getY()));
        for (float x = k.getX() + 1; x < k.getRight() - 1; x += 0.7f)
        {
            g.setColour ((rnd.nextBool() ? Colours::white : Colours::black).withAlpha (0.05f * rnd.nextFloat()));
            g.fillRect (x, k.getY() + 1, 0.5f, k.getHeight() - 2);
        }
        g.setColour (Colours::white.withAlpha (pressed ? 0.4f : 0.7f)); g.fillRect (k.getX() + 1, k.getY() + 1, k.getWidth() - 2, 1.0f);
        label (g, text, k.withTrimmedTop (2), Colour (0xff26292d), 7.0f, 0.16f);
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
