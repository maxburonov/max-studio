#pragma once

#if defined (__APPLE__)
 #include <objc/message.h>       // (before JUCE: plain C runtime calls, used by the Intel plugin bridge)
 #include <objc/runtime.h>
#endif
#include <JuceHeader.h>
#include "MaxStudioData.h"
#include "MacKeys.h"

namespace te = tracktion;
using namespace juce;
using namespace std::literals;
#include "Handling.h"

// (TODO 370) glass pop-ups: `on` mirrors the setting "ui.glass" (Mac only; set at start and when the setting changes), so the
// look and feel can ask without reading settings. attachPane puts the system's blur under a see-through pop-up window.
namespace Glass
{
    inline std::atomic<bool> on { false };
    inline bool enabled() { return on.load(); }
    // a content component's background: nothing inside a glass window (the window paints the tint), the solid colour elsewhere
    inline bool inGlassWindow (juce::Component& c)
    {
        auto* t = c.getTopLevelComponent();
        return t != nullptr && (bool) t->getProperties() ["maxGlass"];
    }
    inline void fillBackground (juce::Graphics& g, juce::Component& c, juce::Colour solid) { if (! inGlassWindow (c)) g.fillAll (solid); }
    inline void set (bool v)               // the setting changed (stays off where there is no blur: not a Mac)
    {
       #if JUCE_MAC
        on = v;
       #else
        juce::ignoreUnused (v);
       #endif
    }
    inline void attachPane (juce::Component& w, float inset, float radius)
    {
        if (! enabled()) return;
        if (auto* p = w.getPeer())
        {
            const auto id = (juce::int64) (std::intptr_t) p;
            if ((juce::int64) w.getProperties().getWithDefault ("glassPeer", 0) == id) return;     // this window already has it
            w.getProperties().set ("glassPeer", id);
            const float k = (float) juce::Desktop::getInstance().getGlobalScaleFactor();
            maxSetGlassPane (p->getNativeHandle(), inset * k, radius * k);
        }
    }
}

// Text size on screen: on a 1x display (no Retina) text under 11 px runs together and looks cheap, so it is made a
// little bigger there (7.5 -> 9.6, 9 -> 10.2, 10 -> 10.6); on a Retina display every size stays as designed.
namespace UI
{
    // (291) visible all the way up to a window, without asking the window system whether it is minimised (what
    // Component::isShowing adds): cheap enough for timers that run 30 times a second on every track
    inline bool inView (const juce::Component& c)
    {
        for (auto* p = &c; p != nullptr; p = p->getParentComponent())
        {
            if (! p->isVisible()) return false;
            if (p->getParentComponent() == nullptr) return p->isOnDesktop();
        }
        return false;
    }

    // (user, 2026-11-08 22:03: "saturate the master panel's colours - the same colours, only saturated") a colour made
    // more saturated: the same hue and brightness; greys stay grey
    inline juce::Colour vivid (juce::Colour c)
    {
        const float sat = c.getSaturation();
        if (sat < 0.08f) return c;
        return c.withSaturation (juce::jmin (1.0f, sat * 1.3f + 0.15f));
    }

