#pragma once
#include "Common.h"

//==============================================================================
// The window shown while Max Studio starts (design/splash_screen2.png, variant A, the name in white: user 2026-11-09):
// "MAX STUDIO" (MAX bold, STUDIO light), the version, a coloured sound line, and the real start-up stage with a bar.
// Borderless, 660 x 400, in the middle of the main screen. It is drawn at once at every stage (the start-up runs
// before the message loop), stays at least 0.8 s, and fades out when the main window is up.
class SplashWindow : public Component, private Timer
{
public:
    SplashWindow()
    {
        setOpaque (false);
        setSize (660, 400);
        const auto area = Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                        ? Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea : Rectangle<int> (0, 0, 1280, 800);
        setCentrePosition (area.getCentre());
        shownAt = Time::getMillisecondCounterHiRes();
    }

    static bool enabled() { return Settings::get().getBoolValue ("startup.splash", true); }

    void show()
    {
        addToDesktop (ComponentPeer::windowIsTemporary | ComponentPeer::windowIsSemiTransparent);
        setAlwaysOnTop (true);
        setVisible (true);
        toFront (false);
        drawNow();
    }

    // a new start-up stage: the text under the name and how far along the start is (0..1); drawn right away
    void stage (const String& text, float progress)
    {
        what = text;
        done = jmax (done, jlimit (0.0f, 1.0f, progress));
        drawNow();
    }

    // the main window is up: wait for the 0.8 s, then fade out and delete `self`
    static void finish (std::unique_ptr<SplashWindow>& self)
    {
        if (self == nullptr) return;
        self->stage ("Ready", 1.0f);
        self->closing = true;
        self->owner = &self;
        self->startTimerHz (60);
    }

    // tests: the picture
    Image snapshot() { return createComponentSnapshot (getLocalBounds(), true, 1.0f); }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        Path shape; shape.addRoundedRectangle (r.reduced (0.5f), 16.0f);
        g.reduceClipRegion (shape);
        // background: a soft blue glow in the middle of near-black
        g.setGradientFill (ColourGradient (Colour (0xff171a2c), r.getCentreX(), r.getHeight() * 0.45f, Colour (0xff0b0b0f), r.getCentreX(), r.getHeight() * 1.05f, true));
        g.fillPath (shape);
        g.setColour (Colour (0xff2a2a30)); g.strokePath (shape, PathStrokeType (1.0f));

        // MAX STUDIO in white: MAX bold, STUDIO light
        const float size = 66.0f;
        Font bold (FontOptions (size, Font::bold)), light (FontOptions (size, Font::plain));
        light = light.withExtraKerningFactor (0.015f);
        bold = bold.withExtraKerningFactor (0.015f);
        const String a ("MAX"), b (" STUDIO");
        const float wa = GlyphArrangement::getStringWidth (bold, a), wb = GlyphArrangement::getStringWidth (light, b);
        float x = r.getCentreX() - (wa + wb) * 0.5f;
        const float y = 120.0f;
        g.setColour (Colours::white);
        g.setFont (bold);  g.drawText (a, Rectangle<float> (x, y, wa + 4.0f, 80.0f), Justification::centredLeft, false);
        g.setFont (light); g.setColour (Colours::white.withAlpha (0.92f));
        g.drawText (b, Rectangle<float> (x + wa, y, wb + 4.0f, 80.0f), Justification::centredLeft, false);

        g.setColour (Colour (0xff8a8a94)); g.setFont (FontOptions (12.5f, Font::bold));
        g.drawText ("Version " + String (JUCE_APPLICATION_VERSION_STRING) + String (CharPointer_UTF8 (" \xc2\xb7 ")) + platform(),
                    Rectangle<float> (0.0f, 204.0f, r.getWidth(), 20.0f), Justification::centred);

        // the sound line: louder in the middle, blue -> violet -> pink, fading at both ends
        Path wave;
        const float cy = 272.0f;
        for (float px = 0.0f; px <= r.getWidth(); px += 2.0f)
        {
            const float env = std::exp (-std::pow ((px - r.getCentreX()) / 170.0f, 2.0f));
            const float yv = cy + std::sin (px * 0.21f + phase) * std::sin (px * 0.037f + 1.0f + phase * 0.3f) * 17.0f * env;
            if (px == 0.0f) wave.startNewSubPath (px, yv); else wave.lineTo (px, yv);
        }
        ColourGradient lineCol (Colour (0x001f6bff), 0.0f, cy, Colour (0x00ff2ec4), r.getWidth(), cy, false);
        lineCol.addColour (0.3, Colour (0xff1f6bff)); lineCol.addColour (0.5, Colour (0xff8b5cf6)); lineCol.addColour (0.7, Colour (0xffff2ec4));
        g.setGradientFill (lineCol);
        g.strokePath (wave, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));

        // the stage and its bar
        auto bottom = Rectangle<float> (40.0f, r.getHeight() - 42.0f, r.getWidth() - 80.0f, 20.0f);
        g.setColour (Colour (0xffb4b4bb)); g.setFont (FontOptions (12.0f, Font::bold));
        const float tw = jmin (300.0f, GlyphArrangement::getStringWidth (g.getCurrentFont(), what) + 8.0f);
        g.drawText (what, bottom.removeFromLeft (tw), Justification::centredLeft, true);
        bottom.removeFromLeft (10.0f);
        auto bar = bottom.withSizeKeepingCentre (bottom.getWidth(), 3.0f);
        g.setColour (Colour (0xff24242c)); g.fillRoundedRectangle (bar, 1.5f);
        auto filled = bar.withWidth (bar.getWidth() * done);
        ColourGradient barCol (Colour (0xff1f6bff), bar.getX(), 0.0f, Colour (0xffff2ec4), bar.getRight(), 0.0f, false);
        barCol.addColour (0.5, Colour (0xff7c3aed));
        g.setGradientFill (barCol); g.fillRoundedRectangle (filled, 1.5f);
    }

private:
    String what { "Starting" };
    float done = 0.0f, phase = 0.0f;
    double shownAt = 0.0;
    bool closing = false;
    std::unique_ptr<SplashWindow>* owner = nullptr;

    static String platform()
    {
       #if JUCE_MAC && JUCE_ARM
        return "Apple Silicon";
       #elif JUCE_MAC
        return "Intel Mac";
       #else
        return SystemStats::getOperatingSystemName();
       #endif
    }

    void drawNow()
    {
        repaint();
        if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
    }

    void timerCallback() override
    {
        phase += 0.08f;
        repaint();
        if (! closing) return;
        const double age = Time::getMillisecondCounterHiRes() - shownAt;
        if (age < 800.0) return;
        const float a = getAlpha() - 0.07f;
        if (a > 0.0f) { setAlpha (a); return; }
        stopTimer();
        if (owner != nullptr) MessageManager::callAsync ([o = owner] { o->reset(); });
    }
};
