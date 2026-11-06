#pragma once

#if defined (__APPLE__)
 #include <objc/message.h>       // (before JUCE: plain C runtime calls, used by the Intel plugin bridge)
 #include <objc/runtime.h>
#endif
#include <JuceHeader.h>
#include "MaxStudioData.h"

namespace te = tracktion;
using namespace juce;
using namespace std::literals;

// Text size on screen: on a 1x display (no Retina) text under 11 px runs together and looks cheap, so it is made a
// little bigger there (7.5 -> 9.6, 9 -> 10.2, 10 -> 10.6); on a Retina display every size stays as designed.
namespace UI
{
    inline float fs (float size)
    {
        static const bool lowDensity = []
        {
            if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) return d->scale < 1.5;
            return false;
        }();
        return lowDensity && size < 11.0f ? 11.0f - (11.0f - size) * 0.4f : size;
    }
}

//==============================================================================
// Max Studio colour tokens. Two themes: "Dark" (graphite + orange) and
// "Logic" (sampled from a reference DAW on the author's screen).
struct Palette
{
    Colour bg0, bg1, bg2, bg3, bg4;      // darkest -> lightest surfaces
    Colour line, line2;
    Colour text, text2, text3;
    Colour accent, accent2;
    Colour topBar, topText, lcd, lcdText, lcdDim;
    Colour lane, laneAlt, ruler, header, headerSel, sidePanel;
    Colour green, red, yellow;
    Colour mute, solo, rec;
    bool clipsFullColour = false;
    bool animate = true;                 // live lights, pulses, smooth hover (every theme)
};

namespace Themes
{
    inline Palette dark()
    {
        // Logic Pro 13 dark (measured from Apple's screenshots): neutral near-black greys, no tint;
        // tracks #141414, track headers #1d1d1d, bars #262626 / #282828, mixer #171717, LCD #0f1110
        Palette p;
        p.bg0 = Colour (0xff141414); p.bg1 = Colour (0xff1d1d1d); p.bg2 = Colour (0xff262626);
        p.bg3 = Colour (0xff313131); p.bg4 = Colour (0xff474747);
        p.line = Colour (0xff2a2a2a); p.line2 = Colour (0xff3a3a3a);
        p.text = Colour (0xffeaeaea); p.text2 = Colour (0xffb6b6b6); p.text3 = Colour (0xff868686);
        p.accent = Colour (0xff2f7de1); p.accent2 = Colour (0xff5aa2f0);
        p.topBar = Colour (0xff282828); p.topText = p.text;
        p.lcd = Colour (0xff0f1110); p.lcdText = Colour (0xffeaeaea); p.lcdDim = Colour (0xff6c6c6c);
        p.lane = Colour (0xff161616); p.laneAlt = Colour (0xff141414); p.ruler = Colour (0xff161616);
        p.header = Colour (0xff262626); p.headerSel = Colour (0xff323232); p.sidePanel = Colour (0xff1d1d1d);   // LP13 headers #262626
        p.green = Colour (0xff367745); p.red = Colour (0xffe0423b); p.yellow = Colour (0xffe6c03a);
        p.mute = Colour (0xff2f7de1); p.solo = Colour (0xffe6c03a); p.rec = Colour (0xffe0423b);
        p.clipsFullColour = true;
        return p;
    }

    inline Palette logic()
    {
        // Studio Grey = Logic Pro's grey (measured from Apple's screenshots): light grey control bar #9b9b9b with dark
        // symbols, toolbar #404040, track headers #4d4d4d (selected #5c5c5c), tracks #2c2c2c, ruler #3f3f3f,
        // mixer #535353 with strips #4b4b4b, LCD #21242b; neutral greys everywhere else
        Palette p;
        p.bg0 = Colour (0xff2c2c2c); p.bg1 = Colour (0xff484848); p.bg2 = Colour (0xff3f3f3f);
        p.bg3 = Colour (0xff5e5e5e); p.bg4 = Colour (0xff707070);
        p.line = Colour (0xff343434); p.line2 = Colour (0xff5a5a5a);
        p.text = Colour (0xfff2f2f2); p.text2 = Colour (0xffcfcfcf); p.text3 = Colour (0xff9a9a9a);
        p.accent = Colour (0xff2c6fb9); p.accent2 = Colour (0xff6fa8ff);
        p.topBar = Colour (0xff9b9b9b); p.topText = Colour (0xff1e1e1e);
        p.lcd = Colour (0xff21242b); p.lcdText = Colour (0xffe9edf5); p.lcdDim = Colour (0xff7e8597);
        p.lane = Colour (0xff2c2c2c); p.laneAlt = Colour (0xff2a2a2a); p.ruler = Colour (0xff3f3f3f);
        p.header = Colour (0xff4d4d4d); p.headerSel = Colour (0xff5c5c5c); p.sidePanel = Colour (0xff4d4d4d);
        p.green = Colour (0xff34c76f); p.red = Colour (0xffd6403a); p.yellow = Colour (0xffe6c03a);
        p.mute = Colour (0xff2c6fb9); p.solo = Colour (0xffe6c03a); p.rec = Colour (0xffbe2a23);
        p.clipsFullColour = true;
        return p;
    }
}

//==============================================================================
// Global, changeable palette + listeners (theme switching at runtime).
struct ThemeManager : public ChangeBroadcaster, private DarkModeSettingListener
{
    enum class Mode { system, dark, logic, aurora };

    static ThemeManager& get()  { static ThemeManager tm; return tm; }

    const Palette& p() const    { return palette; }
    Mode getMode() const        { return mode; }

    void setMode (Mode m)       { mode = m; refresh(); }

    void refresh()
    {
        bool useLogic = mode == Mode::logic
                     || (mode == Mode::system && ! Desktop::getInstance().isDarkModeActive());
        // (the lavender "Max 2026" theme was removed; a project / setting that still asks for it gets Studio Grey)
        useLogic = useLogic || mode == Mode::aurora;
        palette = useLogic ? Themes::logic() : Themes::dark();
        isLogic = useLogic;
        sendChangeMessage();
    }

    bool isLogicTheme() const   { return isLogic; }

private:
    // "System" mode follows macOS light / dark live, without restarting
    ThemeManager()              { refresh(); Desktop::getInstance().addDarkModeSettingListener (this); }
    void darkModeSettingChanged() override { if (mode == Mode::system) refresh(); }
    Palette palette;
    Mode mode = Mode::system;
    bool isLogic = false;
};

inline const Palette& P()       { return ThemeManager::get().p(); }

