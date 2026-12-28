#pragma once
// The AI windows' look (2026-11-10: Match to Reference and Auto FX in one design - design/match_reference_pitch.png,
// design/autofx_ai.png): the colours, the spark and the "AI" tag, ring knobs, pill switches and pills, the round Play
// button. Saturated colours only (no yellow / amber).
namespace AiLook
{
    // the house's saturated colours (no yellow / amber)
    // (2026-12-22: the AI windows in the house blue too, no violet - the old names stay)
    namespace C
    {
        const Colour violet (0xff0b63b5), cyan (0xff3d93e6), magenta (0xffe0249f), blue (0xff0b63b5), green (0xff00c853),
                     grey (0xff6f6f6f), lane (0xff0f0f0f), laneRowW (0xff121212), laneRowB (0xff0e0e0e), panel (0xff0f0f0f),
                     line (0xff2a2a2a), text (0xffededed), text2 (0xff989898), text3 (0xff666666);
    }

    inline void spark (Graphics& g, float x, float y, float r, Colour c)
    {
        Path p;
        p.startNewSubPath (x, y - r); p.lineTo (x + r * 0.28f, y - r * 0.28f); p.lineTo (x + r, y); p.lineTo (x + r * 0.28f, y + r * 0.28f);
        p.lineTo (x, y + r); p.lineTo (x - r * 0.28f, y + r * 0.28f); p.lineTo (x - r, y); p.lineTo (x - r * 0.28f, y - r * 0.28f); p.closeSubPath();
        g.setColour (c); g.fillPath (p);
    }
    // text that is never squeezed (2026-11-10, the user: "the texts perfect"): wrapped by words into at most maxLines,
    // the last line ending in an ellipsis when it would run over; returns the height used
    inline float wrapText (Graphics& g, const String& text, Rectangle<float> r, FontOptions font, Colour c, int maxLines = 2,
                           Justification j = Justification::topLeft, float lineSpacing = 2.0f)
    {
        auto layout = [&] (const String& t, TextLayout& tl)
        {
            AttributedString as; as.setWordWrap (AttributedString::byWord); as.setJustification (j); as.setLineSpacing (lineSpacing);
            as.append (t, Font (font), c);
            tl.createLayout (as, r.getWidth());
        };
        TextLayout tl; layout (text, tl);
        if (tl.getNumLines() > maxLines)
        {
            int lo = 0, hi = text.length();
            while (lo < hi)
            {
                const int mid = (lo + hi + 1) / 2;
                TextLayout t2; layout (text.substring (0, mid).trimEnd() + String (CharPointer_UTF8 ("\xe2\x80\xa6")), t2);
                if (t2.getNumLines() <= maxLines) lo = mid; else hi = mid - 1;
            }
            layout (text.substring (0, lo).trimEnd() + String (CharPointer_UTF8 ("\xe2\x80\xa6")), tl);
        }
        tl.draw (g, r.withHeight (std::max (r.getHeight(), tl.getHeight())));
        return tl.getHeight();
    }