    // every text a little bigger than designed (setting "ui.textScale", read at start; 1.07 = the default)
    inline float textScale = 1.07f;
    inline float fs (float size)
    {
        static const bool lowDensity = []
        {
            if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) return d->scale < 1.5;
            return false;
        }();
        size *= textScale;
        // (2026-12-22, measured beside another app) a JUCE size is the whole height of the font, about 1.19 x its point size: our
        // small texts stood at 8 - 10 pt, thin and widely spaced; the smallest ones come up to about 10 pt, the big ones stay
        return lowDensity && size < 12.6f ? 12.6f - (12.6f - size) * 0.45f : size;
    }

    // (2026-12-26, design-32) a shortcut as the menus write it
    inline String keyText (const KeyPress& k)
    {
       #if JUCE_MAC
        return k.getTextDescriptionWithIcons();
       #else
        // (independent UI test 2026-11-12) written as in the menus: "Ctrl+Alt+B", not "ctrl + alt + b"
        StringArray bits; bits.addTokens (k.getTextDescription(), "+", {});
        for (auto& b : bits) { b = b.trim(); b = b.length() == 1 ? b.toUpperCase() : b.substring (0, 1).toUpperCase() + b.substring (1).toLowerCase(); }
        bits.removeEmptyStrings();
        return bits.joinIntoString ("+");
       #endif
    }

    // (2026-12-26, app-8-16) the key a command has now, for the tooltips written by hand (the main window answers; "Mixer (F3)" stayed when the key was changed)
    inline std::function<String (const char* command)>& keyNow() { static std::function<String (const char*)> f; return f; }
    inline String withKey (const String& text, const char* command) { const auto k = keyNow() ? keyNow() (command) : String(); return k.isEmpty() ? text : text + " (" + k + ")"; }

    // (2026-12-26, design-32) a command's category as it is shown: "Item" is the name inside, everywhere else it is a clip
    inline String categoryText (const String& c) { return c == "Item" ? String ("Clip") : c; }

    // (2026-12-26, design-9) a number without decimals: String (x, 0) does not round, it writes every decimal there is
    inline String whole (double v)      { return std::isfinite (v) ? String ((juce::int64) std::llround (v)) : String ("-"); }
    // a tempo: "120", but "127.5" stays readable
    inline String tempoText (double b)  { return std::abs (b - std::round (b)) < 0.005 ? whole (b) : String (b, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }

    // (2026-12-26, design-21) a one-line field: the text in the middle of its height
    inline void styleField (TextEditor& e) { e.setJustification (Justification::centredLeft); e.setIndents (8, 0); }

    // (2026-12-26, design-42) the control that got the keyboard focus by the Tab key (a mouse click shows no frame)
    struct TabFocus : private FocusChangeListener
    {
        static bool has (const Component& c) { static TabFocus t; return t.by == &c && c.hasKeyboardFocus (false); }
    private:
        TabFocus() { Desktop::getInstance().addFocusChangeListener (this); }
        void globalFocusChanged (Component* c) override
        {
            if (auto* old = by.getComponent()) old->repaint();
            by = KeyPress::isKeyCurrentlyDown (KeyPress::tabKey) ? c : nullptr;
            if (c != nullptr) c->repaint();
        }
        Component::SafePointer<Component> by;
    };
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
    // (user 2026-12-22 22:11, measured beside the reference: blue was 3.6 % of our top against 0.3 % there) violet = a mode of the
    // transport is on (cycle, count-in, click ...), and nothing else; blue = a chosen switch of the arrange bar; the rest is grey
    Colour mode { 0xff6a24b8 }, mode2 { 0xffa873f2 };
    Colour neutralOn { 0xff6e6e6e }, neutralFill { 0xff8e8e8e };      // a chosen button / the filled part of a slider that is not a mode
    Colour mute, solo, rec;
    Colour redText { 0xffff5a4f };       // (2026-12-26, design-28) red as words; `red` / `rec` are for lights and fills
    Colour onNeutral() const { return neutralOn.getPerceivedBrightness() > 0.6f ? Colour (0xff141414) : Colours::white; }      // the ink on neutralOn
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
        // (2026-12-22, measured on screen: two pure neutral tones carry the window - the canvas #141414 and every panel
        // #202020 - so the only colour left is the music; ours were nine close, bluish tones)
        p.bg0 = Colour (0xff101010); p.bg1 = Colour (0xff202020); p.bg2 = Colour (0xff262626);
        p.bg3 = Colour (0xff303030); p.bg4 = Colour (0xff474747);
        p.line = Colour (0xff2a2a2a); p.line2 = Colour (0xff3a3a3a);
        // (user 2026-12-22 13:22) three text greys and no others: values and names, labels, hints / off
        p.text = Colour (0xffe6e6e6); p.text2 = Colour (0xffa4a4a4); p.text3 = Colour (0xff8f8f8f);      // (2026-12-26, design-28: 7a7a7a was 3.8 : 1)
        // (user 2026-12-22 14:19: "the blue places glow") a deep, matt blue: lit, not shining
        p.accent = Colour (0xff0b63b5); p.accent2 = Colour (0xff3d93e6);
        p.topBar = Colour (0xff282828); p.topText = p.text;
        p.lcd = Colour (0xff0f1110); p.lcdText = Colour (0xffeaeaea); p.lcdDim = Colour (0xff6c6c6c);
        p.lane = Colour (0xff141414); p.laneAlt = Colour (0xff141414); p.ruler = Colour (0xff181818);
        p.header = Colour (0xff202020); p.headerSel = Colour (0xff3a3a3a); p.sidePanel = Colour (0xff202020);   // design/main_window_2026-12-22.png
        p.green = Colour (0xff1fc25e); p.red = Colour (0xffe0423b);  p.yellow = Colour (0xffff7329);   // (review DS3: the green was a muddy 367745; the yellow stood behind this comment and was never set)
        p.mute = Colour (0xff0b63b5); p.solo = Colour (0xffff7329); p.rec = Colour (0xffe0423b);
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
        p.text = Colour (0xfff2f2f2); p.text2 = Colour (0xffcfcfcf); p.text3 = Colour (0xffbdbdbd);
        p.redText = Colour (0xffff7a70);
        p.neutralOn = Colour (0xffd0d0d0); p.neutralFill = Colour (0xffdadada);      // (2026-12-26, design-4: "on" was the same grey as "off" here)
        p.accent = Colour (0xff2c6fb9); p.accent2 = Colour (0xff6fa8ff);
        p.topBar = Colour (0xff9b9b9b); p.topText = Colour (0xff1e1e1e);
        p.lcd = Colour (0xff21242b); p.lcdText = Colour (0xffe9edf5); p.lcdDim = Colour (0xff7e8597);
        p.lane = Colour (0xff2c2c2c); p.laneAlt = Colour (0xff2a2a2a); p.ruler = Colour (0xff3f3f3f);
        p.header = Colour (0xff4d4d4d); p.headerSel = Colour (0xff5c5c5c); p.sidePanel = Colour (0xff4d4d4d);
        p.green = Colour (0xff34c76f); p.red = Colour (0xffd6403a); p.yellow = Colour (0xffff7329);
        p.mute = Colour (0xff2c6fb9); p.solo = Colour (0xffff7329); p.rec = Colour (0xffbe2a23);
        p.clipsFullColour = true;
        // saturated accents (user 2026-11-09 10:10: "to'yintirilgan holat yoqdi", design/theme_compare.png)
        {
            p.accent = Colour (0xff1f6bff); p.accent2 = Colour (0xff5b95ff);
            p.green = Colour (0xff00c853); p.red = Colour (0xffff3d2e); p.yellow = Colour (0xffff5a1f);
            p.mute = Colour (0xff1f6bff); p.solo = Colour (0xffff5a1f); p.rec = Colour (0xffff2d20);
            p.lcd = Colour (0xff171a2c); p.lcdText = Colour (0xffffffff); p.lcdDim = Colour (0xff8a93b5);
            p.bg0 = Colour (0xff262628); p.lane = Colour (0xff262628); p.laneAlt = Colour (0xff242426);
        }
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
    // the palette: 24 hues in 4 strengths (user 2026-12-22 23:38: "take the reference's palette in full"). The second row was measured on
    // his screen and turned to sRGB with that screen's own profile; the other rows follow the steps measured on the green
    inline constexpr int wideHues = 24, wideRows = 4;
    inline Colour wide (int hue, int row)
    {
        static const uint32 t[wideRows][wideHues] = {
            { 0xffdc2100, 0xffda5000, 0xffd47a00, 0xffd1a600, 0xffcbca00, 0xffa2cb00, 0xff71cd00, 0xff32cc00, 0xff00cd00, 0xff00ce48, 0xff00cd79, 0xff00cea5,
              0xff00cdce, 0xff00accb, 0xff0097d3, 0xff0081d9, 0xff2c66dc, 0xff4542e3, 0xff623edd, 0xff7f2fdc, 0xff9f21da, 0xffb500d3, 0xffde00d2, 0xffde00ac },
            { 0xffb12f05, 0xffaf4c00, 0xffab6700, 0xffa98600, 0xffa3a300, 0xff82a500, 0xff59a500, 0xff27a500, 0xff00a516, 0xff00a645, 0xff00a565, 0xff00a685,
              0xff00a6a6, 0xff008aa4, 0xff007eaa, 0xff1a6faf, 0xff325cb2, 0xff4342b7, 0xff593fb2, 0xff6e35b2, 0xff852cb0, 0xff9500ab, 0xffb300aa, 0xffb3008e },
            { 0xff882e15, 0xff85410f, 0xff845303, 0xff816a00, 0xff7d7e00, 0xff677f00, 0xff4b7f00, 0xff2b7f00, 0xff007e21, 0xff00803c, 0xff007f53, 0xff008068,
              0xff007f7f, 0xff006d7e, 0xff006483, 0xff235986, 0xff314d89, 0xff3c3c8d, 0xff4a3989, 0xff593288, 0xff6a2c87, 0xff751683, 0xff8a1182, 0xff89106f },
            { 0xff5e2718, 0xff5d3215, 0xff5a3d12, 0xff5a4a07, 0xff575800, 0xff495701, 0xff375802, 0xff275802, 0xff005720, 0xff00592f, 0xff00583c, 0xff00594a,
              0xff005959, 0xff004d57, 0xff12485a, 0xff20415d, 0xff283a5f, 0xff302f63, 0xff382e5f, 0xff42295e, 0xff4c265d, 0xff53185b, 0xff5f185a, 0xff5f174f } };
        return Colour (t[jlimit (0, wideRows - 1, row)][((hue % wideHues) + wideHues) % wideHues]);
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
            if (c.getARGB() == old[i]) return i == 0 ? wide (0, 0) : preset (0)[i];
            if (c.getARGB() == oldStudio[i]) return preset (4)[i];
        }
        // the colours before 0.1.161: the "Studio" 16, the instrument green, every red of ours, the panel's 24 x 4
        static const uint32 studio2[] = { 0xffcc2b3b, 0xffd36d1c, 0xffcba212, 0xff84b521, 0xff2bb250, 0xff11c9a4, 0xff0997cc, 0xff1671b7,
                                          0xff4643d7, 0xff7638d3, 0xffc728c9, 0xffd12f7c, 0xffa6692e };
        for (int i = 0; i < 13; ++i) if (c.getARGB() == studio2[i]) return preset (4)[i];
        if (c.getARGB() == 0xff22a834) return wide (8, 1);
        if (c.getARGB() == 0xffc62f3b) return wide (0, 0);
        const float sat[] = { 0.62f, 0.76f, 0.80f, 0.74f }, bri[] = { 0.90f, 0.78f, 0.60f, 0.40f };
        for (int r = 0; r < 4; ++r) for (int h = 0; h < 24; ++h)
            if (c == Colour::fromHSV ((float) h / 24.0f, sat[r], bri[r], 1.0f)) return h == 0 && r == 1 ? wide (0, 0) : wide (h, r);
        return c;
    }

    inline Array<Colour> preset (int which)
    {
        if (which == 4)
        {
            // from the wide palette above; its fullest red (the greys are ours)
            const Colour logic[] = { wide (0, 0), wide (1, 1), wide (3, 1), wide (6, 1), wide (8, 1), wide (11, 1), wide (13, 1), wide (15, 1),
                                     wide (17, 1), wide (19, 1), wide (22, 1), wide (23, 1), wide (1, 2), Colour (0xff5e6f8c), Colour (0xff7b8796), Colour (0xff4e545e) };
            Array<Colour> a;
            for (auto c : logic) a.add (c);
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

// (2026-12-26, main-38) Max Studio's own files that the user never made: in Application Support / Max Studio, where "Logs and crash
// reports" looks. They were in ~/Library/Max Studio; each is moved over once (a test run moves nothing)
namespace AppFolder
{
    inline File old() { return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio"); }
    inline File kept (const String& name)
    {
        static const bool test = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isNotEmpty();
        auto dir = File::getSpecialLocation (File::userApplicationDataDirectory)
                      #if JUCE_MAC
                       .getChildFile ("Application Support")
                      #endif
                       .getChildFile (test ? "Max Studio Test" : "Max Studio");
        dir.createDirectory();
        const auto now = dir.getChildFile (name), before = old().getChildFile (name);
        if (! test && now != before && ! now.exists() && before.exists() && ! before.moveFileTo (now)) return before;
        return now;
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
        auto line = UI::whole (now - t0).paddedLeft (' ', 6) + " ms  (+" + UI::whole (now - last) + ")  " + what;
        last = now;
        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_STARTUP", {}).isNotEmpty()) std::cerr << "STARTUP " << line << std::endl;
        File drive ("/Volumes/T9/Max Studio/Logs");
        auto f = drive.isDirectory() ? drive.getChildFile ("startup.log")
                                     : AppFolder::kept ("startup.log");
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
        uint64 h = (uint64) v.getType().toString().hashCode64();          // (2026-12-26, app9-7: unsigned, it runs over on purpose)
        for (int i = 0; i < v.getNumProperties(); ++i)
        {
            auto id = v.getPropertyName (i);
            h = h * 31 + (uint64) id.toString().hashCode64();
            h = h * 31 + (uint64) v[id].toString().hashCode64();
        }
        for (auto c : v) h = h * 131 + (uint64) treeHash (c);
        return (int64) h;
    }
}

namespace UI
{
    // small line icons for menus (16 x 16 box); also picked from an item's words when it has no icon of its own
    inline Path menuGlyph (const String& name)
    {
        Path p;
        auto line = [&] (float x0, float y0, float x1, float y1) { p.startNewSubPath (x0, y0); p.lineTo (x1, y1); };
        if (name == "pen")    { p.startNewSubPath (3, 13); p.lineTo (3, 10); p.lineTo (11, 2); p.lineTo (14, 5); p.lineTo (6, 13); p.closeSubPath(); }
        if (name == "dup")    { p.addRectangle (2, 5, 8, 8); p.addRectangle (5, 2, 8, 8); }
        if (name == "plus")   { line (3, 8, 13, 8); line (8, 3, 8, 13); }
        if (name == "folder") { p.startNewSubPath (2, 4); p.lineTo (6, 4); p.lineTo (8, 6); p.lineTo (14, 6); p.lineTo (14, 13); p.lineTo (2, 13); p.closeSubPath(); }
        if (name == "group")  { p.addEllipse (2.5f, 4, 6, 6); p.addEllipse (7.5f, 4, 6, 6); }
        if (name == "snow")   { for (int a = 0; a < 3; ++a) { const float t = a * MathConstants<float>::pi / 3.0f; line (8 - 6 * std::cos (t), 8 - 6 * std::sin (t), 8 + 6 * std::cos (t), 8 + 6 * std::sin (t)); } }
        if (name == "bounce") { p.startNewSubPath (2, 12); p.lineTo (6, 4); p.lineTo (10, 10); p.lineTo (14, 4); }
        if (name == "auto")   { p.startNewSubPath (2, 12); p.lineTo (6, 8); p.lineTo (10, 10); p.lineTo (14, 3); p.addEllipse (4.6f, 6.6f, 2.8f, 2.8f); p.addEllipse (8.6f, 8.6f, 2.8f, 2.8f); }
        if (name == "tmpl")   { p.addRectangle (2, 3, 12, 10); line (2, 7, 14, 7); }
        if (name == "clock")  { p.addEllipse (2, 2, 12, 12); p.startNewSubPath (8, 4.5f); p.lineTo (8, 8); p.lineTo (10.8f, 9.6f); }
        if (name == "page")   { p.startNewSubPath (3.5f, 2); p.lineTo (9.5f, 2); p.lineTo (12.5f, 5); p.lineTo (12.5f, 14); p.lineTo (3.5f, 14); p.closeSubPath(); line (6, 7.5f, 10, 7.5f); line (6, 10.5f, 10, 10.5f); }
        if (name == "head")   { for (int i = 0; i < 3; ++i) line (2, 4 + i * 4.0f, 14, 4 + i * 4.0f); p.addEllipse (5, 2.5f, 3, 3); p.addEllipse (9, 6.5f, 3, 3); }
        if (name == "icons")  { p.addRoundedRectangle (2, 2, 5, 5, 1); p.addRoundedRectangle (9, 2, 5, 5, 1); p.addRoundedRectangle (2, 9, 5, 5, 1); p.addRoundedRectangle (9, 9, 5, 5, 1); }
        if (name == "trash")  { line (3, 5, 13, 5); p.startNewSubPath (4, 5); p.lineTo (5, 14); p.lineTo (11, 14); p.lineTo (12, 5); p.startNewSubPath (6, 5); p.lineTo (7, 2.5f); p.lineTo (9, 2.5f); p.lineTo (10, 5); }
        if (name == "scissors") { p.addEllipse (2, 9, 4, 4); p.addEllipse (2, 3, 4, 4); line (5.5f, 6, 14, 12); line (5.5f, 10, 14, 4); }
        if (name == "copy")   { p.addRoundedRectangle (2, 5, 8, 9, 1.5f); p.startNewSubPath (5, 4); p.lineTo (5, 2); p.lineTo (14, 2); p.lineTo (14, 11); p.lineTo (11, 11); }
        if (name == "paste")  { p.addRoundedRectangle (3, 3, 10, 11, 1.5f); p.addRoundedRectangle (6, 1.5f, 4, 3, 1); }
        if (name == "undo")   { p.startNewSubPath (5, 4); p.lineTo (2, 7); p.lineTo (5, 10); p.startNewSubPath (2, 7); p.cubicTo (8, 7, 14, 7, 14, 12); }
        if (name == "reveal") { p.addEllipse (2, 2, 9, 9); line (9.5f, 9.5f, 14, 14); }
        if (name == "info")   { p.addEllipse (2, 2, 12, 12); line (8, 7, 8, 11); p.addEllipse (7.4f, 4.4f, 1.2f, 1.2f); }
        if (name == "gear")   { p.addEllipse (5, 5, 6, 6); for (int a = 0; a < 6; ++a) { const float t = a * MathConstants<float>::pi / 3.0f; line (8 + 4.5f * std::cos (t), 8 + 4.5f * std::sin (t), 8 + 6.5f * std::cos (t), 8 + 6.5f * std::sin (t)); } }
        if (name == "star")   { for (int i = 0; i < 10; ++i) { const float a = i * MathConstants<float>::pi / 5.0f - MathConstants<float>::halfPi, r = i % 2 ? 2.6f : 6.0f; if (i == 0) p.startNewSubPath (8 + r * std::cos (a), 8.5f + r * std::sin (a)); else p.lineTo (8 + r * std::cos (a), 8.5f + r * std::sin (a)); } p.closeSubPath(); }
        if (name == "play")   { p.addTriangle (5, 3, 5, 13, 13, 8); }
        if (name == "wave")   { const float h[] = { 4, 8, 11, 7, 4 }; for (int i = 0; i < 5; ++i) line (2.5f + i * 2.75f, 8 - h[i] * 0.5f, 2.5f + i * 2.75f, 8 + h[i] * 0.5f); }
        if (name == "power")  { p.addCentredArc (8, 8.5f, 5.5f, 5.5f, 0.0f, 0.6f, MathConstants<float>::twoPi - 0.6f, true); line (8, 2, 8, 7); }
        if (name == "mute")   { p.startNewSubPath (2, 6); p.lineTo (5, 6); p.lineTo (9, 3); p.lineTo (9, 13); p.lineTo (5, 10); p.lineTo (2, 10); p.closeSubPath(); line (11, 6, 14, 10); line (14, 6, 11, 10); }
        if (name == "split")  { line (8, 2, 8, 14); p.startNewSubPath (2, 5); p.lineTo (5, 8); p.lineTo (2, 11); p.startNewSubPath (14, 5); p.lineTo (11, 8); p.lineTo (14, 11); }
        if (name == "export") { line (8, 10, 8, 2); p.startNewSubPath (5, 5); p.lineTo (8, 2); p.lineTo (11, 5); p.startNewSubPath (3, 9); p.lineTo (3, 14); p.lineTo (13, 14); p.lineTo (13, 9); }
        if (name == "load")   { line (8, 2, 8, 10); p.startNewSubPath (5, 7); p.lineTo (8, 10); p.lineTo (11, 7); p.startNewSubPath (3, 9); p.lineTo (3, 14); p.lineTo (13, 14); p.lineTo (13, 9); }
        if (name == "colour") { p.addEllipse (2, 2, 12, 12); line (8, 2, 8, 14); }
        if (name == "plug")   { line (6, 2, 6, 5); line (10, 2, 10, 5); p.addRoundedRectangle (4, 5, 8, 5, 1.5f); line (8, 10, 8, 14); }
        if (name == "refresh") { p.addCentredArc (8, 8, 5.5f, 5.5f, 0.0f, 0.4f, MathConstants<float>::twoPi - 0.6f, true); p.startNewSubPath (11.5f, 1.8f); p.lineTo (12.3f, 4.6f); p.lineTo (9.4f, 5.0f); }
        return p;
    }

    // the icon an item gets from its words (Rename, Delete..., Show in Finder): "" = none
    inline String menuGlyphFor (const String& textIn)
    {
        auto t = textIn.toLowerCase().trim();
        auto starts = [&] (const char* w) { return t.startsWith (w); };
        if (starts ("rename")) return "pen";
        if (starts ("delete") || starts ("remove") || starts ("move to trash") || starts ("clear")) return "trash";
        if (starts ("duplicate") || starts ("clone")) return "dup";
        if (starts ("copy")) return "copy";
        if (starts ("paste")) return "paste";
        if (starts ("cut")) return "scissors";
        if (starts ("split") || starts ("chop")) return "split";
        if (starts ("undo") || starts ("revert") || starts ("reset")) return "undo";
        if (t.contains ("finder") || starts ("reveal") || starts ("show in") || starts ("find")) return "reveal";
        if (starts ("info") || starts ("properties") || starts ("about")) return "info";
        if (starts ("settings") || starts ("options") || starts ("preferences") || t.contains ("configuration")) return "gear";
        if (t.contains ("favorite") || t.contains ("favourite")) return "star";
        if (starts ("play") || starts ("preview") || starts ("audition")) return "play";
        if (starts ("new") || starts ("add") || starts ("insert") || starts ("create")) return "plus";
        if (starts ("freeze") || starts ("unfreeze")) return "snow";
        if (starts ("bounce") || starts ("render")) return "bounce";
        if (t.contains ("automation") || starts ("automate")) return "auto";
        if (t.contains ("template")) return "tmpl";
        if (starts ("export") || starts ("save")) return "export";
        if (starts ("import") || starts ("load") || starts ("open") || starts ("replace")) return "load";
        if (starts ("colour") || starts ("color") || t.contains (" colour")) return "colour";
        if (starts ("mute") || starts ("unmute")) return "mute";
        if (starts ("bypass") || starts ("enable") || starts ("disable") || starts ("turn ")) return "power";
        if (starts ("group")) return "group";
        if (starts ("move to folder") || starts ("folder")) return "folder";
        if (starts ("rescan") || starts ("scan") || starts ("reload") || starts ("refresh") || starts ("analyse") || starts ("analyze")) return "refresh";
        if (t.contains ("plugin") || t.contains ("plug-in")) return "plug";
        if (t.contains ("waveform") || t.contains ("audio")) return "wave";
        return {};
    }
    // items that destroy something are drawn red
    inline bool menuDanger (const String& textIn)
    {
        auto t = textIn.toLowerCase().trim();
        return t.startsWith ("delete") || t.startsWith ("move to trash") || t.startsWith ("remove all") || t.startsWith ("clear list");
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
    // (user 2026-12-22 14:21: "our tracks look ugly") a plain grey cap with a white line across: no glass, no glow, no colour mark
    inline void glassCap (Graphics& g, Rectangle<float> cap, Colour, bool pressed)
    {
        cap = cap.withSizeKeepingCentre (std::round (cap.getWidth() * 0.80f), std::round (cap.getHeight() * 0.92f));
        const float rad = 3.0f, cy = cap.getCentreY();
        g.setColour (Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (cap.expanded (1.0f).translated (0.0f, 0.5f), rad + 1.0f);
        const float k = pressed ? 0.10f : 0.0f;
        g.setColour (Colour (0xff8a8a8a).brighter (k)); g.fillRoundedRectangle (cap, rad);
        // the lower half in the shade, the two grips
        { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (cap.withTop (cy).getSmallestIntegerContainer()); g.setColour (Colour (0xff757575).brighter (k)); g.fillRoundedRectangle (cap, rad); }
        g.setColour (Colours::black.withAlpha (0.22f));
        for (float d : { 0.30f, 0.39f }) { g.fillRect (cap.getX() + 2.0f, cy - cap.getHeight() * d, cap.getWidth() - 4.0f, 1.0f); g.fillRect (cap.getX() + 2.0f, cy + cap.getHeight() * d - 1.0f, cap.getWidth() - 4.0f, 1.0f); }
        g.setColour (Colours::white); g.fillRect (cap.getX(), cy - 0.75f, cap.getWidth(), 1.5f);
    }

    // a clear glass bead (knobs, slider thumbs)
    inline void glassBead (Graphics& g, Rectangle<float> b, bool pressed)
    {
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillEllipse (b.expanded (0.75f));
        g.setColour (Colour (pressed ? 0xffffffff : 0xffdcdcdc)); g.fillEllipse (b);
    }

}

namespace UI
{
    inline void flatKnob (Graphics& g, Rectangle<float> r, float startA, float endA, float a, bool bipolar, Colour value, bool hot, bool enabled = true)
    {
        const auto c = r.getCentre();
        const float size = r.getWidth(), ring = jmax (2.2f, size * 0.10f);
        g.setColour (Colour (0xff0a0a0a)); g.fillEllipse (r);
        const float from = bipolar ? (startA + endA) * 0.5f : startA;
        if (std::abs (a - from) > 0.03f)
        {
            Path v; v.addCentredArc (c.x, c.y, (size - ring) * 0.5f, (size - ring) * 0.5f, 0, from, a, true);
            g.setColour (value.withMultipliedAlpha (enabled ? 1.0f : 0.4f)); g.strokePath (v, PathStrokeType (ring * 0.8f));
        }
        const auto disc = r.reduced (ring);
        g.setColour (Colour (hot ? 0xff767676 : 0xff646464).withMultipliedAlpha (enabled ? 1.0f : 0.5f)); g.fillEllipse (disc);
        const float R = disc.getWidth() * 0.5f;
        g.setColour (Colours::white.withAlpha (enabled ? 1.0f : 0.5f));
        g.drawLine (c.x + R * 0.30f * std::sin (a), c.y - R * 0.30f * std::cos (a), c.x + (R - 0.5f) * std::sin (a), c.y - (R - 0.5f) * std::cos (a), jmax (1.8f, size * 0.075f));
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
        // the scheme first: setColourScheme() sets every widget colour again, so the colours below must come after it
        // (it used to come last and made e.g. the menus' window opaque - white corners on the Mac)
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
        setColour (ResizableWindow::backgroundColourId, c.bg0);
        setColour (DocumentWindow::backgroundColourId, c.bg0);
        setColour (TextButton::buttonColourId, c.bg3);
        setColour (TextButton::buttonOnColourId, c.neutralOn);         // (2026-12-26, design-16: blue only on the arrange bar and snap)
        setColour (TextButton::textColourOffId, c.text);
        setColour (TextButton::textColourOnId, c.onNeutral());         // (design-6)
        setColour (ComboBox::backgroundColourId, c.bg3);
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
        setColour (Slider::rotarySliderFillColourId, c.neutralFill);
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

    }

    Typeface::Ptr getTypefaceForFont (const Font& f) override
    {
        return LookAndFeel_V4::getTypefaceForFont (f);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour& bg, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = bg;
        // in an alert made directly (not through createAlertWindow): the Return button is the accent one
        if (auto* tb = dynamic_cast<TextButton*> (&b); tb != nullptr && dynamic_cast<AlertWindow*> (b.getParentComponent()) != nullptr
                                                        && isAlertPrimary (b))
        {
            c = P().accent;
            if (tb->findColour (TextButton::textColourOffId) != Colours::white) tb->setColour (TextButton::textColourOffId, Colours::white);
        }
        if (b.getToggleState())  c = findColour (TextButton::buttonOnColourId);
        if (down)                c = c.brighter (0.15f);
        else if (over)           c = c.brighter (0.07f);
        if (ThemeManager::get().isLogicTheme() && r.getHeight() >= 16.0f)
        {
            UI::glass (g, r, jmin (8.0f, r.getHeight() * 0.32f), c, 0.9f, down);       // Liquid Glass (Studio Grey)
            focusFrame (g, b, r, jmin (8.0f, r.getHeight() * 0.32f));
            return;
        }
        g.setColour (c);
        g.fillRoundedRectangle (r, 5.0f);
        focusFrame (g, b, r, 5.0f);
    }
    static void focusFrame (Graphics& g, const Component& c, Rectangle<float> r, float radius)      // (design-42)
    {
        if (! UI::TabFocus::has (c)) return;
        g.setColour (P().accent2); g.drawRoundedRectangle (r.reduced (0.75f), radius, 1.5f);
    }

    // right-click and menu-bar menus: the same font as the rest of the app, a calm size
    Font getPopupMenuFont() override { return Font (FontOptions (UI::fs (14.0f))); }
    Font getComboBoxFont (ComboBox& b) override
    {
        if (b.getProperties().contains ("field")) return Font (FontOptions (UI::fs (12.5f)));        // (2026-12-26, design-27: as the other fields of Settings)
        return Font (FontOptions (jmin (14.0f, (float) b.getHeight() * 0.6f)));
    }
    void positionComboBoxText (ComboBox& box, Label& l) override
    {
        LookAndFeel_V4::positionComboBoxText (box, l);
        if (box.getProperties().contains ("field")) { l.setBounds (0, 1, box.getWidth() - 22, box.getHeight() - 2); l.setBorderSize ({ 0, 8, 0, 0 }); }
    }

    // (2026-12-26, design-26) semibold, as the buttons of the main windows
    Font getTextButtonFont (TextButton&, int h) override   { return FontOptions (jmin (13.0f, (float) h * 0.55f), Font::bold); }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float startA, float endA, Slider& s) override
    {
        // (user 2026-12-22 14:17: "our pan knob is faint") a flat grey disc in a black ring, as big as its place allows, and a
        // white pointer; the ring lights in the track's colour from the middle / start to the value
        auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (1.0f);
        const float size = jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (size, size);
        UI::flatKnob (g, r, startA, endA, startA + pos * (endA - startA), s.getMinimum() < 0 && s.getMaximum() > 0,
                      UI::trackColourOf (s, s.findColour (Slider::rotarySliderFillColourId)), s.isMouseOverOrDragging(), s.isEnabled());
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
                auto lv = jlimit (0.0f, 1.0f, (float) s.getProperties()["level"]);
                if (lv > 0.0f)
                {
                    auto lw = (float) w * lv;
                    ColourGradient lg (Colour (0xff3ccf5d), (float) x, 0.0f, Colour (0xffef5a4a), (float) x + (float) w, 0.0f, false);
                    lg.addColour (0.70, Colour (0xff3ccf5d)); lg.addColour (0.86, Colour (0xffff7a2e));
                    g.setGradientFill (lg);
                    g.fillRoundedRectangle ((float) x, cy - 2.5f, lw, 1.6f, 0.8f);
                    g.fillRoundedRectangle ((float) x, cy + 0.9f, lw * 0.96f, 1.6f, 0.8f);
                }
            }
            else
            {
                g.setColour (P().bg0.darker (0.2f));
                g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
                // the value in grey (2026-12-26, design-16); a slider may ask for its own ("trackColour")
                g.setColour (UI::trackColourOf (s, P().neutralFill));
                g.fillRoundedRectangle ((float) x, cy - 2.0f, pos - (float) x, 4.0f, 2.0f);
            }
            auto d = s.getProperties().contains ("level") ? jlimit (12.0f, 19.0f, (float) h) : jlimit (10.0f, 16.0f, (float) h - 2.0f);
            Rectangle<float> th (pos - d * 0.5f, cy - d * 0.5f, d, d);
            if (s.getProperties().contains ("plain"))
            {
                // Logic's track header thumb: a plain light-grey ball, a soft shadow
                g.setColour (Colour (0xff0f0f0f)); g.fillEllipse (th.expanded (1.0f));
                g.setColour (Colour (0xff949494)); g.fillEllipse (th);
                g.setColour (Colour (s.isMouseButtonDown() ? 0xff9a9a9a : 0xff767676)); g.fillEllipse (th.reduced (1.0f));
            }
            else
            {
                UI::glassBead (g, th, s.isMouseButtonDown());
            }
            return;
        }

        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
    }

    // alerts: a rounded card (the window is see-through where the system allows it), a round badge for the kind,
    // the buttons on a darker footer band, the default button (Return) in the accent colour
    AlertWindow* createAlertWindow (const String& title, const String& message, const String& b1, const String& b2, const String& b3,
                                    MessageBoxIconType icon, int numButtons, Component* associated) override
    {
        auto* aw = LookAndFeel_V4::createAlertWindow (title, message, b1, b2, b3, icon, numButtons, associated);
        if (aw != nullptr) styleAlert (*aw);
        return aw;
    }
    // the default button of an alert: Return, or the first one (it gives 1: "Save", "OK", "Yes"...)
    static bool isAlertPrimary (Button& b) { return b.isRegisteredForShortcut (KeyPress (KeyPress::returnKey)) || b.getCommandID() == 1; }
    Array<int> getWidthsForTextButtons (AlertWindow& aw, const Array<TextButton*>& bs) override
    {
        auto w = LookAndFeel_V4::getWidthsForTextButtons (aw, bs);
        for (auto& x : w) x = jmax (96, x + 12);
        return w;
    }
    static void styleAlert (AlertWindow& aw)
    {
        if (Desktop::canUseSemiTransparentWindows()) aw.setOpaque (false);
        for (auto* c : aw.getChildren())
            if (auto* b = dynamic_cast<TextButton*> (c))
            {
                const bool primary = isAlertPrimary (*b);
                b->setColour (TextButton::buttonColourId, primary ? P().accent : (ThemeManager::get().isLogicTheme() ? Colour (0xff4a4b50) : Colour (0xff303030)));
                b->setColour (TextButton::textColourOffId, primary ? Colours::white : P().text);
            }
    }
    void drawAlertBox (Graphics& g, AlertWindow& alert, const Rectangle<int>& textArea, TextLayout& layout) override
    {
        auto b = alert.getLocalBounds().toFloat();
        const bool grey = ThemeManager::get().isLogicTheme();
        const bool round = ! alert.isOpaque();
        const bool glass = round && Glass::enabled();                         // (TODO 370) the system's blur under the card
        if (glass) Glass::attachPane (alert, 0.0f, 12.0f);
        const auto card = (grey ? Colour (0xff3a3b3f) : Colour (0xff1f1f1f)).withAlpha (glass ? 0.42f : 1.0f),      // (2026-12-26, design-38: neutral, as the panels)
                   foot = (grey ? Colour (0xff323336) : Colour (0xff181818)).withAlpha (glass ? 0.40f : 1.0f);
        // the footer band: from a little above the buttons to the bottom
        float footTop = b.getBottom();
        for (auto* c : alert.getChildren())
            if (dynamic_cast<Button*> (c) != nullptr && c->isVisible()) footTop = jmin (footTop, (float) c->getY() - 14.0f);
        {
            Graphics::ScopedSaveState ss (g);
            Path shape; shape.addRoundedRectangle (b, round ? 12.0f : 0.0f);
            g.reduceClipRegion (shape);
            g.setColour (card); g.fillRect (b);
            if (footTop < b.getBottom())
            {
                g.setColour (foot); g.fillRect (b.withTop (footTop));
                g.setColour (Colours::white.withAlpha (0.06f)); g.fillRect (b.withTop (footTop).withHeight (1.0f));
            }
        }
        g.setColour (Colours::white.withAlpha (grey ? 0.14f : 0.10f));
        if (round) g.drawRoundedRectangle (b.reduced (0.5f), 12.0f, 1.0f); else g.drawRect (b, 1.0f);
        auto text = textArea.toFloat().withTop (22.0f).withBottom (footTop);
        const auto type = alert.getAlertType();
        if (type != MessageBoxIconType::NoIcon)
        {
            // a round badge: ! warning (vivid orange), ? question (accent), i info (accent)
            const Colour col = type == MessageBoxIconType::WarningIcon ? Colour (0xffff7329) : P().accent2;      // (design-15)
            auto badge = Rectangle<float> (24.0f, 22.0f, 40.0f, 40.0f);
            g.setColour (col.withAlpha (0.16f)); g.fillEllipse (badge);
            g.setColour (col.withAlpha (0.45f)); g.drawEllipse (badge.reduced (0.5f), 1.0f);
            g.setColour (col); g.setFont (FontOptions (UI::fs (19.0f), Font::bold));
            g.drawText (type == MessageBoxIconType::WarningIcon ? "!" : type == MessageBoxIconType::QuestionIcon ? "?" : "i", badge, Justification::centred);
            text = text.withLeft (80.0f).withRight (alert.getWidth() - 24.0f);
        }
        else text = text.withX (24.0f).withRight (alert.getWidth() - 24.0f);
        layout.draw (g, text);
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
    // the menu's window is see-through: the pane (rounded) and its soft shadow are drawn here, inside a margin.
    // The system's own shadow is off (getMenuWindowFlags): on the Mac it is worked out from the rectangular window
    // and left square, light corners outside the rounded pane.
    static constexpr float menuMargin = 6.0f;
    int getMenuWindowFlags() override { return 0; }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        auto full = Rectangle<float> (0, 0, (float) w, (float) h);
        if (! Desktop::canUseSemiTransparentWindows())
        {
            // (no see-through windows: an opaque pane to the edges, square corners)
            g.setColour (Colour (0xff1f1f1f)); g.fillRect (full);
            g.setColour (Colours::white.withAlpha (0.10f)); g.drawRect (full, 1.0f);
            return;
        }
        g.fillAll (Colours::transparentBlack);
        auto r = full.reduced (menuMargin);
        const bool glass = Glass::enabled();                                  // the blur is under the pane: no shadow inside it
        {
            Graphics::ScopedSaveState ss (g);
            if (glass)
            {
                Path outside; outside.setUsingNonZeroWinding (false); outside.addRectangle (full); outside.addRoundedRectangle (r, 12.0f);
                g.reduceClipRegion (outside);
            }
            for (int i = (int) menuMargin; i >= 1; --i)
            {
                g.setColour (Colours::black.withAlpha (0.05f * (float) (menuMargin + 1 - i) / menuMargin));
                g.fillRoundedRectangle (r.expanded ((float) i).translated (0.0f, 1.5f), 12.0f + (float) i);
            }
        }
        const bool grey = ThemeManager::get().isLogicTheme();
        g.setColour ((grey ? Colour (0xff35363a) : Colour (0xff1f1f1f)).withAlpha (glass ? 0.42f : 0.98f));
        g.fillRoundedRectangle (r, 12.0f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.05f), 0, r.getY(), Colours::white.withAlpha (0.0f), 0, r.getY() + (float) jmin (h, 120), false));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
    }
    // (TODO 370) the system's blur under the pane (the window is already see-through; the window exists when this is called)
    void preparePopupMenuWindow (Component& w) override { Glass::attachPane (w, menuMargin, 12.0f); }
    int getPopupMenuBorderSize() override { return Desktop::canUseSemiTransparentWindows() ? 7 + (int) menuMargin : 7; }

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

    // every menu item the same way: a rounded highlight, an icon column (the item's own, or one from its words),
    // the text, the key in grey on the right, a chevron for a submenu, a check in the accent colour; deleting is red
    void getIdealPopupMenuItemSize (const String& text, bool isSeparator, int standardMenuItemHeight, int& w, int& h) override
    {
        if (isSeparator) { w = 50; h = 9; return; }
        auto font = getPopupMenuFont();
        h = standardMenuItemHeight > 0 ? jmax (standardMenuItemHeight, 26) : 27;
        w = GlyphArrangement::getStringWidthInt (font, text) + 44 + 34 + 28;
    }
    void drawPopupMenuSectionHeader (Graphics& g, const Rectangle<int>& area, const String& name) override
    {
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText (name, area.withTrimmedLeft (14).withTrimmedTop (6), Justification::centredLeft, true);
    }
    void drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const String& text, const String& shortcutKeyText,
                            const Drawable* icon, const Colour* textColour) override
    {
        auto r = area.toFloat();
        if (isSeparator)
        {
            g.setColour (Colours::white.withAlpha (0.08f));
            g.fillRect (r.getX() + 6.0f, r.getCentreY(), r.getWidth() - 12.0f, 1.0f);
            return;
        }
        const bool danger = UI::menuDanger (text);
        const Colour red (0xffff6b70);
        if (isHighlighted && isActive)
        {
            g.setColour (danger ? red.withAlpha (0.20f) : P().accent);
            g.fillRoundedRectangle (r.reduced (5.0f, 1.0f), 7.0f);
        }
        Colour ink = textColour != nullptr ? *textColour : (danger ? red : P().text);
        if (textColour != nullptr && isHighlighted && ! danger && textColour->getPerceivedBrightness() < 0.5f) ink = Colours::white;
        if (! isActive) ink = ink.withAlpha (0.38f);
        // the icon column
        auto iconBox = Rectangle<float> (r.getX() + 14.0f, r.getCentreY() - 8.0f, 16.0f, 16.0f);
        if (icon != nullptr)
            icon->drawWithin (g, iconBox, RectanglePlacement::centred, isActive ? 1.0f : 0.4f);
        else if (auto name = UI::menuGlyphFor (text); name.isNotEmpty())
        {
            auto p = UI::menuGlyph (name);
            Path stroked; PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (stroked, p);
            g.setColour ((danger ? red : (isHighlighted ? Colours::white : P().text2)).withAlpha (isActive ? 1.0f : 0.4f));
            g.fillPath (stroked, AffineTransform::translation (iconBox.getX(), iconBox.getY()));
        }
        auto textR = r.withTrimmedLeft (40.0f).withTrimmedRight (14.0f);
        if (hasSubMenu)
        {
            auto c = Point<float> (r.getRight() - 18.0f, r.getCentreY());
            Path ch; ch.startNewSubPath (c.x - 2.5f, c.y - 4.0f); ch.lineTo (c.x + 1.5f, c.y); ch.lineTo (c.x - 2.5f, c.y + 4.0f);
            g.setColour (isHighlighted ? Colours::white : P().text3);
            g.strokePath (ch, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
            textR.removeFromRight (16.0f);
        }
        if (isTicked)
        {
            auto c = Point<float> (r.getRight() - (hasSubMenu ? 36.0f : 20.0f), r.getCentreY());
            Path tk; tk.startNewSubPath (c.x - 4.5f, c.y); tk.lineTo (c.x - 1.5f, c.y + 3.0f); tk.lineTo (c.x + 4.5f, c.y - 3.5f);
            g.setColour (isHighlighted ? Colours::white : P().accent2);      // (design-15)
            g.strokePath (tk, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            textR.removeFromRight (18.0f);
        }
        if (shortcutKeyText.isNotEmpty())
        {
            // JUCE writes "shortcut: 'K', ctrl + K" (quotes on a plain key, lower-case modifiers, several keys
            // with commas): shown the same way everywhere - "K / Ctrl+K", the key in capitals, modifiers capitalised
            auto keyText = shortcutKeyText;
            if (keyText.startsWithIgnoreCase ("shortcut:")) keyText = keyText.fromFirstOccurrenceOf (":", false, false).trim();
            {
                StringArray parts, tidy;
                parts.addTokens (keyText.replace (", ", "\n"), "\n", {});      // (2026-12-26, design-22: the key itself can be a comma)
                for (auto part : parts)
                {
                    if (part.trim().startsWithIgnoreCase ("shortcut:")) part = part.fromFirstOccurrenceOf (":", false, false);
                    part = part.trim().removeCharacters ("'");
                    if (part.isEmpty()) continue;
                    if (part == "+" || part.endsWith ("+ +") || part.endsWith ("++")) part = part.dropLastCharacters (1).trimEnd() + "PLUSKEY";
                    StringArray bits; bits.addTokens (part, "+", {});
                    for (auto& b : bits)
                    {
                        b = b.trim();
                        b = b.containsIgnoreCase ("PLUSKEY") ? b.replace ("PLUSKEY", "+") : b.length() == 1 ? b.toUpperCase() : b.substring (0, 1).toUpperCase() + b.substring (1).toLowerCase();
                    }
                    bits.removeEmptyStrings();
                    tidy.add (bits.joinIntoString ("+"));
                }
                if (! tidy.isEmpty()) keyText = tidy.joinIntoString (" / ");
            }
            g.setColour (isHighlighted && ! danger ? Colours::white.withAlpha (0.75f) : P().text3);
            g.setFont (FontOptions (UI::fs (11.5f)));
            auto kw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), keyText) + 4.0f;
            g.drawText (keyText, textR.removeFromRight (kw), Justification::centredRight, false);
            textR.removeFromRight (10.0f);
        }
        g.setColour (isHighlighted && ! danger && textColour == nullptr ? Colours::white : ink);
        g.setFont (FontOptions (UI::fs (13.5f)));
        g.drawFittedText (text, textR.toNearestInt(), Justification::centredLeft, 1, 0.9f);
    }

    // tooltips: a rounded card - a title line (the words before ": ", with the key in a small chip) and the
    // explanation under it in a quieter colour. (MaxTooltipWindow makes the window see-through, so the card is round)
    struct TipParts { String title, body, key; };
    static TipParts splitTip (const String& tip)
    {
        TipParts t; auto s = tip.trim();
        if (s.endsWithChar (')'))                                         // "... (Ctrl+A)" -> a key chip
        {
            auto open = s.lastIndexOfChar ('(');
            auto inner = s.substring (open + 1, s.length() - 1).trim();
            if (open > 0 && inner.length() <= 14 && ! inner.containsChar (' ')
                && (inner.containsChar ('+') || (inner.length() <= 3 && inner == inner.toUpperCase()) || inner.getLastCharacter() > 0x2000 || (int) inner[0] > 0x2000))
            { t.key = inner; s = s.substring (0, open).trim(); }
        }
        auto colon = s.indexOf (": ");
        if (colon > 0 && colon <= 48) { t.title = s.substring (0, colon); t.body = s.substring (colon + 2).trim(); }
        else t.title = s;
        // a long tip without a title: all of it wraps as the text (nothing is cut to one line)
        if (t.body.isEmpty() && GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f)), t.title) > tipWidth - 22 - (t.key.isNotEmpty() ? 50 : 0))
        { t.body = t.title; t.title = {}; }
        if (t.body.isNotEmpty()) t.body = t.body.substring (0, 1).toUpperCase() + t.body.substring (1);
        return t;
    }
    static constexpr int tipMargin = 6, tipWidth = 300;
    static TextLayout tipBodyLayout (const String& body, float width)
    {
        AttributedString a; a.append (body, FontOptions (UI::fs (12.0f)), Colours::white); a.setLineSpacing (2.0f);
        TextLayout l; l.createLayout (a, width); return l;
    }
    void drawTooltip (Graphics& g, const String& text, int w, int h) override
    {
        const bool see = Desktop::canUseSemiTransparentWindows();
        const float m = see ? (float) tipMargin : 0.0f;
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (m);
        const bool dark = P().bg0.getPerceivedBrightness() < 0.5f;
        const bool glass = see && Glass::enabled();                         // blurred backdrop: a dark tint, light text
        const auto card = glass ? Colour (0xff242424).withAlpha (0.45f) : dark ? Colour (0xff242424) : Colour (0xfffbfbfc);
        const auto ink = (dark || glass) ? Colour (0xfff2f3f5) : Colour (0xff1d1e22);
        const auto quiet = ink.withAlpha (0.62f);
        if (see)
        {
           #if ! JUCE_MAC                                                  // (the Mac gives the round card its own shadow)
            for (int i = 0; i < 3; ++i)                                     // a soft shadow (the window is see-through)
            { g.setColour (Colours::black.withAlpha (dark ? 0.10f : 0.05f)); g.fillRoundedRectangle (r.expanded ((float) (3 - i)).translated (0, 1.5f), 9.0f + (float) (3 - i)); }
           #endif
            g.setColour (card); g.fillRoundedRectangle (r, 8.0f);
            g.setColour ((dark || glass) ? Colours::white.withAlpha (0.10f) : Colours::black.withAlpha (0.10f)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        }
        else
        {
            g.fillAll (card);
            g.setColour (dark ? Colours::white.withAlpha (0.12f) : Colours::black.withAlpha (0.12f)); g.drawRect (r, 1.0f);
        }
        auto t = splitTip (text);
        auto in = r.reduced (11.0f, 7.0f);
        const bool hasTitle = t.title.isNotEmpty() || t.key.isNotEmpty();
        auto titleRow = hasTitle ? in.removeFromTop (18.0f) : Rectangle<float>();
        if (t.key.isNotEmpty())
        {
            auto f = FontOptions (UI::fs (11.0f));
            auto kw = (float) GlyphArrangement::getStringWidthInt (f, t.key) + 12.0f;
            auto chip = titleRow.removeFromRight (kw).withSizeKeepingCentre (kw, 16.0f);
            g.setColour (ink.withAlpha (0.10f)); g.fillRoundedRectangle (chip, 4.0f);
            g.setColour (ink.withAlpha (0.75f)); g.setFont (f); g.drawText (t.key, chip, Justification::centred, false);
            titleRow.removeFromRight (8.0f);
        }
        g.setColour (ink); g.setFont (FontOptions (UI::fs (12.5f), t.body.isNotEmpty() ? Font::bold : Font::plain));
        g.drawFittedText (t.title, titleRow.toNearestInt(), Justification::centredLeft, 1, 0.85f);
        if (t.body.isNotEmpty())
        {
            if (hasTitle) in.removeFromTop (3.0f);
            AttributedString a; a.append (t.body, FontOptions (UI::fs (12.0f)), hasTitle ? quiet : ink.withAlpha (0.9f)); a.setLineSpacing (2.0f);
            TextLayout l; l.createLayout (a, in.getWidth()); l.draw (g, in);
        }
    }
    // a see-through tooltip draws its own round shadow: no square DropShadower box around it
    std::unique_ptr<DropShadower> createDropShadowerForComponent (Component& c) override
    {
        if (dynamic_cast<TooltipWindow*> (&c) != nullptr && ! c.isOpaque()) return nullptr;
        return LookAndFeel_V4::createDropShadowerForComponent (c);
    }
    Rectangle<int> getTooltipBounds (const String& tipText, Point<int> screenPos, Rectangle<int> parentArea) override
    {
        const int m = Desktop::canUseSemiTransparentWindows() ? tipMargin : 0;
        auto t = splitTip (tipText);
        auto titleW = GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f), Font::bold), t.title)
                      + (t.key.isNotEmpty() ? GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f)), t.key) + 20 : 0);
        const bool hasTitle = t.title.isNotEmpty() || t.key.isNotEmpty();
        int innerW = hasTitle ? jmin (tipWidth - 22, jmax (titleW + 2, 60)) : 40;
        int h = 7 + (hasTitle ? 18 : 0) + 7;
        if (t.body.isNotEmpty())
        {
            auto bodyW = GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f)), t.body);
            innerW = jmin (tipWidth - 22, jmax (innerW, bodyW + 2));
            h += (hasTitle ? 3 : 0) + (int) std::ceil (tipBodyLayout (t.body, (float) innerW).getHeight());
        }
        const int w = innerW + 22 + 2 * m; h += 2 * m;
        return Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 8) : screenPos.x + 18,
                               screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 2) : screenPos.y + 4, w, h).constrainedWithin (parentArea);
    }

    // check boxes and radio choices: rounded, the accent when on (a radio group gets round marks)
    void drawTickBox (Graphics& g, Component& c, float x, float y, float w, float h, bool ticked, bool isEnabled, bool over, bool) override
    {
        auto r = Rectangle<float> (x, y, w, h).reduced (1.0f);
        const bool radio = dynamic_cast<Button*> (&c) != nullptr && static_cast<Button&> (c).getRadioGroupId() != 0;
        const auto acc = P().accent;
        if (radio)
        {
            g.setColour (ticked ? acc : Colours::white.withAlpha (over ? 0.14f : 0.08f)); g.fillEllipse (r);
            if (! ticked) { g.setColour (Colours::white.withAlpha (0.22f)); g.drawEllipse (r.reduced (0.5f), 1.0f); }
            if (ticked) { g.setColour (Colours::white); g.fillEllipse (r.withSizeKeepingCentre (r.getWidth() * 0.4f, r.getHeight() * 0.4f)); }
        }
        else
        {
            g.setColour (ticked ? acc : Colours::white.withAlpha (over ? 0.14f : 0.08f)); g.fillRoundedRectangle (r, 4.0f);
            if (! ticked) { g.setColour (Colours::white.withAlpha (0.22f)); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f); }
            if (ticked)
            {
                Path tk; auto c2 = r.getCentre(); const float u = r.getWidth() / 14.0f;
                tk.startNewSubPath (c2.x - 3.5f * u, c2.y); tk.lineTo (c2.x - 1.0f * u, c2.y + 2.6f * u); tk.lineTo (c2.x + 3.8f * u, c2.y - 3.0f * u);
                g.setColour (Colours::white); g.strokePath (tk, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            }
        }
        if (! isEnabled) { g.setColour (P().bg1.withAlpha (0.5f)); g.fillRoundedRectangle (r, 4.0f); }
        focusFrame (g, c, r.expanded (1.5f), 5.0f);
    }
    void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool down) override
    {
        const float box = jmin (18.0f, (float) b.getHeight() - 6.0f);
        drawTickBox (g, b, 2.0f, (b.getHeight() - box) * 0.5f, box, box, b.getToggleState(), b.isEnabled(), over, down);
        g.setColour (b.findColour (ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.setFont (FontOptions (UI::fs (13.0f)));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) box + 12).withTrimmedRight (2), Justification::centredLeft, 2);
    }

    // drop-down fields: a rounded field and a chevron
    void drawComboBox (Graphics& g, int w, int h, bool down, int, int, int, int, ComboBox& box) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        const bool over = box.isMouseOver (true);
        g.setColour (box.findColour (ComboBox::backgroundColourId).brighter (over || down ? 0.08f : 0.0f)); g.fillRoundedRectangle (r, jmin (7.0f, h * 0.3f));
        // (2026-12-22) no frame; the small up / down arrows of a value to choose
        auto c = Point<float> ((float) w - 11.0f, h * 0.5f);
        Path ch; ch.startNewSubPath (c.x - 3.0f, c.y - 2.0f); ch.lineTo (c.x, c.y - 5.0f); ch.lineTo (c.x + 3.0f, c.y - 2.0f);
        ch.startNewSubPath (c.x - 3.0f, c.y + 2.0f); ch.lineTo (c.x, c.y + 5.0f); ch.lineTo (c.x + 3.0f, c.y + 2.0f);
        g.setColour (box.findColour (ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
        g.strokePath (ch, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void drawProgressBar (Graphics& g, ProgressBar& bar, int w, int h, double progress, const String& text) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h);
        g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r, h * 0.5f);
        if (progress >= 0.0 && progress <= 1.0) { g.setColour (P().accent); g.fillRoundedRectangle (r.withWidth (jmax ((float) h, (float) (w * progress))), h * 0.5f); }
        if (text.isNotEmpty()) { g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold)); g.drawText (text, r, Justification::centred); }
        juce::ignoreUnused (bar);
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
        if (front)       { g.setColour (P().neutralOn); g.fillRoundedRectangle (r, 6.0f); }      // (design-16)
        else if (over)   { g.setColour (P().bg3);    g.fillRoundedRectangle (r, 6.0f); }
        g.setColour (front ? P().onNeutral() : P().text2);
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
// One pulse for all panels (user 2026-12-23 05:52: "it does not work freely"). Every panel looked at the project on its own clock
// (60, 30, 15, 10, 8, 6 times a second), so after one action the parts of the window followed one after another (measured: a mute by
// key showed in the header after 27 ms, in the inspector after 61 - 95 ms). Now a change of the project, the selection or the view
// calls all of them in the same round, before the next frame is drawn; their own clocks stay for what moves by itself.
struct UiPulse : public ChangeListener, private Timer, private AsyncUpdater, private ValueTree::Listener
{
    struct Follower
    {
        explicit Follower (Timer& t) : timer (t) { list().push_back (&timer); }
        ~Follower() { auto& l = list(); l.erase (std::remove (l.begin(), l.end(), &timer), l.end()); }
        Timer& timer;
        JUCE_DECLARE_NON_COPYABLE (Follower)
    };