// Track colours: a fixed, curated palette (deep and rich, not neon, not pastel) - no random hues.
// The user can edit the 16 swatches (Settings > Appearance > Track colours) or pick a preset.
namespace TrackPalette
{
    inline const StringArray& names()
    {
        static const StringArray n { "Crimson", "Orange", "Amber", "Lime", "Green", "Teal", "Cyan", "Blue",
                                     "Indigo", "Violet", "Magenta", "Pink", "Brown", "Slate", "Steel", "Graphite" };
        return n;
    }
    // presets: 0 Max Deep, 1 Classic, 2 Muted, 3 Mono, 4 Logic (default: Logic Pro's bright, clean track colours)
    inline Array<Colour> preset (int which);
    // the Max Deep colours before 2026-11-05: tracks still in one of them get the new one when a project opens
    inline Colour updatedColour (Colour c)
    {
        static const uint32 old[] = { 0xffd1434f, 0xffe27a33, 0xffe6a92e, 0xff8dbb3f, 0xff3fa66b, 0xff2fa39a, 0xff3aa7d6, 0xff4a7fe0,
                                      0xff6a63d9, 0xff9a5dd6, 0xffcc4fb0, 0xffe0587f, 0xff9a6a4a, 0xff6f7c93, 0xff8c97a8, 0xff5b6270 };
        // and the "Studio" preset before 2026-11-05 (now the Logic Pro 13 colours)
        static const uint32 oldStudio[] = { 0xffe5484d, 0xfff0883e, 0xfff3c044, 0xffa3cf3f, 0xff58c05a, 0xff35b39c, 0xff3ec2e6, 0xff3d8ef0,
                                            0xff616fe6, 0xff9d6ae4, 0xffd45bcf, 0xffee6aa0, 0xffbf8656, 0xff7f8ca3, 0xffa8b2c0, 0xff6c7078 };
        for (int i = 0; i < 16; ++i)
        {
            if (c.getARGB() == old[i]) return preset (0)[i];
            if (c.getARGB() == oldStudio[i]) return preset (4)[i];
        }
        return c;
    }

    inline Array<Colour> preset (int which)
    {
        if (which == 4)
        {
            // Logic Pro 13's track colours, measured from Apple's 2026 screenshots (amber, green, teal, cyan, blue, indigo,
            // violet, magenta, brown); crimson, orange, lime and pink made in the same way (no reds in those pictures)
            const uint32 logic[] = { 0xffcc2b3b, 0xffd36d1c, 0xffcba212, 0xff84b521, 0xff2bb250, 0xff11c9a4, 0xff0997cc, 0xff1671b7,
                                     0xff4643d7, 0xff7638d3, 0xffc728c9, 0xffd12f7c, 0xffa6692e, 0xff5e6f8c, 0xff7b8796, 0xff4e545e };
            Array<Colour> a;
            for (auto c : logic) a.add (Colour (c));
            return a;
        }
        // measured from Logic's own regions (green 1BA231, yellow C9A510, purple 5F40D6, blue 376EAB, magenta 983CB9),
        // the rest made in the same rich, mid-bright way
        const uint32 deep[] = { 0xffc62f3b, 0xffd2691e, 0xffc9a510, 0xff6fa51b, 0xff1ba231, 0xff1a9c8a, 0xff1f95c4, 0xff376eab,
                                0xff4a4fd0, 0xff5f40d6, 0xff983cb9, 0xffc9346e, 0xff8a5a33, 0xff5e6f8c, 0xff7b8796, 0xff4e545e };
        Array<Colour> a;
        for (auto c : deep)
        {
            Colour col (c);
            if (which == 1) col = col.withMultipliedSaturation (1.12f).withMultipliedBrightness (1.06f);      // Classic: a bit brighter
            if (which == 2) col = col.withMultipliedSaturation (0.62f).withMultipliedBrightness (0.92f);      // Muted
            if (which == 3) col = Colour::greyLevel (col.getPerceivedBrightness() * 0.85f + 0.08f);           // Mono
            a.add (col);
        }
        return a;
    }
}

// Startup timing: every launch writes how long each step took to Logs/startup.log on the Max Studio drive
// (or the app-data folder), so a slow start can be traced to its step
namespace StartupLog
{
    inline void stage (const String& what)
    {
        static const double t0 = Time::getMillisecondCounterHiRes();
        static double last = t0;
        static int lines = 0;
        if (++lines > 60) return;            // only the start of the session
        auto now = Time::getMillisecondCounterHiRes();
        auto line = String (now - t0, 0).paddedLeft (' ', 6) + " ms  (+" + String (now - last, 0) + ")  " + what;
        last = now;
        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_STARTUP", {}).isNotEmpty()) std::cerr << "STARTUP " << line << std::endl;
        File drive ("/Volumes/T9/Max Studio/Logs");
        auto f = drive.isDirectory() ? drive.getChildFile ("startup.log")
                                     : File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("startup.log");
        if (lines == 1) f.replaceWithText ("Max Studio " + String (JUCE_APPLICATION_VERSION_STRING) + "  " + Time::getCurrentTime().toString (true, true) + "\n");
        f.appendText (line + "\n");
    }
}

namespace UI
{
    // a 1 px frame that is sharp on any screen: its edges on whole points, the line in the middle of a pixel row
    // (a frame on a whole-pixel edge is spread over two pixels at half strength - soft, most of all on a 1x screen)
    inline Rectangle<float> crisp (Rectangle<float> r, float stroke = 1.0f)
    {
        return Rectangle<float>::leftTopRightBottom (std::round (r.getX()), std::round (r.getY()), std::round (r.getRight()), std::round (r.getBottom()))
                   .reduced (stroke * 0.5f);
    }
    inline Rectangle<float> crisp (Rectangle<int> r, float stroke = 1.0f) { return crisp (r.toFloat(), stroke); }

    // a cheap fingerprint of a small value tree (its properties and children), for "did it change?" checks in
    // timers: no XML text is built
    inline int64 treeHash (const ValueTree& v)
    {
        if (! v.isValid()) return 0;
        int64 h = (int64) v.getType().toString().hashCode64();
        for (int i = 0; i < v.getNumProperties(); ++i)
        {
            auto id = v.getPropertyName (i);
            h = h * 31 + id.toString().hashCode64();
            h = h * 31 + v[id].toString().hashCode64();
        }
        for (auto c : v) h = h * 131 + treeHash (c);
        return h;
    }
}

