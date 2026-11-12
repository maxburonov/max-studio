#pragma once
// Max Virtual Mix Rack (306): the modules' own faces, measured on the reference's pictures (knob places and sizes by a
// circle fit, labels by OCR, colours sampled - design/max_rack_char.html, approved look 2026-11-12) and drawn our way.
// The static part of a face is a picture made from that page (resources/rackfaces/<module>.png, design/export_rack_faces.js);
// what moves is drawn here: the knob bodies (our one knob design), VU needles, LEDs, keys' lamps, the toggle lever.
// The places come from src/MaxRackFacesData.inc (maxdsp/tools/vmrfit/gen_rack_faces.py). A face is 214 x 570.
#include "Common.h"

namespace MaxRackFaces
{
    enum class Kind { knob, selector, vu, grLeds, ratio, key, toggle, strip, valKey, fader, hslider, grNeedle, readout, screwSlot, micPic };
    struct Stop { const char* word; float angle; };
    struct Item
    {
        Kind kind; float x, y, r; int style; uint32 colour; const char* control; float a0, a1;
        std::vector<Stop> stops; const char* word = ""; float w = 0, h = 0, lx = 0, ly = 0, step = 0; int n = 0; float px = 0, py = 0, L = 0;
    };
    struct Face { const char* id; const char* png; std::vector<Item> items; };

    inline const std::vector<Face>& faces()
    {
        static const std::vector<Face> f {
           #include "MaxRackFacesData.inc"
        };
        return f;
    }
    inline const Face* find (const String& id) { for (auto& f : faces()) if (id == f.id) return &f; return nullptr; }

    // the face's picture from the app's resources (by its original file name)
    inline Image picture (const Face& f)
    {
        static std::map<String, Image> cache;
        auto it = cache.find (f.id); if (it != cache.end()) return it->second;
        Image img;
        for (int i = 0; i < MaxStudioData::namedResourceListSize; ++i)
            if (String (MaxStudioData::originalFilenames[i]) == f.png)
            {
                int size = 0;
                if (auto* d = MaxStudioData::getNamedResource (MaxStudioData::namedResourceList[i], size)) img = ImageFileFormat::loadFrom (d, (size_t) size);
            }
        cache[f.id] = img; return img;
    }

    // any picture from the app's resources by its original file name (cached; invalid when missing)
    inline Image resourceImage (const String& file)
    {
        static std::map<String, Image> cache;
        auto it = cache.find (file); if (it != cache.end()) return it->second;
        Image img;
        for (int i = 0; i < MaxStudioData::namedResourceListSize; ++i)
            if (String (MaxStudioData::originalFilenames[i]) == file)
            {
                int size = 0;
                if (auto* d = MaxStudioData::getNamedResource (MaxStudioData::namedResourceList[i], size)) img = ImageFileFormat::loadFrom (d, (size_t) size);
            }
        cache[file] = img; return img;
    }
    // the mic modules: the picture of the chosen mic ("Classic_Tubes__FG-49__2_.png": the word's other characters as _)
    inline Image micPicture (const String& module, const String& word)
    {
        String w; for (auto ch : word) w += CharacterFunctions::isLetterOrDigit (ch) || ch == '-' ? String::charToString (ch) : String ("_");
        return resourceImage (module + "__" + w + ".png");
    }

    inline Colour shade (Colour c, float k)   // the page's shade(): k > 0 towards white, k < 0 towards black
    {
        auto f = [k] (uint8 v) { return (uint8) roundToInt (k < 0 ? v * (1 + k) : v + (255 - v) * k); };
        return Colour (f (c.getRed()), f (c.getGreen()), f (c.getBlue()));
    }
    inline Colour capColour (const Item& it)
    {
        // (the user 13:16) livelier colours: the same saturation / contrast lift the face pictures got (saturate 1.22)
        Colour c;
        switch (it.style) { case 0: c = Colour (0xff141518); break; case 1: c = Colour (0xffdad6c7); break; case 2: c = Colour (0xff94a1a4); break; default: c = Colour (it.colour); }
        return c.withMultipliedSaturation (1.5f).withMultipliedBrightness (1.05f);   // as the pictures: saturate 1.5 (user 13:18)
    }