    static UiPulse& get() { static UiPulse p; return p; }
    static void poke()    { if (MessageManager::existsAndIsCurrentThread()) get().triggerAsyncUpdate(); }

    // the project whose changes are followed (a ValueTree keeps itself alive)
    void follow (const ValueTree& editState)
    {
        if (tree.isValid()) tree.removeListener (this);
        tree = editState;
        if (tree.isValid()) tree.addListener (this);
    }
    void stop() { cancelPendingUpdate(); stopTimer(); follow ({}); }
    void changeListenerCallback (ChangeBroadcaster*) override { poke(); }      // (the selection, the transport)
    int rounds = 0;                             // (tests)

private:
    static std::vector<Timer*>& list() { static std::vector<Timer*> l; return l; }
    ValueTree tree;
    double last = 0;

    void handleAsyncUpdate() override
    {
        // at most once a frame (a fader drag changes the project hundreds of times a second)
        const double now = Time::getMillisecondCounterHiRes(), wait = 14.0 - (now - last);
        if (wait > 0.5) { if (! isTimerRunning()) startTimer (jmax (1, roundToInt (wait))); return; }
        stopTimer();
        last = now; ++rounds;
        const auto copy = list();
        for (auto* t : copy)
            if (std::find (list().begin(), list().end(), t) != list().end() && t->isTimerRunning()) t->timerCallback();     // (a hidden panel's clock stands: not called)
    }
    void timerCallback() override { stopTimer(); handleAsyncUpdate(); }

    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    {
        static const Identifier position ("position"), plugin ("PLUGIN"), enabled ("enabled"), process ("process"), name ("name");
        if (i == position) return;                              // (the playhead: it moves by itself while playing)
        // (2026-12-23, measured) an automated value writes itself here at every step while playing: the pulse ran without a stop and
        // the window's work grew from 18 to 33 %. Faders and knobs follow their values on their own clocks; only the switches count
        if (v.hasType (plugin) && i != enabled && i != process && i != name) return;
        poke();
    }
    void valueTreeChildAdded (ValueTree&, ValueTree&) override        { poke(); }
    void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { poke(); }
    void valueTreeChildOrderChanged (ValueTree&, int, int) override   { poke(); }
    void valueTreeParentChanged (ValueTree&) override {}
};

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

    // Typed values everywhere (fader, send, pan...): "-6", "6" or "=-6" = set to, "+3" = up by 3, "--3" = down by 3, "-inf" = off.
    // (2026-12-24: "-6" was a change by -6 while the box said it sets; Return without typing doubled the level)
    // Returns the new value, or nothing when the text was not a number.
    inline std::optional<double> parseValueEdit (String t, double current, double lo, double hi)
    {
        t = t.trim().replace (",", ".").removeCharacters (" dBdbLR%");
        if (t.isEmpty()) return {};
        if (t.containsIgnoreCase ("inf")) return lo;
        bool absolute = t.startsWithChar ('=');
        if (absolute) t = t.substring (1);
        bool relative = ! absolute && (t.startsWithChar ('+') || t.startsWith ("--"));
        if (relative) t = t.substring (1);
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
        // (user 2026-12-26 03:52) the one main button of a dialog (Create, Apply, Add, Save) is blue, as Render is
        bool main = false;
        Colour onColour;         // (2026-12-26, design-16) not set: the neutral grey of a chosen button, in the theme's own tone
        bool useAccentWhenOn = true;
        bool dimWhenOff = false; // Power: no lit box when on (that is the normal state), a faint sign when off
        bool quiet = false;      // off: no box of its own (it sits in a group the parent paints)
        bool blinkWhenOn = false;   // Solo: while on it pulses (bright / dim, every button in step), so a forgotten solo is seen

        void buttonStateChanged() override { hover.set (isOver()); TextButton::buttonStateChanged(); }

        // the phase every blinking button shares: 0.55 s bright, 0.45 s dim
        static bool blinkBright() { return Time::getMillisecondCounter() % 1000 < 550; }

        void paintButton (Graphics& g, bool over, bool down) override
        {
            blink.check();
            const bool faded = ! isEnabled() && getAlpha() > 0.99f;        // (2026-12-26, app5-15) a button that is off looks off
            if (faded) g.beginTransparencyLayer (0.45f);
            const ScopeGuard endFade { [&] { if (faded) g.endTransparencyLayer(); } };
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool dim = dimWhenOff && ! getToggleState();
            auto on = getToggleState() && ! dimWhenOff;
            Colour bg = on ? (onColour.isTransparent() ? P().neutralOn : onColour) : P().bg3;
            if (main && isEnabled()) { bg = P().accent; on = true; }
            if (on && blinkWhenOn && ! blinkBright()) bg = bg.interpolatedWith (P().bg3, 0.6f);
            if (quiet && ! on)
            {
                if (over || down) { g.setColour (Colours::white.withAlpha (down ? 0.16f : 0.09f)); g.fillRoundedRectangle (r.reduced (1.0f), 4.0f); }
            }
            else
            {
                bg = bg.interpolatedWith (bg.brighter (0.10f), hover.value);
                if (down) bg = bg.brighter (0.15f);
                g.setColour (bg);
                g.fillRoundedRectangle (r, 5.0f);        // (design-26: the corners of TextButton)
            }
            if (TabFocus::has (*this)) { g.setColour (P().accent2); g.drawRoundedRectangle (r.reduced (0.75f), 5.0f, 1.5f); }      // (design-42)
            g.setColour (on ? (bg.getPerceivedBrightness() > 0.6f ? Colour (0xff111111) : Colours::white) : dim ? P().text3.withAlpha (0.6f) : (quiet ? P().text.withAlpha (0.85f) : P().text));
            auto size = jmin (13.0f, (float) getHeight() * 0.62f);
            auto avail = (float) getWidth() - 2.0f;
            while (size > 6.5f && GlyphArrangement::getStringWidth (font (size, true), getButtonText()) > avail) size -= 0.5f;
            g.setFont (font (size, true));
            g.drawText (getButtonText(), getLocalBounds(), Justification::centred);
        }
    private:
        Glide hover { *this };
        // repaints at the blink's edges, only while it is on (no timer at all for the other buttons)
        struct Blink : private Timer
        {
            Blink (FlatButton& b) : owner (b) {}
            void check() { const bool want = owner.blinkWhenOn && owner.getToggleState() && owner.isShowing(); if (want != isTimerRunning()) { if (want) startTimer (50); else stopTimer(); } }
            FlatButton& owner;
            bool last = true;
            void timerCallback() override
            {
                if (! (owner.blinkWhenOn && owner.getToggleState())) { stopTimer(); owner.repaint(); return; }
                const bool now = FlatButton::blinkBright();
                if (now != last) { last = now; owner.repaint(); }
            }
        } blink { *this };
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
            // (2026-11-14, review D13) a settings file that does not read (cut short, damaged) is kept aside before it
            // would be overwritten with the defaults - the user's settings can be put back from that copy
            {
                const auto f = o.getDefaultFile();
                if (f.existsAsFile() && f.getSize() > 0 && parseXML (f) == nullptr)
                    f.copyFileTo (f.getSiblingFile (f.getFileNameWithoutExtension() + " (damaged " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M") + ")" + f.getFileExtension()));
            }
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

// The playhead (user 2026-12-22 13:14): a white hairline with a dark edge on both sides, so it reads on any clip, and a
// grey handle in the ruler that points at it. The arrange, its ruler and the piano roll draw the same one.
namespace PlayheadLook
{
    // a 1 px line stands on whole screen pixels: between two of them it is smeared over both, wider and paler
    inline float snap (Graphics& g, float x)
    {
        const float s = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        return std::round (x * s) / s;
    }
    inline void line (Graphics& g, float x, float top, float height)
    {
        x = snap (g, x);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (x - 1.0f, top, 3.0f, height);
        g.setColour (Colours::white); g.fillRect (x, top, 1.0f, height);
    }
    // the point of the handle at (x, bottom)
    inline void handle (Graphics& g, float x, float bottom)
    {
        const float w = 6.5f, h = 14.0f, shoulder = 6.0f;
        Path p;
        p.startNewSubPath (x - w, bottom - h); p.lineTo (x + w, bottom - h); p.lineTo (x + w, bottom - shoulder);
        p.lineTo (x, bottom); p.lineTo (x - w, bottom - shoulder); p.closeSubPath();
        p = p.createPathWithRoundedCorners (2.0f);
        g.setColour (Colours::black.withAlpha (0.65f)); g.strokePath (p, PathStrokeType (2.5f));
        g.setColour (Colour (0xff727272)); g.fillPath (p);
        g.setColour (Colour (0xff9a9a9a)); g.strokePath (p, PathStrokeType (1.0f));
    }
}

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
    // every instrument track (e-piano, synth, 808 ...) is the same green (user 2026-12-22 13:14)
    inline Colour instrument() { return wide (8, 1); }

    // the category of a sound (the AI classifier's kinds, track icons, or words in a track's name)
    inline String categoryOf (const String& kindOrName, const String& icon = {})
    {
        auto s = (kindOrName + " " + icon).toLowerCase();
        // a short word counts only at the start of a word ("rap" is not in "trap", "tom" not in "bottom", "hat" not in "what")
        auto has = [&s] (std::initializer_list<const char*> w)
        {
            for (auto x : w)
            {
                const String word (x);
                if (word.length() > 4) { if (s.contains (word)) return true; continue; }
                for (int at = s.indexOf (word); at >= 0; at = s.indexOf (at + 1, word))
                    if (at == 0 || ! CharacterFunctions::isLetter (s[at - 1])) return true;
            }
            return false;
        };
        if (has ({ "backing", "bvox", "bgv", "harmony", "choir", "adlib", "ad-lib" })) return "backing";
        if (has ({ "vocal", "vox", "voice", "lead v", "rap", "sing", "acapella" })) return "vocals";
        if (has ({ "808", "bass", "sub" })) return "bass";
        if (has ({ "hat", "hihat", "hi-hat", "openhat", "perc", "shaker", "tamb", "conga", "bongo", "ride", "crash", "cymbal" })) return "perc";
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
    // Settings > Appearance > "New track colour"; 4 (the default since 2026-12-22 19:30, "different colours lie mixed in ours"):
    // calm - what plays notes is green, audio is blue, effects and buses grey
    inline int mode() { return Settings::get().getIntValue ("colour.newTrack", 4); }
    inline Colour forCategory (const String& cat)
    {
        if (mode() == 4) return cat == "fx" ? named ("Slate") : cat == "drums" || cat == "perc" ? instrument() : named ("Blue");
        static const std::map<String, String> m { { "drums", "Crimson" }, { "perc", "Teal" }, { "bass", "Violet" }, { "vocals", "Pink" },
                                                  { "backing", "Magenta" }, { "keys", "Blue" }, { "synth", "Cyan" }, { "pad", "Teal" },
                                                  { "guitar", "Green" }, { "strings", "Lime" }, { "brass", "Orange" }, { "fx", "Slate" } };
        auto it = m.find (cat);
        return named (it != m.end() ? it->second : String ("Steel"));
    }

    // the colour of a new track, by Settings > Appearance > "New track colour":
    // 0 by type (unknown = Steel), 1 cycle the palette in a calm fixed order, 2 one colour, 3 none (Graphite)
    inline Colour forNewTrack (const String& kindOrName, int existingTracks, const String& icon = {})
    {
        switch (mode())
        {
            case 1:
            {
                static const char* calm[] = { "Blue", "Teal", "Green", "Orange", "Crimson", "Pink", "Violet", "Indigo", "Cyan", "Lime", "Magenta" };
                return named (calm[(size_t) jmax (0, existingTracks) % 11]);
            }
            case 2: return swatches()[jlimit (0, 15, Settings::get().getIntValue ("colour.single", 7))];
            case 3: return named ("Graphite");
            case 4: return forCategory (categoryOf (kindOrName, icon));
            default:
            {
                auto cat = categoryOf (kindOrName, icon);
                if (cat.isNotEmpty()) return forCategory (cat);
                // not recognised: a random deep colour - the bottom row of the track colour panel (16 hues, rich and dark)
                static int last = -1;                    // (two unknown tracks in a row never get the same one)
                int i;
                do i = Random::getSystemRandom().nextInt (16); while (i == last);
                last = i;
                return wide (i * 3 / 2, 2);
            }
        }
    }
    // a new track that plays an instrument: "By type" gives them all the one green, the other choices as for any track
    inline Colour forNewInstrument (const String& name, int existingTracks)
    {
        return mode() == 0 || mode() == 4 ? instrument() : forNewTrack (name, existingTracks);
    }
    // a folder / group track: a darker version of its colour
    inline Colour forFolder (Colour c) { return c.withMultipliedBrightness (0.72f); }
}

// meter behaviour (Settings > Mixing > Meters), read by every meter on its timer
struct MeterPrefs
{
    static inline std::atomic<int> holdIndex { 2 };     // off / 1 s / 1.5 s / 3 s / until clicked
    static inline std::atomic<int> fallIndex { 1 };     // (old 3-step setting, kept for old settings files)
    // (302) fall-off in dB per second, the same at any redraw rate: tracks and the master separately
    // (a slow, IEC-type master next to faster track meters)
    static inline const float fallRates[] = { 6.3f, 11.8f, 20.0f, 30.0f, 50.0f, 72.0f, 120.0f };
    static StringArray fallChoices() { return { "6.3 dB/s", "11.8 dB/s (IEC type I)", "20 dB/s", "30 dB/s", "50 dB/s", "72 dB/s", "120 dB/s (fast)" }; }
    static inline std::atomic<int> trackFall { 5 };     // 72 dB/s: what the old "Normal" did (2.4 dB a frame at 30 Hz)
    static inline std::atomic<int> masterFall { 1 };    // 11.8 dB/s
};

// the palette (old callers index it; new tracks use TrackPalette::forNewTrack)
inline Array<Colour> trackColours() { return TrackPalette::swatches(); }

// the tooltip window, see-through so the card has round corners and its own shadow (TooltipWindow makes itself opaque)
struct MaxTooltipWindow : public juce::TooltipWindow
{
    MaxTooltipWindow (int delayMs) : juce::TooltipWindow (nullptr, delayMs)
    {
        if (juce::Desktop::canUseSemiTransparentWindows()) setOpaque (false);
        // (TODO 370) every tip gets a new native window; the blur goes under it as soon as it exists
        poll.owner = this;
       #if JUCE_MAC
        poll.startTimerHz (20);
       #endif
    }
private:
    struct Poll : juce::Timer
    {
        MaxTooltipWindow* owner = nullptr;
        void timerCallback() override { if (owner != nullptr && owner->isVisible()) Glass::attachPane (*owner, (float) MaxLookAndFeel::tipMargin, 8.0f); }
    } poll;
};

// (review part 2, 2026-12-22) a window's saved place, used only while enough of it is on a screen that is there now (a second screen
// unplugged, a smaller one): its title bar can be caught; never larger than that screen
inline bool placeOnScreen (juce::Rectangle<int>& r)
{
    for (auto& d : juce::Desktop::getInstance().getDisplays().displays)
    {
        const auto area = d.userBounds.toNearestInt();
        const auto top = r.withHeight (30).getIntersection (area);
        if (top.getWidth() < 80 || top.getHeight() < 20) continue;
        r = r.withSize (juce::jmin (r.getWidth(), area.getWidth()), juce::jmin (r.getHeight(), area.getHeight())).constrainedWithin (area);
        return true;
    }
    return false;
}

// the external audio editors chosen in the settings (1 = primary, 2 = second): their names for buttons and menus
namespace ExternalEditors
{
    inline juce::File app (int which) { return juce::File (Settings::get().getValue (which == 0 ? "externalEditor1" : "externalEditor2")); }
    inline juce::String name (int which)                      // "iZotope RX 11 Audio Editor" (empty: none chosen yet)
    {
        // (asked by timers and menus: looked at again at most every 2 s - the app may sit on a slow / unmounted disk)
        struct Cache { juce::String path, name; juce::uint32 at = 0; bool valid = false; };
        static Cache cache[2];
        auto& c = cache[which == 0 ? 0 : 1];
        auto path = Settings::get().getValue (which == 0 ? "externalEditor1" : "externalEditor2");
        auto now = juce::Time::getMillisecondCounter();
        if (! c.valid || path != c.path || now - c.at > 2000)
        {
            juce::File f (path);
            c.path = path; c.at = now; c.valid = true;
            c.name = path.isNotEmpty() && f.exists() ? f.getFileNameWithoutExtension() : juce::String();
        }
        return c.name;
    }
    inline juce::String shortName (int which)                 // for a toolbar button: "RX 11 Audio Editor"
    {
        auto n = name (which);
        for (auto v : { "iZotope ", "Adobe ", "Steinberg ", "Sony ", "MAGIX ", "Acon Digital " })
            if (n.startsWithIgnoreCase (v) && n.length() > (int) strlen (v) + 2) { n = n.substring ((int) strlen (v)); break; }
        return n.length() > 24 ? n.substring (0, 23).trimEnd() + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")) : n;
    }
}


//==============================================================================
// Splitting while it plays: a split changes nothing that is heard, but every edit rebuilds the playback graph, and the
// new graph's readers and time-stretchers start from cold - a click every time (a full jump in stretch mode, whole
// silent blocks on a busy project). So the rebuild is held back while the transport runs, until the next edit that
// is not a split (that one must be heard at once), a stop, or 30 s. The old graph keeps playing the same audio.
namespace SplitHold
{
    struct Hold : private juce::Timer, private juce::ValueTree::Listener
    {
        Hold (te::Edit& e) : edit (e), tree (e.state), inhibitor (std::make_unique<te::TransportControl::ReallocationInhibitor> (e.getTransport()))
        {
            started = juce::Time::getMillisecondCounterHiRes();
            startTimer (100);
            juce::MessageManager::callAsync ([w = juce::WeakReference<Hold> (this)] { if (w != nullptr) { w->armed = true; w->tree.addListener (w.get()); } });
        }
        ~Hold() override { tree.removeListener (this); }
        void touch() { armed = false; tree.removeListener (this);
                       juce::MessageManager::callAsync ([w = juce::WeakReference<Hold> (this)] { if (w != nullptr) { w->armed = true; w->tree.addListener (w.get()); } }); }
        void release() { stopTimer(); tree.removeListener (this); inhibitor.reset(); }   // (the engine rebuilds now if anything changed)
        bool active() const { return inhibitor != nullptr; }

        te::Edit& edit;
        juce::ValueTree tree;
        std::unique_ptr<te::TransportControl::ReallocationInhibitor> inhibitor;
        double started = 0;
        bool armed = false;

    private:
        void timerCallback() override
        {
            if (! edit.getTransport().isPlaying() || juce::Time::getMillisecondCounterHiRes() - started > 30000.0) release();
        }
        // only a change to what is heard counts: tracks (clips, plugins, automation), tempo, the master's plugins -
        // not the transport, the view or the selection, which change all the time while it plays
        bool audible (juce::ValueTree v) const
        {
            while (v.isValid() && v.getParent() != tree) v = v.getParent();
            if (! v.isValid()) return false;
            const auto t = v.getType().toString();
            return t.endsWith ("TRACK") || t == "TEMPOSEQUENCE" || t == "MASTERPLUGINS" || t == "MASTERVOLUME" || t == "RACKS";
        }
        void changed (const juce::ValueTree& v) { if (armed && audible (v)) release(); }
        void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id) override { if (id != te::IDs::lastSignificantChange) changed (v); }
        void valueTreeChildAdded (juce::ValueTree& p, juce::ValueTree&) override { changed (p); }
        void valueTreeChildRemoved (juce::ValueTree& p, juce::ValueTree&, int) override { changed (p); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override {}     // (the engine sorts the clips after a split)
        JUCE_DECLARE_WEAK_REFERENCEABLE (Hold)
    };

    inline std::unique_ptr<Hold>& current() { static std::unique_ptr<Hold> h; return h; }

    // call before splitting (does nothing when stopped)
    inline void begin (te::Edit& e)
    {
        auto& h = current();
        if (! e.getTransport().isPlaying()) { h.reset(); return; }
        if (h != nullptr && h->active() && &h->edit == &e) { h->touch(); return; }
        h = std::make_unique<Hold> (e);
    }
    inline void end() { current().reset(); }     // (an edit closing)
}

// (302) a track hidden in the arrange / the mixer (Track Manager): it keeps playing, it is only not shown there
namespace TrackVis
{
    inline const Identifier hideArrange { "maxHideArrange" }, hideMixer { "maxHideMixer" };
    inline bool inArrange (const te::Track& t) { return ! (bool) t.state.getProperty (hideArrange, false); }
    inline bool inMixer   (const te::Track& t) { return ! (bool) t.state.getProperty (hideMixer, false); }
}

// (302) solo safe: Option-click a solo button - this track is never silenced by other tracks' solo (a reverb bus, a
// click track); its own solo button shows a ring. Kept on the track (te soloIsolate), apart from the automatic one the
// sends get (maxAutoIsolate).
namespace SoloSafe
{
    inline const Identifier manual { "maxSoloSafe" };
    inline bool is (const te::Track& t) { return (bool) t.state.getProperty (manual, false); }
    inline void toggle (te::Track& t)
    {
        auto* um = &t.edit.getUndoManager();
        um->beginNewTransaction ("Solo safe");
        const bool on = ! is (t);
        if (on) t.state.setProperty (manual, true, um); else t.state.removeProperty (manual, um);
        t.state.setProperty (te::IDs::soloIsolate, on, um);
        t.state.removeProperty ("maxAutoIsolate", um);
    }
    // a solo button was clicked: Option = solo safe, otherwise solo on / off
    inline void click (te::Track& t)
    {
        if (ModifierKeys::getCurrentModifiers().isAltDown()) toggle (t);
        else { TrackSwitch::solo (t, ! t.isSolo (false)); }     // (2026-12-26, session-33)
    }
}

// (303) record safe: Cmd-click (Ctrl-click on Windows) a track's R button - the track cannot be armed until it is
// clicked the same way again (a finished vocal is not recorded over by mistake). A dot under the R shows it.
namespace RecSafe
{
    inline const Identifier id { "maxRecSafe" };
    inline bool is (const te::Track& t) { return (bool) t.state.getProperty (id, false); }
    inline void toggle (te::Track& t)
    {
        auto* um = &t.edit.getUndoManager();
        um->beginNewTransaction ("Record safe");
        if (is (t)) t.state.removeProperty (id, um);
        else
        {
            t.state.setProperty (id, true, um);
            for (auto in : t.edit.getAllInputDevices())              // armed now: disarmed first
                if (in->isRecordingEnabled (t.itemID)) in->setRecordingEnabled (t.itemID, false);
        }
    }
    // an R button was clicked: true when it was the record-safe click (handled here) or the track is safe (nothing done)
    inline bool intercept (te::Track& t)
    {
        if (ModifierKeys::getCurrentModifiers().isCommandDown()) { toggle (t); return true; }
        return is (t);
    }
}