namespace UI
{
    // Liquid Glass (the Logic Pro 13 / macOS look): a translucent pane - its tint, a soft light at the top, a light
    // rim that fades downwards and a small shadow under it. Cheap (no blur), so it can be used on every button.
    inline void glass (Graphics& g, Rectangle<float> r, float radius, Colour tint, float strength = 1.0f, bool pressed = false)
    {
        g.setColour (Colours::black.withAlpha (0.30f * strength));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
        ColourGradient body (tint.brighter (pressed ? 0.0f : 0.12f), r.getX(), r.getY(), tint.darker (0.22f), r.getX(), r.getBottom(), false);
        g.setGradientFill (body);
        g.fillRoundedRectangle (r, radius);
        auto top = r.reduced (1.0f).withHeight (r.getHeight() * 0.52f);
        ColourGradient spec (Colours::white.withAlpha ((pressed ? 0.05f : 0.17f) * strength), 0.0f, top.getY(),
                             Colours::white.withAlpha (0.0f), 0.0f, top.getBottom(), false);
        g.setGradientFill (spec);
        g.fillRoundedRectangle (top, jmax (1.0f, radius - 1.0f));
        ColourGradient rim (Colours::white.withAlpha (0.32f * strength), 0.0f, r.getY(), Colours::white.withAlpha (0.04f * strength), 0.0f, r.getBottom(), false);
        g.setGradientFill (rim);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    // a track colour a control carries (Slider / Component property "trackColour"), else `fallback`
    inline Colour trackColourOf (const Component& c, Colour fallback)
    {
        auto v = c.getProperties()["trackColour"];
        return v.isVoid() ? fallback : Colour ((uint32) (int64) v);
    }

    // Liquid Glass fader cap (Logic Pro 13): clear — what is under it shows through — a light lens across the top,
    // light rims, a white line across its middle and the track colour at its foot
    inline void glassCap (Graphics& g, Rectangle<float> cap, Colour track, bool pressed)
    {
        const float rad = jmin (cap.getWidth(), cap.getHeight()) * 0.26f;
        g.setColour (Colours::black.withAlpha (0.32f));
        g.fillRoundedRectangle (cap.translated (0.0f, 2.0f).expanded (0.5f), rad);
        ColourGradient body (Colours::white.withAlpha (pressed ? 0.20f : 0.30f), 0.0f, cap.getY(), Colours::white.withAlpha (0.16f), 0.0f, cap.getBottom(), false);
        body.addColour (0.38, Colours::white.withAlpha (0.10f));
        body.addColour (0.62, Colours::white.withAlpha (0.06f));
        g.setGradientFill (body); g.fillRoundedRectangle (cap, rad);
        auto lens = cap.reduced (cap.getWidth() * 0.09f, 0.0f).withTrimmedTop (1.5f).withHeight (cap.getHeight() * 0.38f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (pressed ? 0.30f : 0.50f), 0.0f, lens.getY(), Colours::white.withAlpha (0.0f), 0.0f, lens.getBottom(), false));
        g.fillRoundedRectangle (lens, rad * 0.8f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.75f), 0.0f, cap.getY(), Colours::white.withAlpha (0.22f), 0.0f, cap.getBottom(), false));
        g.drawRoundedRectangle (cap.reduced (0.5f), rad, 1.0f);
        g.setColour (Colours::black.withAlpha (0.45f)); g.drawRoundedRectangle (cap.expanded (0.5f), rad + 0.5f, 0.6f);
        // the unity line (white, a faint halo) and the track colour at the foot
        auto cy = cap.getCentreY();
        g.setColour (Colours::white.withAlpha (0.95f)); g.fillRoundedRectangle (cap.getX() + 4.0f, cy - 0.9f, cap.getWidth() - 8.0f, 1.8f, 0.9f);
        g.setColour (track.withAlpha (0.95f));
        g.fillRoundedRectangle (cap.getCentreX() - cap.getWidth() * 0.22f, cap.getBottom() - 4.5f, cap.getWidth() * 0.44f, 1.6f, 0.8f);
    }

    // a clear glass bead (knobs, slider thumbs)
    inline void glassBead (Graphics& g, Rectangle<float> b, bool pressed)
    {
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillEllipse (b.translated (0.0f, 1.5f));
        ColourGradient body (Colours::white.withAlpha (pressed ? 0.30f : 0.45f), b.getCentreX(), b.getY() + b.getHeight() * 0.18f,
                             Colours::white.withAlpha (0.08f), b.getCentreX(), b.getY() + b.getHeight() * 0.75f, true);
        g.setGradientFill (body); g.fillEllipse (b);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.0f), 0.0f, b.getCentreY(), Colours::white.withAlpha (0.18f), 0.0f, b.getBottom(), false));
        g.fillEllipse (b);
        auto lens = b.reduced (b.getWidth() * 0.18f, 0.0f).withTrimmedTop (b.getHeight() * 0.06f).withHeight (b.getHeight() * 0.40f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.55f), 0.0f, lens.getY(), Colours::white.withAlpha (0.0f), 0.0f, lens.getBottom(), false));
        g.fillEllipse (lens);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.80f), 0.0f, b.getY(), Colours::white.withAlpha (0.25f), 0.0f, b.getBottom(), false));
        g.drawEllipse (b.reduced (0.5f), 1.0f);
        g.setColour (Colours::black.withAlpha (0.5f)); g.drawEllipse (b.expanded (0.5f), 0.6f);
    }

}

//==============================================================================
// Shared look and feel
class MaxLookAndFeel : public LookAndFeel_V4, private ChangeListener
{
public:
    MaxLookAndFeel()
    {
       #if JUCE_MAC
        // the Mac's own system font everywhere (SF Pro, like Logic and every Apple app): JUCE's default sans-serif is
        // mapped to it in juce_Fonts_mac.mm (regular, and semibold for bold), so nothing is set here
       #endif
        ThemeManager::get().addChangeListener (this);
        applyColours();
    }

    ~MaxLookAndFeel() override  { ThemeManager::get().removeChangeListener (this); }

    void applyColours()
    {
        auto& c = P();
        setColour (ResizableWindow::backgroundColourId, c.bg0);
        setColour (DocumentWindow::backgroundColourId, c.bg0);
        setColour (TextButton::buttonColourId, c.bg3);
        setColour (TextButton::buttonOnColourId, c.accent);
        setColour (TextButton::textColourOffId, c.text);
        setColour (TextButton::textColourOnId, ThemeManager::get().isLogicTheme() ? Colours::white : Colour (0xff111111));
        setColour (ComboBox::backgroundColourId, c.bg0);
        setColour (ComboBox::textColourId, c.text);
        setColour (ComboBox::outlineColourId, c.line2);
        setColour (ComboBox::arrowColourId, c.text2);
        setColour (PopupMenu::backgroundColourId, Colours::transparentBlack);          // see-through: drawPopupMenuBackground paints the glass
        setColour (PopupMenu::textColourId, c.text);
        setColour (PopupMenu::highlightedBackgroundColourId, Colours::transparentBlack); // the rounded highlight is drawn per item
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (PopupMenu::headerTextColourId, c.text3);
        setColour (Label::textColourId, c.text);
        setColour (TextEditor::backgroundColourId, c.bg0);
        setColour (TextEditor::textColourId, c.text);
        setColour (TextEditor::outlineColourId, c.line2);
        setColour (TextEditor::focusedOutlineColourId, c.accent);
        setColour (TextEditor::highlightColourId, c.accent.withAlpha (0.4f));
        setColour (CaretComponent::caretColourId, c.accent);
        setColour (Slider::thumbColourId, Colour (0xffd9dae0));
        setColour (Slider::trackColourId, c.bg4);
        setColour (Slider::rotarySliderFillColourId, c.accent);
        setColour (Slider::rotarySliderOutlineColourId, c.bg4);
        setColour (Slider::textBoxTextColourId, c.text2);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (ListBox::backgroundColourId, c.bg1);
        setColour (ListBox::textColourId, c.text);
        setColour (ScrollBar::thumbColourId, c.bg4);
        setColour (TreeView::backgroundColourId, c.bg1);
        setColour (TreeView::linesColourId, c.line2);
        setColour (TreeView::selectedItemBackgroundColourId, c.accent.withAlpha (0.35f));
        setColour (DirectoryContentsDisplayComponent::highlightColourId, c.accent.withAlpha (0.35f));
        setColour (DirectoryContentsDisplayComponent::textColourId, c.text);
        setColour (ToggleButton::textColourId, c.text);
        setColour (ToggleButton::tickColourId, c.accent);
        setColour (ToggleButton::tickDisabledColourId, c.text3);
        setColour (TabbedButtonBar::tabTextColourId, c.text2);
        setColour (TabbedButtonBar::frontTextColourId, c.text);
        setColour (AlertWindow::backgroundColourId, c.bg2);
        setColour (AlertWindow::textColourId, c.text);
        setColour (AlertWindow::outlineColourId, c.line2);
        setColour (TableHeaderComponent::backgroundColourId, c.bg2);
        setColour (TableHeaderComponent::textColourId, c.text2);
        setColour (TableListBox::backgroundColourId, c.bg1);
        setColour (HyperlinkButton::textColourId, c.accent2);
        setColour (ResizableWindow::backgroundColourId, c.bg0);
        setColour (juce::LookAndFeel_V4::ColourScheme::UIColour::windowBackground, c.bg0);

        auto scheme = getCurrentColourScheme();
        scheme.setUIColour (ColourScheme::windowBackground, c.bg0);
        scheme.setUIColour (ColourScheme::widgetBackground, c.bg3);
        scheme.setUIColour (ColourScheme::menuBackground, c.bg2);
        scheme.setUIColour (ColourScheme::outline, c.line2);
        scheme.setUIColour (ColourScheme::defaultText, c.text);
        scheme.setUIColour (ColourScheme::defaultFill, c.accent);
        scheme.setUIColour (ColourScheme::highlightedText, Colours::white);
        scheme.setUIColour (ColourScheme::highlightedFill, c.accent);
        scheme.setUIColour (ColourScheme::menuText, c.text);
        setColourScheme (scheme);
    }