    inline void aiTag (Graphics& g, Rectangle<float> r)
    {
        g.setGradientFill (ColourGradient (C::violet, r.getX(), 0, C::cyan, r.getRight(), 0, false));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (9.5f, Font::bold));
        g.drawText ("AI", r, Justification::centred);
    }

    // the look of the panel's controls: ring knobs (violet -> cyan, a bright dot at the tip), pill switches, pills
    struct Look : public LookAndFeel_V4
    {
        // the accents (the AI windows: violet -> cyan; Auto FX since 2026-12-22: the house blue, no purple)
        Colour accA = C::violet, accB = C::cyan, accGrad = C::blue;
        void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
        {
            const auto c0 = s.getProperties().contains ("c0") ? Colour ((uint32) (int64) s.getProperties()["c0"]) : accA;
            const auto c1 = s.getProperties().contains ("c1") ? Colour ((uint32) (int64) s.getProperties()["c1"]) : accB;
            const float r = (float) jmin (w, h) * 0.5f - 6.0f, cx = (float) x + (float) w * 0.5f, cy = (float) y + (float) h * 0.5f;
            Path bg; bg.addCentredArc (cx, cy, r, r, 0.0f, a0, a1, true);
            g.setColour (Colour (0xff282828)); g.strokePath (bg, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            const float a = a0 + pos * (a1 - a0);
            const int steps = 40;
            for (int i = 0; i < steps; ++i)
            {
                const float t0 = a0 + (a - a0) * (float) i / steps, t1 = a0 + (a - a0) * (float) (i + 1) / steps;
                Path seg; seg.addCentredArc (cx, cy, r, r, 0.0f, t0, t1 + 0.01f, true);
                g.setColour (c0.interpolatedWith (c1, (float) i / steps));
                g.strokePath (seg, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            const float px = cx + r * std::sin (a), py = cy - r * std::cos (a);
            g.setColour (c1.withAlpha (0.35f)); g.fillEllipse (px - 8, py - 8, 16, 16);
            g.setColour (Colours::white); g.fillEllipse (px - 4.5f, py - 4.5f, 9, 9);
        }
        void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool) override
        {
            const bool on = b.getToggleState();
            auto r = b.getLocalBounds().toFloat();
            const float h = jmin (20.0f, r.getHeight() - 2.0f), w = h * 1.8f;
            auto sw = Rectangle<float> (r.getX() + 1, r.getCentreY() - h / 2, w, h);
            const auto c = b.getProperties().contains ("on") ? Colour ((uint32) (int64) b.getProperties()["on"]) : accA;
            g.setColour (! b.isEnabled() ? Colour (0xff2b2b2b) : on ? c : Colour (over ? 0xff404040 : 0xff333333));
            g.fillRoundedRectangle (sw, h / 2);
            const float k = h - 6, kx = on ? sw.getRight() - k - 3 : sw.getX() + 3;
            g.setColour (Colours::white.withAlpha (b.isEnabled() ? 1.0f : 0.4f)); g.fillEllipse (kx, sw.getY() + 3, k, k);
            g.setColour ((b.isEnabled() ? C::text : C::text3)); g.setFont (FontOptions (13.0f));
            g.drawText (b.getButtonText(), r.withTrimmedLeft (w + 10), Justification::centredLeft);
        }
        void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            const float rad = b.getProperties().contains ("pill") ? r.getHeight() / 2 : 9.0f;
            if (b.getProperties().contains ("gradient"))
            {
                g.setGradientFill (ColourGradient (accA.brighter (over ? 0.15f : 0.0f), r.getX(), 0, accGrad.brighter (over ? 0.15f : 0.0f), r.getRight(), 0, false));
                g.fillRoundedRectangle (r, rad);
                if (! b.isEnabled()) { g.setColour (Colour (0x99141418)); g.fillRoundedRectangle (r, rad); }
                return;
            }
            auto c = on ? (b.getProperties().contains ("on") ? Colour ((uint32) (int64) b.getProperties()["on"]) : accA) : Colour (0xff2a2a2a);
            if (over && ! on) c = c.brighter (0.12f);
            if (down) c = c.darker (0.1f);
            g.setColour (c); g.fillRoundedRectangle (r, rad);
        }
        void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
        {
            auto r = b.getLocalBounds();
            g.setColour (b.isEnabled() ? C::text : C::text3);
            g.setFont (FontOptions (b.getProperties().contains ("big") ? 14.0f : 12.5f, b.getProperties().contains ("big") ? Font::bold : Font::plain));
            if (b.getProperties().contains ("spark"))
            {
                const int tw = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), b.getButtonText());
                const float x = (float) r.getCentreX() - (float) tw / 2 - 10;
                spark (g, x, (float) r.getCentreY(), 6.0f, Colours::white);
                g.drawText (b.getButtonText(), r.withTrimmedLeft (14), Justification::centred);
                return;
            }
            g.drawText (b.getButtonText(), r, Justification::centred);
        }
    };

    // the transport's round Play / Pause button
    struct PlayButton : public Button
    {
        bool playing = false;
        Colour colour = C::violet;
        PlayButton() : Button ("Play") {}
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (colour.withAlpha (over ? 0.45f : 0.3f)); g.fillEllipse (r);
            r = r.reduced (4.0f);
            g.setColour (down ? colour.darker (0.15f) : colour); g.fillEllipse (r);
            const float cx = r.getCentreX(), cy = r.getCentreY(), s = r.getWidth() * 0.22f;
            g.setColour (Colours::white);
            if (playing) { g.fillRoundedRectangle (cx - s * 0.95f, cy - s, s * 0.6f, s * 2, 1.5f); g.fillRoundedRectangle (cx + s * 0.35f, cy - s, s * 0.6f, s * 2, 1.5f); }
            else { Path p; p.addTriangle (cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, cx + s * 1.1f, cy); g.fillPath (p); }
        }
    };
    struct StopButton : public Button
    {
        StopButton() : Button ("Stop") {}
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (Colour (over ? 0xff373737 : 0xff2a2a2a)); g.fillRoundedRectangle (r, 9.0f);
            g.setColour (Colours::white); g.fillRect (r.withSizeKeepingCentre (11, 11));
        }
    };

}