    // ONE knob design (the user 2026-11-12 10:14 / 10:48): a thin dark knurled skirt, a big domed cap in the knob's colour,
    // a bevel, a soft sheen, the same white pointer. Angle in degrees, 0 = up, clockwise.
    inline void drawKnob (Graphics& g, Point<float> c, float r, Colour cap, bool blackCap, float angleDeg)
    {
        const auto bb = Rectangle<float> (2 * r, 2 * r).withCentre (c);
        { Path p; p.addEllipse (bb); DropShadow (Colours::black.withAlpha (0.5f), roundToInt (r / 2.5f), { roundToInt (r * 0.14f), roundToInt (r * 0.2f) }).drawForPath (g, p); }
        { ColourGradient sk (Colour (0xff6a6d73), bb.getX() + bb.getWidth() * 0.2f, bb.getY(), Colour (0xff08090a), bb.getX() + bb.getWidth() * 0.8f, bb.getBottom(), false);
          sk.addColour (0.5, Colour (0xff2a2c30)); g.setGradientFill (sk); g.fillEllipse (bb); }
        g.setColour (Colours::black); g.drawEllipse (bb, 0.7f);
        const int n = jmax (36, roundToInt (r * 3)); const float kl = jmax (1.6f, r * 0.1f);
        for (int k = 0; k < n; ++k)
        {
            const float b = k * MathConstants<float>::twoPi / n;
            g.setColour (std::sin (b - 0.8f) < 0 ? Colour (0xff7a7d83) : Colour (0xff050506));
            g.drawLine (c.x + r * std::sin (b), c.y - r * std::cos (b), c.x + (r - kl) * std::sin (b), c.y - (r - kl) * std::cos (b), 0.7f);
        }
        const float rc = r * 0.84f; const auto cb = Rectangle<float> (2 * rc, 2 * rc).withCentre (c);
        { ColourGradient cg (shade (cap, 0.3f), cb.getX() + cb.getWidth() * 0.36f, cb.getY() + cb.getHeight() * 0.3f, shade (cap, -0.5f), cb.getX() + cb.getWidth() * 0.36f + 2 * rc * 0.9f, cb.getY() + cb.getHeight() * 0.3f, true);
          cg.addColour (0.55, cap); g.setGradientFill (cg); g.fillEllipse (cb); }
        g.setColour (Colours::black.withAlpha (0.7f)); g.drawEllipse (cb, 0.8f);
        { ColourGradient bv (Colours::white.withAlpha (0.45f), cb.getX() + cb.getWidth() * 0.2f, cb.getY(), Colours::black.withAlpha (0.5f), cb.getX() + cb.getWidth() * 0.8f, cb.getBottom(), false);
          bv.addColour (0.5, Colours::white.withAlpha (0.0f)); g.setGradientFill (bv); g.drawEllipse (cb.reduced (0.9f), 1.4f); }
        { Graphics::ScopedSaveState ss (g); const Point<float> sp (c.x - rc * 0.3f, c.y - rc * 0.38f);
          g.addTransform (AffineTransform::rotation (degreesToRadians (-35.0f), sp.x, sp.y));
          g.setColour (Colours::white.withAlpha (blackCap ? 0.13f : 0.32f)); g.fillEllipse (Rectangle<float> (rc * 0.84f, rc * 0.4f).withCentre (sp)); }
        // (the user 13:18) light falls on the knobs from the upper left: a lit area on the cap, hot rims upper left, shade lower right
        {
            const float L = blackCap ? 0.55f : 0.8f;
            ColourGradient lg (Colours::white.withAlpha (0.42f * L), cb.getX() + cb.getWidth() * 0.32f, cb.getY() + cb.getHeight() * 0.26f,
                               Colours::white.withAlpha (0.0f), cb.getX() + cb.getWidth() * 0.32f + rc * 1.24f, cb.getY() + cb.getHeight() * 0.26f, true);
            lg.addColour (0.45, Colours::white.withAlpha (0.12f * L)); g.setGradientFill (lg); g.fillEllipse (cb);
            auto arc = [&] (float R, float d0, float d1, Colour col, float w)
            { Path p; p.addCentredArc (c.x, c.y, R, R, 0, degreesToRadians (d0), degreesToRadians (d1), true); g.setColour (col); g.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded)); };
            arc (rc - 0.8f, -110, 10, Colours::white.withAlpha (0.55f * L + 0.2f), 1.4f);
            arc (r - 0.6f, -100, -10, Colours::white.withAlpha (0.35f * L + 0.15f), 1.0f);
            arc (rc - 0.8f, 80, 190, Colours::black.withAlpha (0.45f), 1.6f);
        }
        const float a = degreesToRadians (angleDeg), p0 = rc * 0.15f, p1 = rc * 0.95f, w = jmax (1.6f, r / 9.5f);
        const Line<float> ln (c.x + p0 * std::sin (a), c.y - p0 * std::cos (a), c.x + p1 * std::sin (a), c.y - p1 * std::cos (a));
        Path pp; pp.startNewSubPath (ln.getStart()); pp.lineTo (ln.getEnd());
        g.setColour (Colours::black.withAlpha (0.45f)); g.strokePath (pp, PathStrokeType (w + 1.2f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Colour (0xfff6f7f9)); g.strokePath (pp, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // the VU needle's angle for a level in VU (0 VU = -18 dBFS): the scale numbers' measured places seen from the pivot
    inline float vuAngle (const Item& it, float vu)
    {
        static const float nums[][3] { { -20, .095f, .53f }, { -10, .193f, .253f }, { -7, .296f, .173f }, { -5, .37f, .147f }, { -3, .474f, .12f }, { -1, .607f, .133f },
                                       { 0, .689f, .173f }, { 1, .778f, .227f }, { 2, .867f, .307f }, { 3, .948f, .44f } };
        auto angOf = [&] (const float* n) { return radiansToDegrees (std::atan2 (it.x + n[1] * it.w - it.px, it.py - (it.y + n[2] * it.h))); };
        if (vu <= -20) return jmap (jlimit (-40.0f, -20.0f, vu), -40.0f, -20.0f, -64.0f, angOf (nums[0]));
        for (int k = 0; k < 9; ++k)
            if (vu <= nums[k + 1][0]) return jmap (vu, nums[k][0], nums[k + 1][0], angOf (nums[k]), angOf (nums[k + 1]));
        return jmin (angOf (nums[9]) + (vu - 3) * 3.0f, angOf (nums[9]) + 6);
    }

    // the parts a click / drag reaches
    inline Rectangle<float> screwRect (const Item& it) { return Rectangle<float> (2 * it.r + 6, 2 * it.r + 6).withCentre ({ it.x, it.y }); }
    inline bool hitKnob (const Item& it, Point<float> p) { return (it.kind == Kind::knob || it.kind == Kind::selector) && *it.control && p.getDistanceFrom ({ it.x, it.y }) <= it.r + 3; }
    inline Rectangle<float> keyRect (const Item& it) { return { it.x, it.y, it.w, it.h }; }
    inline Rectangle<float> ratioRect (const Item& it, int k) { return { it.x + k * it.step - it.step * 0.5f, it.ly - 8, it.step, 22 }; }
    inline Rectangle<float> toggleRect (const Item& it) { return Rectangle<float> (40, 50).withCentre ({ it.x, it.y }); }
    inline Rectangle<float> faderRect (const Item& it) { return { it.x - 12, it.y - 4, 24, it.h + 8 }; }
    inline Rectangle<float> sliderRect (const Item& it) { return { it.x - 4, it.y - 10, it.w + 8, 20 }; }
}