    Typeface::Ptr getTypefaceForFont (const Font& f) override
    {
        return LookAndFeel_V4::getTypefaceForFont (f);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = bg;
        if (b.getToggleState())  c = findColour (TextButton::buttonOnColourId);
        if (down)                c = c.brighter (0.15f);
        else if (over)           c = c.brighter (0.07f);
        if (ThemeManager::get().isLogicTheme() && r.getHeight() >= 16.0f)
        {
            UI::glass (g, r, jmin (8.0f, r.getHeight() * 0.32f), c, 0.9f, down);       // Liquid Glass (Studio Grey)
            return;
        }
        g.setColour (c);
        g.fillRoundedRectangle (r, 5.0f);
    }

    // right-click and menu-bar menus: the same font as the rest of the app, a calm size
    Font getPopupMenuFont() override { return Font (FontOptions (UI::fs (14.0f))); }
    Font getComboBoxFont (ComboBox& b) override { return Font (FontOptions (jmin (14.0f, (float) b.getHeight() * 0.6f))); }

    Font getTextButtonFont (TextButton&, int h) override   { return FontOptions (jmin (13.0f, (float) h * 0.55f)); }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float startA, float endA, Slider& s) override
    {
        auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        auto size = jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (size, size);
        auto c = r.getCentre();
        auto rad = size * 0.5f - 1.5f;

        

        // a dark well, its range ring, the value arc (the track colour when the knob carries one), a clear glass bead
        auto fill = UI::trackColourOf (s, s.findColour (Slider::rotarySliderFillColourId));
        g.setGradientFill (ColourGradient (Colour (0xff3a3a3a), c.x, c.y + rad, Colour (0xff141414), c.x, c.y - rad, false));
        g.fillEllipse (r.reduced (1.0f));
        const float ring = jmax (2.0f, size * 0.09f);
        Path track;  track.addCentredArc (c.x, c.y, rad - ring * 0.5f, rad - ring * 0.5f, 0, startA, endA, true);
        g.setColour (Colours::white.withAlpha (0.08f)); g.strokePath (track, PathStrokeType (ring, PathStrokeType::curved, PathStrokeType::rounded));

        auto bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
        auto mid = startA + (endA - startA) * 0.5f;
        auto a = startA + pos * (endA - startA);
        g.setColour (fill);
        if (bipolar && std::abs (a - mid) < 0.02f)
            g.fillEllipse (c.x - ring * 0.5f, c.y - rad + ring * 0.0f, ring, ring);   // centred: a dot at the top
        else
        {
            Path val; val.addCentredArc (c.x, c.y, rad - ring * 0.5f, rad - ring * 0.5f, 0, bipolar ? mid : startA, a, true);
            g.strokePath (val, PathStrokeType (ring, PathStrokeType::curved, PathStrokeType::rounded));
        }
        auto bead = r.reduced (ring + size * 0.08f);
        if (s.getProperties().contains ("plain"))
        {
            g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (bead.translated (0.0f, 1.0f));
            g.setColour (Colour (s.isMouseButtonDown() ? 0xffbdbdbd : 0xffa3a3a3)); g.fillEllipse (bead);
        }
        else UI::glassBead (g, bead, s.isMouseButtonDown());
        g.setColour (Colours::white);
        auto br = bead.getWidth() * 0.5f;
        g.drawLine (c.x + br * 0.25f * std::sin (a), c.y - br * 0.25f * std::cos (a), c.x + br * 0.8f * std::sin (a), c.y - br * 0.8f * std::cos (a), jmax (1.5f, size * 0.06f));
    }

    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           Slider::SliderStyle style, Slider& s) override
    {
        if (style == Slider::LinearVertical)
        {
            auto cx = (float) x + (float) w * 0.5f;
            g.setColour (P().bg0.darker (0.3f));
            g.fillRoundedRectangle (cx - 2.0f, (float) y, 4.0f, (float) h, 2.0f);
            // Liquid Glass cap, sized to the strip
            auto capW = jlimit (16.0f, 26.0f, (float) w - 4.0f);
            auto capH = std::round (capW * 1.45f);
            Rectangle<float> cap (cx - capW * 0.5f, pos - capH * 0.5f, capW, capH);
            UI::glassCap (g, cap, UI::trackColourOf (s, P().accent), s.isMouseButtonDown());
            return;
        }

        if (style == Slider::LinearHorizontal || style == Slider::LinearBar)
        {
            auto cy = (float) y + (float) h * 0.5f;
            if (s.getProperties().contains ("level"))
            {
                // Logic's track volume: a dark capsule; the live level runs inside it as two thin lines
                // (green, yellow near the top, red at the end); the fader position is the glass thumb
                auto cap = Rectangle<float> ((float) x - 8.0f, cy - 9.0f, (float) w + 16.0f, 18.0f);
                g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (cap, 9.0f);
                g.setColour (Colours::white.withAlpha (0.06f)); g.drawLine (cap.getX() + 6, cap.getBottom() - 0.5f, cap.getRight() - 6, cap.getBottom() - 0.5f, 1.0f);
                auto lv = jlimit (0.0f, 1.0f, (float) s.getProperties()["level"]);
                if (lv > 0.0f)
                {
                    auto lw = (float) w * lv;
                    ColourGradient lg (Colour (0xff3ccf5d), (float) x, 0.0f, Colour (0xffef5a4a), (float) x + (float) w, 0.0f, false);
                    lg.addColour (0.70, Colour (0xff3ccf5d)); lg.addColour (0.86, Colour (0xffe8d34a));
                    g.setGradientFill (lg);
                    g.fillRoundedRectangle ((float) x, cy - 2.5f, lw, 1.6f, 0.8f);
                    g.fillRoundedRectangle ((float) x, cy + 0.9f, lw * 0.96f, 1.6f, 0.8f);
                }
                else
                {
                    g.setColour (Colours::white.withAlpha (0.07f));
                    g.fillRoundedRectangle ((float) x, cy - 0.75f, (float) w, 1.5f, 0.75f);
                }
            }
            else
            {
                g.setColour (P().bg0.darker (0.2f));
                g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
                g.setColour (Colour (0xff4f9f60));             // the level in green, as Logic's track volume slider
                g.fillRoundedRectangle ((float) x, cy - 2.0f, pos - (float) x, 4.0f, 2.0f);
            }
            auto d = s.getProperties().contains ("level") ? jlimit (12.0f, 19.0f, (float) h) : jlimit (10.0f, 16.0f, (float) h - 2.0f);
            Rectangle<float> th (pos - d * 0.5f, cy - d * 0.5f, d, d);
            if (s.getProperties().contains ("plain"))
            {
                // Logic's track header thumb: a plain light-grey ball, a soft shadow
                g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (th.translated (0.0f, 1.0f));
                g.setColour (Colour (s.isMouseButtonDown() ? 0xffd0d0d0 : 0xffb9b9b9)); g.fillEllipse (th);
            }
            else
            {
                UI::glassBead (g, th, s.isMouseButtonDown());
                g.setColour (Colours::white.withAlpha (0.95f));
                g.fillRoundedRectangle (pos - 0.75f, cy - d * 0.28f, 1.5f, d * 0.56f, 0.75f);
            }
            return;
        }

        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
    }

    void drawAlertBox (Graphics& g, AlertWindow& alert, const Rectangle<int>& textArea, TextLayout& layout) override
    {
        auto b = alert.getLocalBounds().toFloat();
        g.setColour (P().bg2); g.fillRoundedRectangle (b, 10.0f);
        g.setColour (P().line2); g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);
        layout.draw (g, textArea.withX (24).withRight (alert.getWidth() - 24).toFloat());
    }

    int getAlertWindowButtonHeight() override { return 30; }

    void drawCallOutBoxBackground (CallOutBox&, Graphics& g, const Path& path, Image&) override
    {
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillPath (path, AffineTransform::translation (0, 4));
        g.setColour (P().bg2);
        g.fillPath (path);
        g.setColour (P().line2);
        g.strokePath (path, PathStrokeType (1.0f));
    }
    int getCallOutBoxBorderSize (const CallOutBox&) override { return 14; }
    float getCallOutBoxCornerSize (const CallOutBox&) override { return 12.0f; }
    Font getAlertWindowTitleFont() override   { return FontOptions (UI::fs (15.0f), Font::bold); }
    Font getAlertWindowMessageFont() override { return FontOptions (UI::fs (13.0f)); }

    // right-click / popup menus as macOS draws them (Logic): a rounded, see-through glass pane, items with a
    // rounded highlight
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h);
        const bool grey = ThemeManager::get().isLogicTheme();
        g.setColour ((grey ? Colour (0xff3a3a3a) : Colour (0xff262626)).withAlpha (0.90f));
        g.fillRoundedRectangle (r, 9.0f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.07f), 0, 0, Colours::white.withAlpha (0.0f), 0, (float) jmin (h, 120), false));
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (Colours::white.withAlpha (0.16f)); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f);
    }
    int getPopupMenuBorderSize() override { return 6; }

    // the menu bar inside the window (Windows / Linux; the Mac uses its own menu bar): the open / hovered title
    // sits on a rounded pill, as on macOS
    void drawMenuBarItem (Graphics& g, int w, int h, int, const String& text, bool isMouseOverItem, bool isMenuOpen,
                          bool, MenuBarComponent&) override
    {
        if (isMenuOpen || isMouseOverItem)
        {
            g.setColour (Colours::white.withAlpha (isMenuOpen ? 0.18f : 0.10f));
            g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (2.0f, 3.0f), (float) h * 0.5f - 3.0f);
        }
        g.setColour (P().text);
        g.setFont (FontOptions (UI::fs (13.0f)));
        g.drawFittedText (text, 0, 0, w, h, Justification::centred, 1);
    }

    void drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const String& text, const String& shortcutKeyText,
                            const Drawable* icon, const Colour* textColour) override
    {
        if (isHighlighted && isActive && ! isSeparator)
        {
            g.setColour (Colour (0xff2f6fd8));
            g.fillRoundedRectangle (area.toFloat().reduced (5.0f, 0.5f), 5.0f);
        }
        LookAndFeel_V4::drawPopupMenuItem (g, area, isSeparator, isActive, isHighlighted, isTicked, hasSubMenu, text, shortcutKeyText, icon, textColour);
    }

    void drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override
    {
        Rectangle<int> thumb = vertical ? Rectangle<int> (x + 2, thumbStart, w - 4, thumbSize)
                                        : Rectangle<int> (thumbStart, y + 2, thumbSize, h - 4);
        g.setColour (P().bg4.withAlpha (over || down ? 0.95f : 0.6f));
        g.fillRoundedRectangle (thumb.toFloat(), 3.0f);
    }

    void drawDocumentWindowTitleBar (DocumentWindow& w, Graphics& g, int width, int height,
                                     int, int, const Image*, bool) override
    {
        g.fillAll (P().topBar);
        g.setColour (P().topText);
        g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (w.getName(), 0, 0, width, height, Justification::centred);
    }

    // Segmented-control style tabs (Logic preference window feel)
    int getTabButtonBestWidth (TabBarButton& b, int depth) override
    {
        return GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (13.0f)), b.getButtonText()) + depth;
    }

    void drawTabButton (TabBarButton& b, Graphics& g, bool over, bool) override
    {
        auto r = b.getActiveArea().toFloat().reduced (2.0f, 5.0f);
        auto front = b.isFrontTab();
        if (front)       { g.setColour (P().accent); g.fillRoundedRectangle (r, 6.0f); }
        else if (over)   { g.setColour (P().bg3);    g.fillRoundedRectangle (r, 6.0f); }
        g.setColour (front ? Colours::white : P().text2);
        g.setFont (FontOptions (UI::fs (13.0f), front ? Font::bold : Font::plain));
        g.drawText (b.getButtonText(), r, Justification::centred);
    }

    void drawTabbedButtonBarBackground (TabbedButtonBar&, Graphics& g) override { g.fillAll (P().bg1); }
    void drawTabAreaBehindFrontButton (TabbedButtonBar& bar, Graphics& g, int w, int h) override
    {
        g.setColour (P().line);
        if (bar.getOrientation() == TabbedButtonBar::TabsAtTop) g.fillRect (0, h - 1, w, 1);
    }

    void drawFileBrowserRow (Graphics& g, int width, int height, const File&, const String& filename,
                             Image* icon, const String& fileSizeDescription, const String&,
                             bool isDirectory, bool isItemSelected, int, DirectoryContentsDisplayComponent&) override
    {
        if (isItemSelected) { g.setColour (P().accent.withAlpha (0.35f)); g.fillRoundedRectangle (0, 0, (float) width, (float) height, 4.0f); }
        auto r = Rectangle<int> (4, 0, width - 8, height);
        auto ic = r.removeFromLeft (height).reduced (4).toFloat();
        if (isDirectory)
        {
            g.setColour (P().accent2.withAlpha (0.85f));
            g.fillRoundedRectangle (ic.withTrimmedTop (ic.getHeight() * 0.25f), 2.0f);
            g.fillRoundedRectangle (ic.withHeight (ic.getHeight() * 0.4f).withWidth (ic.getWidth() * 0.5f), 1.5f);
        }
        else if (icon != nullptr && icon->isValid())
            g.drawImageWithin (*icon, (int) ic.getX(), (int) ic.getY(), (int) ic.getWidth(), (int) ic.getHeight(), RectanglePlacement::centred);
        else
        {
            // tiny waveform glyph for audio files
            g.setColour (P().text3);
            for (int i = 0; i < 5; ++i)
            {
                float hh = ic.getHeight() * (0.3f + 0.7f * std::abs (std::sin ((float) i * 1.7f)));
                g.fillRect (ic.getX() + (float) i * ic.getWidth() / 5.0f, ic.getCentreY() - hh * 0.5f, ic.getWidth() / 8.0f, hh);
            }
        }
        r.removeFromLeft (4);
        g.setColour (P().text);
        g.setFont (FontOptions (UI::fs (12.5f)));
        auto sizeW = isDirectory ? 0 : 70;
        g.drawText (filename, r.withTrimmedRight (sizeW), Justification::centredLeft, true);
        if (! isDirectory)
        {
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (fileSizeDescription, r.removeFromRight (sizeW), Justification::centredRight);
        }
    }

    void fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& e) override
    {
        g.setColour (e.findColour (TextEditor::backgroundColourId));
        g.fillRoundedRectangle (0, 0, (float) w, (float) h, 6.0f);
    }

    void drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& e) override
    {
        if (! e.isEnabled()) return;
        auto focused = e.hasKeyboardFocus (true) && ! e.isReadOnly();
        g.setColour (focused ? P().accent : P().line2);
        g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 6.0f, focused ? 1.5f : 1.0f);
    }

