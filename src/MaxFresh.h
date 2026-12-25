#pragma once
// The look of Max Glow and Max Breath (design/maxglow_fresh.png, design/maxbreath_fresh.png, approved 2026-11-08):
// a night-glass display on top, a frosted light deck below with soft white knobs in value rings, round white keys.
// Shared pieces: the knob cap, a knob with its ring, a round key, the plug-in's top bar (power lamp, presets, A/B,
// undo / redo), the display and deck backgrounds.
#include "Common.h"
#include "MaxHardware.h"
#include "MaxLook.h"

namespace MaxFresh
{
    using namespace MaxHW;

    // a soft white knob cap with its shadow (cached by size)
    inline const Image& whiteKnob (float R)
    {
        static std::map<int, Image> cache;
        auto it = cache.find (roundToInt (R * 10));
        if (it != cache.end()) return it->second;
        const float pad = R * 0.6f + 8.0f, side = 2 * (R + pad);
        Image img (Image::ARGB, (int) std::ceil (side * imgScale), (int) std::ceil (side * imgScale), true);
        {
            Graphics g (img); g.addTransform (AffineTransform::scale (imgScale));
            const Point<float> c (side * 0.5f, side * 0.5f);
            for (int k = 8; k >= 1; --k)
            {
                g.setColour (Colour (0xff3c4678).withAlpha (0.035f));
                g.fillEllipse (Rectangle<float> (2 * R + 2.5f * k, 2 * R + 2.5f * k).withCentre (c.translated (0, R * 0.22f + k * 0.8f)));
            }
            ColourGradient cap (Colours::white, c.x - R * 0.24f, c.y - R * 0.4f, Colour (0xffdde2f0), c.x + R * 0.5f, c.y + R, true);
            cap.addColour (0.45, Colour (0xfff4f6fc));
            g.setGradientFill (cap); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c));
            g.setColour (Colour (0xff7882b4).withAlpha (0.18f)); g.drawEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (c), 1.0f);
            g.setColour (Colours::white.withAlpha (0.9f)); g.drawEllipse (Rectangle<float> (2 * R - 3, 2 * R - 3).withCentre (c.translated (0, -0.5f)), 0.8f);
        }
        return cache.emplace (roundToInt (R * 10), img).first->second;
    }

    // a knob: the value ring (accent up to the value), the cap, a short accent pointer, the value and the name on the cap
    inline void knob (Graphics& g, Point<float> c, float r, float v, const String& value, const String& name, const String& unit, Colour col)
    {
        const float R = r + 9.0f;
        const float a0 = degreesToRadians (-135.0f), a1 = degreesToRadians (135.0f), av = a0 + (a1 - a0) * jlimit (0.0f, 1.0f, v);
        Path track; track.addCentredArc (c.x, c.y, R, R, 0.0f, a0, a1, true);
        g.setColour (Colour (0xff7882aa).withAlpha (0.22f)); g.strokePath (track, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        if (v > 0.002f)
        {
            Path val; val.addCentredArc (c.x, c.y, R, R, 0.0f, a0, av, true);
            g.setColour (col.withAlpha (0.25f)); g.strokePath (val, PathStrokeType (7.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (col); g.strokePath (val, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const auto& cap = whiteKnob (r);
        const float side = (float) cap.getWidth() / imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (c), RectanglePlacement::stretchToFit);
        const Point<float> p0 (c.x + r * 0.66f * std::sin (av), c.y - r * 0.66f * std::cos (av)),
                           p1 (c.x + r * 0.84f * std::sin (av), c.y - r * 0.84f * std::cos (av));
        g.setColour (col.withAlpha (0.3f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (col); g.drawLine ({ p0, p1 }, 3.0f);
        const bool big = r > 50;
        g.setColour (Colour (0xff4b5170));
        g.setFont (FontOptions (big ? 38.0f : 25.0f).withStyle ("Light"));
        g.drawText (value, Rectangle<float> (r * 2, big ? 40.0f : 28.0f).withCentre (c.translated (0, big ? -2.0f : -1.0f)), Justification::centred, false);
        g.setFont (font (7.5f, true, 0.3f)); g.setColour (Colour (0xff8a90ad));
        const float ny = big ? 30.0f : 22.0f;
        g.drawText (name, Rectangle<float> (r * 2.2f, 10).withCentre (c.translated (0, ny)), Justification::centred, false);
        if (unit.isNotEmpty())
            g.drawText (unit, Rectangle<float> (r * 2, 10).withCentre (c.translated (0, ny + 10.0f)), Justification::centred, false);
    }

    // a round white key; lit (a glow in the accent) when on. The caller draws its icon.
    inline void roundKey (Graphics& g, Point<float> c, float r, bool on, Colour col)
    {
        if (on) for (int k = 4; k >= 1; --k) { g.setColour (col.withAlpha (0.06f)); g.fillEllipse (Rectangle<float> (2 * r + 4.0f * k, 2 * r + 4.0f * k).withCentre (c)); }
        const auto& cap = whiteKnob (r);
        const float side = (float) cap.getWidth() / imgScale;
        g.drawImage (cap, Rectangle<float> (side, side).withCentre (c), RectanglePlacement::stretchToFit);
    }
    inline void powerIcon (Graphics& g, Point<float> c, Colour ink)
    {
        Path p; p.addCentredArc (c.x, c.y, 7.0f, 7.0f, 0.0f, degreesToRadians (35.0f), degreesToRadians (325.0f), true);
        g.setColour (ink); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
        g.drawLine (c.x, c.y - 9.0f, c.x, c.y - 2.0f, 1.8f);
    }
    inline void speakerIcon (Graphics& g, Point<float> c, Colour ink)
    {
        Path p;
        p.startNewSubPath (c.x - 8, c.y - 2.5f); p.lineTo (c.x - 5, c.y - 2.5f); p.lineTo (c.x - 1, c.y - 6.5f); p.lineTo (c.x - 1, c.y + 6.5f);
        p.lineTo (c.x - 5, c.y + 2.5f); p.lineTo (c.x - 8, c.y + 2.5f); p.closeSubPath();
        g.setColour (ink); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        Path w; w.addCentredArc (c.x, c.y, 4.5f, 4.5f, 0.0f, degreesToRadians (45.0f), degreesToRadians (135.0f), true);
        w.addCentredArc (c.x, c.y, 8.0f, 8.0f, 0.0f, degreesToRadians (40.0f), degreesToRadians (140.0f), true);
        g.strokePath (w, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    inline void keyCaption (Graphics& g, Point<float> keyC, float r, const String& t)
    {
        g.setFont (font (8.0f, true, 0.3f)); g.setColour (Colour (0xff7d84a3));
        g.drawText (t, Rectangle<float> (90, 10).withCentre (keyC.translated (0, -r - 14)), Justification::centred, false);
    }

    // a pill key on the display (model keys, Auto-learn)
    inline void pill (Graphics& g, Rectangle<float> r, const String& t, bool on, Colour c, bool hover)
    {
        const float rad = r.getHeight() * 0.5f;
        if (on)
        {
            for (int k = 4; k >= 1; --k) { g.setColour (c.withAlpha (0.05f)); g.fillRoundedRectangle (r.expanded (2.0f * k), rad + 2.0f * k); }
            g.setColour (c.withAlpha (0.28f)); g.fillRoundedRectangle (r, rad);
        }
        g.setColour (on ? c : Colour (0xff2a3058).brighter (hover ? 0.4f : 0.0f)); g.drawRoundedRectangle (r.reduced (0.75f), rad, 1.2f);
        g.setFont (font (9.5f, true, 0.18f)); g.setColour (on ? Colours::white : Colour (0xff7c84ad));
        g.drawText (t, r, Justification::centred, false);
    }

    // the backgrounds: the bar, the night display (tinted with the plug-in's colour), the frosted deck
    inline void paintBar (Graphics& g, int W)
    {
        g.setColour (Colour (0xff16171b)); g.fillRect (0, 0, W, 30);
        g.setColour (Colour (0xff0a0a0c)); g.fillRect (0, 29, W, 1);
    }
    inline void paintDisplay (Graphics& g, Rectangle<float> d, Colour glowFrom, Colour mid)
    {
        ColourGradient bg (glowFrom, d.getCentreX(), d.getBottom() + 40, Colour (0xff05060c), d.getCentreX(), d.getY() - 120, true);
        bg.addColour (0.45, mid);
        g.setGradientFill (bg); g.fillRect (d);
        grain (g, d, 0.02f, 23);
    }
    inline void paintDeck (Graphics& g, Rectangle<float> deck, Colour top, Colour bottom)
    {
        g.setGradientFill (ColourGradient (top, 0, deck.getY(), bottom, 0, deck.getBottom(), false));
        g.fillRect (deck);
        ColourGradient sheen (Colours::white.withAlpha (0.7f), deck.getCentreX(), deck.getY(), Colours::white.withAlpha (0.0f), deck.getCentreX() + 300, deck.getY(), true);
        g.setGradientFill (sheen); g.fillRect (deck);
        g.setColour (Colour (0xff7882aa).withAlpha (0.035f));
        for (float x = -deck.getHeight(); x < deck.getWidth(); x += 3.0f)
            g.drawLine (x, deck.getBottom(), x + deck.getHeight(), deck.getY(), 1.0f);
        g.setColour (Colours::white.withAlpha (0.6f)); g.fillRect (deck.withHeight (1));
    }
    inline void title (Graphics& g, Rectangle<float> display, const String& spaced, const String& sub, Colour subCol)
    {
        g.setColour (Colour (0xfff2f4ff)); g.setFont (font (15.0f, false, 0.55f));
        g.drawText (spaced, Rectangle<float> (display.getX(), display.getY() + 14, display.getWidth(), 20), Justification::centred, false);
        g.setFont (font (8.5f, true, 0.45f)); g.setColour (subCol);
        g.drawText (sub, Rectangle<float> (display.getX(), display.getY() + 38, display.getWidth(), 12), Justification::centred, false);
    }

    // the top bar: power lamp, preset < > and list, A / B, undo / redo
    struct TopBar
    {
        const Point<float> powerC { 700, 15 };         // (2026-12-26, design-37: top right, as in our other plug-ins, in the plug-in's colour - red said "recording")
        Colour lampCol { 0xff7a3cff };                 // the owner sets its accent before it paints
        const Rectangle<float> prevR { 40, 5, 16, 20 }, nextR { 56, 5, 16, 20 }, presetR { 74, 5, 210, 20 }, aR { 294, 5, 22, 20 }, bR { 320, 5, 22, 20 },
                               undoR { 354, 5, 20, 20 }, redoR { 376, 5, 20, 20 };

        void paint (Graphics& g, Point<float> mouse, bool enabled, const String& preset, bool slotB, te::Plugin* undoOf = nullptr) const
        {
            const Colour barText (0xffe8e8ec), barDim (0xff8a8b93);
            lamp (g, powerC, lampCol, enabled, 3.6f);
            g.setFont (FontOptions (12.0f)); g.setColour (prevR.contains (mouse) ? barText : barDim);
            g.drawText (u8 ("\xe2\x80\xb9"), prevR, Justification::centred, false);
            g.setColour (nextR.contains (mouse) ? barText : barDim);
            g.drawText (u8 ("\xe2\x80\xba"), nextR, Justification::centred, false);
            g.setColour (Colour (0xff202127).brighter (presetR.contains (mouse) ? 0.08f : 0.0f)); g.fillRoundedRectangle (presetR, 4);
            g.setFont (FontOptions (11.0f)); g.setColour (barText);
            g.drawText (preset, presetR.reduced (10, 0), Justification::centredLeft, true);
            g.setColour (barDim); g.drawText (u8 ("\xe2\x96\xbe"), presetR.reduced (8, 0), Justification::centredRight, false);
            for (auto [r, t, on] : { std::tuple<Rectangle<float>, const char*, bool> { aR, "A", ! slotB }, { bR, "B", slotB } })
            {
                g.setColour (on ? Colour (0xff34353d) : Colour (0xff202127)); g.fillRoundedRectangle (r, 3);
                g.setFont (FontOptions (11.0f, Font::bold)); g.setColour (on ? Colours::white : barDim);
                g.drawText (t, r, Justification::centred, false);
            }
            auto ink = [&] (bool redo, Rectangle<float> r) { return undoOf != nullptr ? MaxUndo::ink (*undoOf, redo, r.contains (mouse)) : r.contains (mouse) ? barText : barDim; };
            g.setFont (FontOptions (12.0f)); g.setColour (ink (false, undoR));
            g.drawText (u8 ("\xe2\x86\xb6"), undoR, Justification::centred, false);
            g.setColour (ink (true, redoR));
            g.drawText (u8 ("\xe2\x86\xb7"), redoR, Justification::centred, false);
        }

        // a click on the bar: true if it was handled
        template <typename PluginT>
        bool click (Component& owner, PluginT& plugin, Point<float> pos) const
        {
            const int n = (int) PluginT::presets().size();
            const int cur = (int) plugin.state.getProperty ("presetIndex", -1);
            if (pos.getDistanceFrom (powerC) < 12) { plugin.setEnabled (! plugin.isEnabled()); return true; }
            if (prevR.contains (pos)) { plugin.loadPreset (((cur < 0 ? 0 : cur) + n - 1) % n); return true; }
            if (nextR.contains (pos)) { plugin.loadPreset (((cur < 0 ? -1 : cur) + 1) % n); return true; }
            if (presetR.contains (pos))
            {
                PopupMenu m;
                Component::SafePointer<Component> sp (&owner);
                for (int i = 0; i < n; ++i) m.addItem (PluginT::presets()[(size_t) i].name, true, i == cur, [&plugin, i, sp] { plugin.loadPreset (i); if (sp != nullptr) sp->repaint(); });
                MaxPresets::addTo (m, plugin, owner);
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (&owner).withMousePosition());
                return true;
            }
            if (aR.contains (pos) || bR.contains (pos))
            {
                const bool isB = (int) plugin.state.getProperty ("abSlot", 0) == 1;
                if (bR.contains (pos) != isB) MaxAB::switchTo (plugin, isB ? 0 : 1);
                return true;
            }
            if (undoR.contains (pos)) { MaxUndo::run (plugin, false); return true; }
            if (redoR.contains (pos)) { MaxUndo::run (plugin, true); return true; }
            return false;
        }
    };
}