private:
    void changeListenerCallback (ChangeBroadcaster*) override { applyColours(); }
};

//==============================================================================
//==============================================================================
// Reaper-style redraw: a view repaints only when what it shows has changed (plus once in a while, for
// edits it can't see). Idle = nothing drawn, so the app costs almost no CPU when you aren't playing.
struct RedrawGate
{
    uint64 key = 0x9e3779b97f4a7c15ull;
    RedrawGate& add (double v) { int64 bits; std::memcpy (&bits, &v, sizeof (bits)); mix ((uint64) bits); return *this; }
    RedrawGate& add (int64 v)  { mix ((uint64) v); return *this; }
    RedrawGate& add (int v)    { mix ((uint64) (int64) v); return *this; }
    RedrawGate& add (bool v)   { mix (v ? 0x51ull : 0x17ull); return *this; }
    RedrawGate& add (const String& v) { mix ((uint64) v.hashCode64()); return *this; }

    uint64 peekKey() const { return key; }

    // true when the key differs from the last call's (or maxAgeMs went by): then draw
    bool changed (double maxAgeMs = 1000.0)
    {
        auto now = Time::getMillisecondCounterHiRes();
        bool c = key != lastKey || now - lastDraw > maxAgeMs;
        if (c) { lastKey = key; lastDraw = now; }
        key = 0x9e3779b97f4a7c15ull;
        return c;
    }

private:
    uint64 lastKey = 0;
    double lastDraw = 0;
    void mix (uint64 v) { key = (key ^ v) * 1099511628211ull; key ^= key >> 29; }
};

namespace UI
{
    inline void roundedFill (Graphics& g, Rectangle<float> r, Colour c, float rad = 5.0f)
    {
        g.setColour (c); g.fillRoundedRectangle (r, rad);
    }

    inline String dbToString (float db)
    {
        if (db <= -60.0f) return "-inf";
        return String (db, 1);
    }

    // Typed values everywhere (fader, send, pan...): "+3" / "-3" = change by, "=-6" or "6" = set to, "-inf" = off.
    // Returns the new value, or nothing when the text was not a number.
    inline std::optional<double> parseValueEdit (String t, double current, double lo, double hi)
    {
        t = t.trim().replace (",", ".").removeCharacters (" dBdbLR%");
        if (t.isEmpty()) return {};
        if (t.containsIgnoreCase ("inf")) return lo;
        bool absolute = t.startsWithChar ('=');
        if (absolute) t = t.substring (1);
        bool relative = ! absolute && (t.startsWithChar ('+') || t.startsWithChar ('-'));
        if (! t.containsAnyOf ("0123456789")) return {};
        auto v = t.getDoubleValue();
        return jlimit (lo, hi, relative ? current + v : v);
    }

    // a small box at `screenArea` to type a value in; Enter applies, Esc / clicking away cancels
    inline void askValue (Rectangle<int> screenArea, const String& title, const String& current, const String& hint,
                          std::function<void (const String&)> apply)
    {
        struct Box : public Component
        {
            Box (const String& t, const String& cur, const String& h, std::function<void (const String&)> fn) : title (t), hint (h), onApply (std::move (fn))
            {
                addAndMakeVisible (ed);
                ed.setText (cur, false);
                ed.setJustification (Justification::centred);
                ed.setFont (FontOptions (UI::fs (15.0f), Font::bold));
                ed.onReturnKey = [this] { auto txt = ed.getText(); auto fn = onApply; if (auto* cb = findParentComponentOfClass<CallOutBox>()) cb->dismiss(); if (fn) fn (txt); };
                ed.onEscapeKey = [this] { if (auto* cb = findParentComponentOfClass<CallOutBox>()) cb->dismiss(); };
                setSize (200, 78);
            }
            void paint (Graphics& g) override
            {
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText (title, getLocalBounds().removeFromTop (18).reduced (6, 0), Justification::centredLeft);
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (9.5f)));
                g.drawText (hint, getLocalBounds().removeFromBottom (18).reduced (6, 0), Justification::centredLeft, true);
            }
            void resized() override { ed.setBounds (getLocalBounds().reduced (6, 20)); }
            void visibilityChanged() override { if (isVisible()) MessageManager::callAsync ([sp = SafePointer<Box> (this)] { if (sp) { sp->ed.grabKeyboardFocus(); sp->ed.selectAll(); } }); }
            String title, hint;
            TextEditor ed;
            std::function<void (const String&)> onApply;
        };
        CallOutBox::launchAsynchronously (std::make_unique<Box> (title, current, hint, std::move (apply)), screenArea, nullptr);
    }

    inline Font font (float size, bool bold = false)
    {
        return FontOptions (UI::fs (size), bold ? Font::bold : Font::plain);
    }

    // Small flat button that paints with theme colours
    // a 0..1 value that glides towards its target (smooth hover / open), stops its timer when settled
    struct Glide : private Timer
    {
        explicit Glide (Component& c, float speed = 0.6f) : owner (c), k (speed) {}
        float value = 0.0f, target = 0.0f;
        void set (bool on)
        {
            target = on ? 1.0f : 0.0f;
            if (! P().animate) { value = target; owner.repaint(); return; }
            if (! isTimerRunning()) startTimerHz (60);
        }
    private:
        Component& owner;
        float k;
        void timerCallback() override
        {
            value += (target - value) * k;
            if (std::abs (target - value) < 0.01f) { value = target; stopTimer(); }
            owner.repaint();
        }
    };

    class FlatButton : public TextButton
    {
    public:
        using TextButton::TextButton;
        Colour onColour;
        bool useAccentWhenOn = true;
        bool quiet = false;      // off: no box of its own (it sits in a group the parent paints)

        void buttonStateChanged() override { hover.set (isOver()); TextButton::buttonStateChanged(); }

        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            auto on = getToggleState();
            Colour bg = on ? (onColour.isTransparent() ? P().accent : onColour) : P().bg3;
            if (quiet && ! on)
            {
                if (over || down) { g.setColour (Colours::white.withAlpha (down ? 0.16f : 0.09f)); g.fillRoundedRectangle (r.reduced (1.0f), 4.0f); }
            }
            else
            {
                bg = bg.interpolatedWith (bg.brighter (0.10f), hover.value);
                if (down) bg = bg.brighter (0.15f);
                g.setColour (bg);
                g.fillRoundedRectangle (r, 4.0f);
            }
            g.setColour (on ? (bg.getPerceivedBrightness() > 0.6f ? Colour (0xff111111) : Colours::white) : (quiet ? P().text.withAlpha (0.85f) : P().text));
            auto size = jmin (12.0f, (float) getHeight() * 0.6f);
            auto avail = (float) getWidth() - 2.0f;
            while (size > 6.5f && GlyphArrangement::getStringWidth (font (size, true), getButtonText()) > avail) size -= 0.5f;
            g.setFont (font (size, true));
            g.drawText (getButtonText(), getLocalBounds(), Justification::centred);
        }
    private:
        Glide hover { *this };
    };
}

//==============================================================================
// Thin drag handle between panels (track strip, master, bottom panels)
class Splitter : public Component
{
public:
    explicit Splitter (bool verticalLine) : vertical (verticalLine)
    {
        setMouseCursor (vertical ? MouseCursor::LeftRightResizeCursor : MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
    }
    std::function<void (int delta)> onDrag;      // delta from the drag start, in pixels
    std::function<void()> onDragStart, onDragEnd;

    void paint (Graphics& g) override
    {
        auto over = isMouseOverOrDragging();
        g.setColour (over ? P().accent.withAlpha (0.8f) : P().line.withAlpha (0.6f));
        if (vertical) g.fillRect (getWidth() / 2 - (over ? 1 : 0), 0, over ? 2 : 1, getHeight());
        else          g.fillRect (0, getHeight() / 2 - (over ? 1 : 0), getWidth(), over ? 2 : 1);
    }
    void mouseDown (const MouseEvent&) override { if (onDragStart) onDragStart(); }
    void mouseDrag (const MouseEvent& e) override { if (onDrag) onDrag (vertical ? e.getDistanceFromDragStartX() : e.getDistanceFromDragStartY()); }
    void mouseUp (const MouseEvent&) override { if (onDragEnd) onDragEnd(); }

private:
    bool vertical;
};

//==============================================================================
namespace IDs
{
    #define MS_ID(n) const Identifier n (#n);
    MS_ID (MAXSTUDIO)
    MS_ID (PATTERNS)
    MS_ID (PATTERN)
    MS_ID (CHANNEL)
    MS_ID (patternId)
    MS_ID (name)
    MS_ID (steps)
    MS_ID (lengthSteps)
    MS_ID (trackId)
    MS_ID (sample)
    MS_ID (colour)
    MS_ID (swing)
    MS_ID (selectedPattern)
    MS_ID (maxRole)
    MS_ID (trackIcon)
    #undef MS_ID
}

//==============================================================================
// App-wide settings (theme, quick fx, backups…)
struct Settings
{
    static PropertiesFile& get()
    {
        static std::unique_ptr<PropertiesFile> pf = []
        {
            PropertiesFile::Options o;
            o.applicationName = "Max Studio";
            o.filenameSuffix = ".settings";
            // a test run (self-test, screenshots) never touches the user's real settings: it gets its own folder
            o.folderName = isTestRun() ? "Max Studio Test" : "Max Studio";
            o.osxLibrarySubFolder = "Application Support";
            return std::make_unique<PropertiesFile> (o);
        }();
        return *pf;
    }

    static bool isTestRun() { static const bool t = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isNotEmpty(); return t; }

    static File appDataDir()
    {
        auto d = File::getSpecialLocation (File::userApplicationDataDirectory)
                    #if JUCE_MAC
                     .getChildFile ("Application Support")
                    #endif
                     .getChildFile (isTestRun() ? "Max Studio Test" : "Max Studio");
        d.createDirectory();
        return d;
    }

    static File userDir()
    {
        auto d = File::getSpecialLocation (File::userMusicDirectory).getChildFile (isTestRun() ? "Max Studio Test" : "Max Studio");
        d.createDirectory();
        return d;
    }

    static File projectsDir()
    {
        // Settings > General > Projects folder (empty: Music / Max Studio / Projects)
        auto custom = get().getValue ("projects.folder");
        auto d = custom.isNotEmpty() && File::isAbsolutePath (custom) ? File (custom) : userDir().getChildFile ("Projects");
        d.createDirectory();
        return d;
    }
    static File templatesDir()      { auto d = userDir().getChildFile ("Templates");         d.createDirectory(); return d; }
    static File unsavedBackupDir()  { auto d = userDir().getChildFile ("Unsaved Backups");   d.createDirectory(); return d; }
    static File samplesDir()        { auto d = userDir().getChildFile ("Samples");           d.createDirectory(); return d; }

    static StringArray quickFx()
    {
        StringArray a;
        a.addTokens (get().getValue ("quickFx", ""), "\n", {});
        a.removeEmptyStrings();
        return a;
    }
    static void setQuickFx (const StringArray& a)  { get().setValue ("quickFx", a.joinIntoString ("\n")); get().saveIfNeeded(); }
    // pinned instruments of Quick Instrument (the second tab of Quick FX)
    static StringArray quickInst()
    {
        StringArray a;
        a.addTokens (get().getValue ("quickInst", ""), "\n", {});
        a.removeEmptyStrings();
        return a;
    }
    static void setQuickInst (const StringArray& a) { get().setValue ("quickInst", a.joinIntoString ("\n")); get().saveIfNeeded(); }

    static StringArray recentFx()
    {
        StringArray a;
        a.addTokens (get().getValue ("recentFx", ""), "\n", {});
        a.removeEmptyStrings();
        return a;
    }
    static void pushRecentFx (const String& id)
    {
        auto a = recentFx();
        a.removeString (id);
        a.insert (0, id);
        while (a.size() > 8) a.remove (a.size() - 1);
        get().setValue ("recentFx", a.joinIntoString ("\n"));
        get().saveIfNeeded();
    }
};

// Settings > Playback helpers used by the transport, the ruler and the playhead
namespace Playback
{
    // Play starts from... (each one on its own; the first that applies wins: marquee, cycle, selected region, last locate)
    enum PlayFrom { fromMarquee = 1, fromCycle = 2, fromSelectedRegion = 4, fromLastLocate = 8 };
    inline const char* playFromKey (int f)
    {
        return f == fromMarquee ? "playFrom.marquee" : f == fromCycle ? "playFrom.cycle" : f == fromSelectedRegion ? "playFrom.region" : "playFrom.lastLocate";
    }
    inline int playFromFlags()
    {
        auto& s = Settings::get();
        if (s.containsKey ("playFrom2"))          // the old single number: split into the four switches once
        {
            auto old = s.getIntValue ("playFrom2", fromLastLocate);
            for (int f : { fromMarquee, fromCycle, fromSelectedRegion, fromLastLocate }) s.setValue (playFromKey (f), (old & f) != 0);
            s.removeValue ("playFrom2");
        }
        int flags = 0;
        for (int f : { fromMarquee, fromCycle, fromSelectedRegion, fromLastLocate })
            if (s.getBoolValue (playFromKey (f), f == fromLastLocate)) flags |= f;
        return flags;
    }
    inline void togglePlayFromFlag (int f) { Settings::get().setValue (playFromKey (f), (playFromFlags() & f) == 0); }

    // dragging the playhead / clicking the ruler while stopped plays the audio under it
    inline void scrub (te::TransportControl& t, bool on)
    {
        if (on && (t.isPlaying() || ! Settings::get().getBoolValue ("playback.scrub", false))) return;
        if (on != t.isUserDragging()) t.setUserDragging (on);
    }
}

//==============================================================================
namespace TrackPalette
{
    // the swatches in use: the chosen preset, with the swatches the user changed ("palette.custom": 16 hex, "-" = preset's)
    inline Array<Colour> swatches()
    {
        auto a = preset (Settings::get().getIntValue ("colour.preset", 4));
        StringArray custom;
        custom.addTokens (Settings::get().getValue ("palette.custom"), " ", {});
        for (int i = 0; i < jmin (16, custom.size()); ++i)
            if (custom[i] != "-" && custom[i].length() >= 6) a.set (i, Colour::fromString (custom[i]).withAlpha (1.0f));
        return a;
    }
    inline void setSwatch (int i, std::optional<Colour> c)
    {
        StringArray custom;
        custom.addTokens (Settings::get().getValue ("palette.custom"), " ", {});
        while (custom.size() < 16) custom.add ("-");
        custom.set (i, c ? c->toDisplayString (false) : String ("-"));
        bool any = false; for (auto& x : custom) if (x != "-") any = true;
        Settings::get().setValue ("palette.custom", any ? custom.joinIntoString (" ") : String());
    }
    inline Colour named (const String& n) { return swatches()[jmax (0, names().indexOf (n))]; }

    // the category of a sound (the AI classifier's kinds, track icons, or words in a track's name)
    inline String categoryOf (const String& kindOrName, const String& icon = {})
    {
        auto s = (kindOrName + " " + icon).toLowerCase();
        auto has = [&s] (std::initializer_list<const char*> w) { for (auto x : w) if (s.contains (x)) return true; return false; };
        if (has ({ "backing", "bvox", "bgv", "harmony", "choir", "adlib", "ad-lib" })) return "backing";
        if (has ({ "vocal", "vox", "voice", "lead v", "rap", "sing", "acapella" })) return "vocals";
        if (has ({ "808", "bass", "sub" })) return "bass";
        if (has ({ "hat", "perc", "shaker", "tamb", "conga", "bongo", "ride", "crash", "cymbal" })) return "perc";
        if (has ({ "kick", "snare", "clap", "drum", "tom", "beat" })) return "drums";
        if (has ({ "keys", "piano", "rhodes", "organ", "wurli", "epiano", "clav" })) return "keys";
        if (has ({ "pad", "atmos", "ambient", "drone" })) return "pad";
        if (has ({ "synth", "lead", "arp", "pluck", "seq" })) return "synth";
        if (has ({ "guitar", "gtr", "acoustic", "strum" })) return "guitar";
        if (has ({ "string", "violin", "cello", "viola", "orch" })) return "strings";
        if (has ({ "brass", "horn", "trumpet", "sax", "trombone" })) return "brass";
        if (has ({ "fx", "riser", "sweep", "impact", "noise", "whoosh" })) return "fx";
        return {};
    }
    inline Colour forCategory (const String& cat)
    {
        static const std::map<String, String> m { { "drums", "Crimson" }, { "perc", "Amber" }, { "bass", "Violet" }, { "vocals", "Pink" },
                                                  { "backing", "Magenta" }, { "keys", "Blue" }, { "synth", "Cyan" }, { "pad", "Teal" },
                                                  { "guitar", "Green" }, { "strings", "Lime" }, { "brass", "Orange" }, { "fx", "Slate" } };
        auto it = m.find (cat);
        return named (it != m.end() ? it->second : String ("Steel"));
    }

    // the colour of a new track, by Settings > Appearance > "New track colour":
    // 0 by type (unknown = Steel), 1 cycle the palette in a calm fixed order, 2 one colour, 3 none (Graphite)
    inline Colour forNewTrack (const String& kindOrName, int existingTracks, const String& icon = {})
    {
        switch (Settings::get().getIntValue ("colour.newTrack", 0))
        {
            case 1:
            {
                static const char* calm[] = { "Blue", "Teal", "Green", "Amber", "Orange", "Crimson", "Pink", "Violet", "Indigo", "Cyan", "Lime", "Magenta" };
                return named (calm[(size_t) jmax (0, existingTracks) % 12]);
            }
            case 2: return swatches()[jlimit (0, 15, Settings::get().getIntValue ("colour.single", 7))];
            case 3: return named ("Graphite");
            default:
            {
                auto cat = categoryOf (kindOrName, icon);
                if (cat.isNotEmpty()) return forCategory (cat);
                // not recognised: a random deep colour - the bottom row of the track colour panel (16 hues, rich and dark)
                static int last = -1;                    // (two unknown tracks in a row never get the same one)
                int i;
                do i = Random::getSystemRandom().nextInt (16); while (i == last);
                last = i;
                return Colour::fromHSV ((float) i / 16.0f, 0.80f, 0.60f, 1.0f);
            }
        }
    }
    // a folder / group track: a darker version of its colour
    inline Colour forFolder (Colour c) { return c.withMultipliedBrightness (0.72f); }
}

// meter behaviour (Settings > Mixing > Meters), read by every meter on its timer
struct MeterPrefs
{
    static inline std::atomic<int> holdIndex { 2 };     // off / 1 s / 1.5 s / 3 s / until clicked
    static inline std::atomic<int> fallIndex { 1 };     // slow / normal / fast
};

// the palette (old callers index it; new tracks use TrackPalette::forNewTrack)
inline Array<Colour> trackColours() { return TrackPalette::swatches(); }

