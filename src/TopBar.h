#pragma once
#include <set>
#include <optional>
#include "Groove.h"
#include "TempoEdit.h"
#include "MaxAiGlyph.h"

//==============================================================================
// Which tempo a change of the project tempo (typed, dragged, tapped) goes to.
//  Tempo track hidden: the project tempo (or, when the song already has tempo changes, the part the playhead is in).
//  Tempo track shown (as in Logic): a tempo change from the beat the playhead is on - everything before keeps its
//  tempo. Clips stay where they are in time (audio, cuts, Flex markers do not move).
namespace TempoEdit
{
    inline bool trackShown = false;

    inline double bpmHere (te::Edit& e)
    {
        return e.tempoSequence.getTempoAt (e.getTransport().getPosition()).getBpm();
    }

    inline te::TempoSetting* target (te::Edit& e, te::TimePosition pos)
    {
        auto& ts = e.tempoSequence;
        if (! trackShown)
            return ts.getNumTempos() <= 1 ? ts.getTempo (0) : &ts.getTempoAt (pos);
        auto beat = std::floor (ts.toBeats (pos).inBeats() + 1.0e-6);
        auto& cur = ts.getTempoAt (te::BeatPosition::fromBeats (beat));
        if (std::abs (cur.getStartBeat().inBeats() - beat) < 0.01) return &cur;
        auto made = ts.insertTempo (te::BeatPosition::fromBeats (beat), cur.getBpm(), 1.0f);
        return made.get();
    }

    // audio stays exactly where it is in time (recordings, cuts, Flex / warp markers); MIDI parts stay on their
    // bars and beats, as their notes do
    inline void set (te::Edit& e, double bpm, te::TimePosition pos)
    {
        if (lockedByTake (e)) return;        // (app-1-16: before target() makes a tempo point)
        auto* t = target (e, pos);
        if (t == nullptr) return;
        TempoEdit::setBpm (e, *t, bpm);      // (review Q1: the one rule - see TempoEdit.h)
    }
    inline void set (te::Edit& e, double bpm) { set (e, bpm, e.getTransport().getPosition()); }
}

//==============================================================================
// Transport icon button
class IconButton : public Button
{
public:
    enum Kind { rewind, play, stop, record, loop, metronome, library, inspector, help, toolbar, smart, mixer, editors,
                forward, toStart, countIn, punch, lowLatency };
    IconButton (Kind k) : Button ("t"), kind (k) {}
    Colour onColour;
    std::function<void()> onRightClick;
    void buttonStateChanged() override { hover.set (isOver()); Button::buttonStateChanged(); }
    UI::Glide hover { *this };
    bool isMode() const { return kind == loop || kind == metronome || kind == countIn || kind == lowLatency; }     // (violet while on; the panel buttons are grey)

    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
        Button::mouseDown (e);
    }

    void paintButton (Graphics& g, bool over, bool down) override
    {
        const bool grey = ThemeManager::get().isLogicTheme();      // Studio Grey: light bar, dark symbols
        const bool logic = true;                                    // both themes: Logic Pro 13 grouped glass buttons
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        if (logic)
        {
            // Studio Grey (Logic Pro 13): the buttons sit together on one glass capsule the bar paints; a button
            // itself only shows a soft round light when it is on or under the mouse. Playing = a green disc,
            // recording = a red one
            auto disc = r.withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight()) - 2.0f, jmin (r.getWidth(), r.getHeight()) - 2.0f);
            const bool on = getToggleState();
            if (on && kind == play)        { g.setColour (Colour (0xff2fb24c)); g.fillEllipse (disc); }
            else if (on && kind == record) { g.setColour (Colour (0xffe0423b)); g.fillEllipse (disc); }
            else
            {
                if (on)   // switched on (cycle, metronome...): a quiet round shade, the symbol in its colour
                {
                    // (light theme: a blue shade, not grey on grey - the pale blue symbol on grey could hardly be seen)
                    g.setColour (isMode() ? P().mode : grey ? Colours::black.withAlpha (0.16f) : Colours::white.withAlpha (0.22f));
                    g.fillEllipse (disc);
                }
                if (hover.value > 0.01f || down)
                {
                    // under the mouse: a small Liquid Glass bead, faded in
                    g.beginTransparencyLayer (jlimit (0.0f, 1.0f, hover.value * (down ? 1.0f : 0.85f)));
                    UI::glass (g, disc, disc.getHeight() * 0.5f, grey ? Colour (0xffb8b8b8) : Colour (0xff4a4a4a), grey ? 0.7f : 0.9f, down);
                    g.endTransparencyLayer();
                }
            }
        }
        else
        {
            Colour bg = getToggleState() ? P().accent.withAlpha (0.25f) : P().bg3;
            bg = bg.interpolatedWith (bg.brighter (0.10f), hover.value);
            if (down) bg = bg.darker (0.1f);
            g.setColour (bg); g.fillRoundedRectangle (r, 6.0f);
            g.setColour (P().line2); g.drawRoundedRectangle (UI::crisp (r, 1.0f), 6.0f, 1.0f);
        }

        auto c = r.getCentre();
        auto ink = grey ? Colour (0xff262626) : Colour (0xffeaeaea);
        if (getToggleState()) ink = isMode() ? Colours::white : ink.contrasting (0.06f);
        if (logic && getToggleState() && (kind == play || kind == record)) ink = Colours::white;
        Path p;
        switch (kind)
        {
            case rewind:
                p.addTriangle (c.x - 1, c.y - 6, c.x - 1, c.y + 6, c.x - 8, c.y);
                p.addTriangle (c.x + 7, c.y - 6, c.x + 7, c.y + 6, c.x, c.y);
                break;
            case play:
                p.addTriangle (c.x - 5, c.y - 7, c.x - 5, c.y + 7, c.x + 7, c.y);
                if (! logic && ! getToggleState()) ink = P().green;
                if (getToggleState()) ink = logic ? Colours::white : P().green;
                break;
            case stop:      p.addRoundedRectangle (c.x - 6, c.y - 6, 12, 12, 2); break;
            case record:
                if (logic && getToggleState()) { p.addEllipse (c.x - 4.5f, c.y - 4.5f, 9, 9); ink = Colours::white; }
                else { p.addEllipse (c.x - 6.5f, c.y - 6.5f, 13, 13); ink = logic ? Colour (0xffe8463f) : P().red; }
                break;
            case loop:
            {
                Path q; q.addRoundedRectangle (c.x - 8, c.y - 5, 16, 10, 5);
                g.setColour (ink); g.strokePath (q, PathStrokeType (2.0f));
                p.addTriangle (c.x + 2, c.y - 8.5f, c.x + 2, c.y - 1.5f, c.x + 6, c.y - 5);
                break;
            }
            case metronome:
                p.addTriangle (c.x - 6, c.y + 7, c.x + 6, c.y + 7, c.x, c.y - 8);
                break;
            case forward:
                p.addTriangle (c.x + 1, c.y - 6, c.x + 1, c.y + 6, c.x + 8, c.y);
                p.addTriangle (c.x - 7, c.y - 6, c.x - 7, c.y + 6, c.x, c.y);
                break;
            case toStart:
                p.addRectangle (c.x - 7, c.y - 6, 2.2f, 12);
                p.addTriangle (c.x + 6, c.y - 6, c.x + 6, c.y + 6, c.x - 4, c.y);
                break;
            case countIn:
            {
                g.setColour (ink); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                g.drawText ("1234", r, Justification::centred);
                g.fillRect (c.x - 9, c.y + 7, 18.0f, 1.5f);
                return;
            }
            case lowLatency:   // a stopwatch with a lightning bolt
            {
                Path q; q.addEllipse (c.x - 7.5f, c.y - 6.0f, 15.0f, 15.0f);
                q.startNewSubPath (c.x - 2.0f, c.y - 9.0f); q.lineTo (c.x + 2.0f, c.y - 9.0f);
                g.setColour (ink); g.strokePath (q, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
                p.startNewSubPath (c.x + 1.5f, c.y - 4.5f); p.lineTo (c.x - 3.0f, c.y + 2.0f); p.lineTo (c.x + 0.2f, c.y + 2.0f);
                p.lineTo (c.x - 1.5f, c.y + 6.5f); p.lineTo (c.x + 3.5f, c.y - 0.5f); p.lineTo (c.x + 0.2f, c.y - 0.5f); p.closeSubPath();
                break;
            }
            case punch:
            {
                g.setColour (ink);
                Path q;
                q.startNewSubPath (c.x - 9, c.y); q.lineTo (c.x - 3, c.y);
                q.startNewSubPath (c.x + 9, c.y); q.lineTo (c.x + 3, c.y);
                g.strokePath (q, PathStrokeType (1.6f));
                p.addTriangle (c.x - 4, c.y - 3.5f, c.x - 4, c.y + 3.5f, c.x - 0.5f, c.y);
                p.addTriangle (c.x + 4, c.y - 3.5f, c.x + 4, c.y + 3.5f, c.x + 0.5f, c.y);
                g.fillRect (c.x - 0.5f, c.y - 7, 1.0f, 14.0f);
                if (getToggleState()) ink = P().red;
                break;
            }
            default:
                drawViewIcon (g, c, ink);
                return;
        }
        g.setColour (ink);
        g.fillPath (p);
    }

    Kind kind;

private:
    void drawViewIcon (Graphics& g, Point<float> c, Colour ink)
    {
        g.setColour (ink);
        PathStrokeType st (1.6f, PathStrokeType::curved, PathStrokeType::rounded);
        Path p;
        switch (kind)
        {
            case library:      // shelf of sounds
                p.addRoundedRectangle (c.x - 8, c.y - 7, 16, 14, 2.5f);
                g.strokePath (p, st);
                g.fillRect (c.x - 5, c.y - 4, 2.0f, 8.0f);
                g.fillRect (c.x - 1.5f, c.y - 4, 2.0f, 8.0f);
                g.fillRect (c.x + 2.5f, c.y - 2, 2.0f, 6.0f);
                break;
            case inspector:    // a window with its left side panel lit
            {
                p.addRoundedRectangle (c.x - 9, c.y - 7, 18, 14, 3.5f);
                g.strokePath (p, st);
                g.fillRoundedRectangle (c.x - 7, c.y - 5, 5.0f, 10.0f, 1.5f);
                g.setColour (ink.withAlpha (0.5f));
                for (int k = 0; k < 3; ++k) g.fillRoundedRectangle (c.x, c.y - 4 + k * 3.2f, 6.0f - k * 1.5f, 1.4f, 0.7f);
                break;
            }
            case help:
                p.addEllipse (c.x - 8, c.y - 8, 16, 16);
                g.strokePath (p, st);
                g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText ("?", Rectangle<float> (c.x - 8, c.y - 8, 16, 16), Justification::centred);
                break;
            case toolbar:      // a strip of tools: three rounded chips on a rail
            {
                p.addRoundedRectangle (c.x - 9, c.y - 4.5f, 18, 9, 4.5f);
                g.strokePath (p, st);
                for (int k = -1; k <= 1; ++k) g.fillEllipse (c.x + k * 5.0f - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
                break;
            }
            case smart:        // dial with ticks
            {
                p.addEllipse (c.x - 5, c.y - 5, 10, 10);
                for (int i = 0; i < 7; ++i)
                {
                    auto a = -2.4f + i * 0.8f;
                    p.startNewSubPath (c.x + 7.0f * std::sin (a), c.y - 7.0f * std::cos (a));
                    p.lineTo (c.x + 9.0f * std::sin (a), c.y - 9.0f * std::cos (a));
                }
                p.startNewSubPath (c.x, c.y); p.lineTo (c.x + 2.5f, c.y - 3.5f);
                g.strokePath (p, st);
                break;
            }
            case mixer:        // three faders
                for (int i = -1; i <= 1; ++i)
                {
                    auto x = c.x + i * 5.5f;
                    p.startNewSubPath (x, c.y - 8); p.lineTo (x, c.y + 8);
                    g.fillRoundedRectangle (x - 2.5f, c.y + (i == 0 ? 1.0f : i < 0 ? -4.0f : -1.0f), 5.0f, 3.0f, 1.0f);
                }
                g.strokePath (p, PathStrokeType (1.2f));
                break;
            case editors:      // pencil
                p.startNewSubPath (c.x - 7, c.y + 7); p.lineTo (c.x + 6, c.y - 6);
                g.strokePath (p, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
                g.fillEllipse (c.x - 8.5f, c.y + 5.5f, 3.0f, 3.0f);
                break;
            default: break;
        }
    }
};

//==============================================================================
// What the control bar and its display show (Customize Control Bar and Display)
namespace ControlBar
{
    struct Item { const char* id; const char* name; const char* group; bool def; };
    inline const std::vector<Item>& items()
    {
        static const std::vector<Item> v {
            { "views",    "View buttons (Inspector, Toolbar)",                       "Views",     true },
            { "toStart",  "Go to Beginning",                                         "Transport", true },
            { "rewind",   "Rewind / Forward (one bar)",                              "Transport", true },
            { "record",   "Record",                                                  "Transport", true },
            { "cycle",    "Cycle",                                                   "Modes",     true },
            { "click",    "Metronome",                                               "Modes",     true },
            { "countIn",  "Count-in",                                                "Modes",     true },
            { "punch",    "Autopunch",                                               "Modes",     false },
            { "lowLat",   "Low Latency (bypass plug-ins that delay the sound)",       "Modes",     true },
            { "lcd",      "Display",                                                 "Display",   true },
            { "dPos",     "Position (bars and time)",                                "Display",   true },
            { "dTempo",   "Tempo",                                                   "Display",   true },
            { "dSig",     "Time signature and groove",                               "Display",   true },
            { "dKey",     "Key",                                                     "Display",   true },
            { "dCycle",   "Cycle locators",                                          "Display",   true },
            { "dStatus",  "Status lights (Rec, Cycle, Click, Count-in, Punch)",      "Display",   true },
            { "cpu",      "CPU meter",                                               "Other",     true },
            { "library",  "Library button",                                          "Other",     true },
        };
        return v;
    }
    inline bool shown (const char* id)
    {
        for (auto& i : items()) if (String (i.id) == id) return Settings::get().getBoolValue (String ("cb.") + id, i.def);
        return true;
    }
    inline void set (const char* id, bool on) { Settings::get().setValue (String ("cb.") + id, on); }
    inline void applyDefaults()
    {
        auto saved = Settings::get().getValue ("cb.defaults");
        auto toks = StringArray::fromTokens (saved, ",", {});
        for (auto& i : items())
            set (i.id, saved.isEmpty() ? i.def : toks.contains (i.id));
    }
    inline void saveDefaults()
    {
        StringArray on;
        for (auto& i : items()) if (shown (i.id)) on.add (i.id);
        Settings::get().setValue ("cb.defaults", on.joinIntoString (","));
    }
}

//==============================================================================
// The LCD: big position (bars + clock), tempo (TAP on hover), signature / groove,
// key, cycle locators and status lights. Every part can be hidden (Customize).
class LCDDisplay : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    LCDDisplay (Project& p) : project (p)
    {
        startTimerHz (30);
        addChildComponent (tapButton);
        tapButton.onClick = [this] { tap(); };
    }

    std::function<void()> onKeyClicked;

    // (291) the width of a "0" in a font, worked out once per font (it was shaped again 3-4 times on every
    // drawing of the position, 30 times a second while playing)
    static float zeroWidth (const Font& f)
    {
        static std::map<String, float> cache;
        const auto key = f.getTypefaceName() + "|" + f.getTypefaceStyle() + "|" + String (f.getHeight(), 3) + "|" + String (f.getStyleFlags())
                         + "|" + String (f.getHorizontalScale(), 3) + "|" + String (f.getExtraKerningFactor(), 3);
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        if (cache.size() > 64) cache.clear();
        return cache[key] = GlyphArrangement::getStringWidth (f, "0");
    }

    // position display: 0 = bars + clock (both big), 1 = bars, 2 = clock
    static int posMode() { return Settings::get().getIntValue ("lcdPosMode", 0); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto r = getLocalBounds().toFloat();
        g.setColour (c.lcd); g.fillRoundedRectangle (r, 10.0f);             // (2026-12-22) flat: no glow, no glass rim
        if (ThemeManager::get().isLogicTheme())
        {
            g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
            // a glass rim: light along the top edge, fading down (Logic Pro 13)
            ColourGradient rim (Colours::white.withAlpha (0.20f), 0.0f, r.getY(), Colours::white.withAlpha (0.02f), 0.0f, r.getY() + r.getHeight() * 0.6f, false);
            g.setGradientFill (rim); g.drawRoundedRectangle (r.reduced (1.5f), 9.0f, 1.0f);
        }

        auto cells = getCells();
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto pos = tr.getPosition();
        auto& ts = e.tempoSequence;
        auto bb = ts.toBarsAndBeats (pos);
        auto frac = bb.getFractionalBeats().inBeats();
        auto sixteenth = (int) std::floor (frac * 4.0) + 1;
        auto ticks = (int) std::floor (std::fmod (frac * 4.0, 1.0) * 240.0) + 1;
        auto tempo = ts.getTempoAt (pos).getBpm();
        auto& sig = ts.getTimeSigAt (pos);
        auto text = c.lcdText, dim = c.lcdDim;

        // the beat indicator while playing
        if (c.animate && tr.isPlaying() && ! cells[0].isEmpty())
        {
            auto beat = (float) std::pow (1.0 - std::fmod (frac, 1.0), 3.0);
            auto downbeat = bb.getWholeBeats() == 0;
            auto pr = cells[0].toFloat().reduced (10.0f, 0.0f);
            auto bar = pr.removeFromBottom (3.0f).translated (0.0f, -3.0f);
            // a flat colour flash on each beat (no aura)
            g.setColour ((downbeat ? c.accent2 : c.accent).withAlpha (beat > 0.5f ? 1.0f : 0.25f));
            g.fillRoundedRectangle (bar, 1.5f);
        }

        // position
        if (! cells[0].isEmpty() && g.clipRegionIntersects (cells[0]))
        {
            auto cr = cells[0].reduced (8, 5);
            auto secs = pos.inSeconds();
            auto clock = String::formatted ("%02d:%02d:%02d.%03d", (int) secs / 3600, ((int) secs / 60) % 60, (int) secs % 60, (int) (std::fmod (secs, 1.0) * 1000.0));
            auto bars = String::formatted ("%d.%d.%d.%d", bb.bars + 1, bb.getWholeBeats() + 1, sixteenth, ticks);
            auto mode = posMode();
            // the system font (SF Pro on the Mac, like Logic's LCD); digits sit in fixed cells, so nothing jumps
            auto mono = [] (float h, bool bold) { return Font (FontOptions (UI::fs (h), bold ? Font::bold : Font::plain)); };
            // (each character in its own cell, never "..." - a digit a hair wider than its cell was cut to an ellipsis -
            //  and the font shrinks a little when the whole line would not fit the cell)
            auto drawFixed = [&] (const String& t, Rectangle<int> row, Font f, Colour col)
            {
                auto widthOf = [&t] (const Font& ff)
                {
                    auto cw = zeroWidth (ff) * 1.06f; float sum = 0;
                    for (auto ch : t) sum += CharacterFunctions::isDigit (ch) ? cw : cw * 0.55f;
                    return sum;
                };
                if (auto need = widthOf (f); need > (float) row.getWidth() && need > 0)
                    f = f.withHeight (f.getHeight() * jmax (0.6f, (float) row.getWidth() / need));
                auto charW = zeroWidth (f) * 1.06f;
                auto x = (float) row.getX();
                g.setFont (f); g.setColour (col);
                for (auto ch : t)
                {
                    const bool digit = CharacterFunctions::isDigit (ch);
                    auto w = digit ? charW : charW * 0.55f;
                    g.drawText (String::charToString (ch), Rectangle<float> (x - 2.0f, (float) row.getY(), w + 4.0f, (float) row.getHeight()), Justification::centred, false);
                    x += w;
                }
            };
            // bars . beats . division . ticks in fixed columns, so the numbers don't jump around
            auto drawBars = [&] (Rectangle<int> row, float h, Colour col)
            {
                // characters per field (2026-12-26, design-38: the bar's own number of digits, so it stands on the left edge of the
                // time below it; it moves only at bars 10, 100, 1000)
                const int cw[] = { String (bb.bars + 1).length(), 2, 2, 4 };
                const int vals[] = { bb.bars + 1, bb.getWholeBeats() + 1, sixteenth, ticks };
                auto f = mono (h, false);
                if (auto need = zeroWidth (f) * 15.0f; need > (float) row.getWidth())
                    f = f.withHeight (f.getHeight() * jmax (0.6f, (float) row.getWidth() / need));
                auto charW = zeroWidth (f);
                auto x = (float) row.getX();
                for (int i = 0; i < 4; ++i)
                {
                    auto w = charW * (float) cw[i];
                    g.setColour (col); g.setFont (f);
                    g.drawText (String (vals[i]), Rectangle<float> (x - 4.0f, (float) row.getY(), w + 4.0f, (float) row.getHeight()), Justification::centredRight, false);
                    x += w;
                    if (i < 3) { g.setColour (col.withAlpha (0.45f)); g.drawText (".", Rectangle<float> (x, (float) row.getY(), charW, (float) row.getHeight()), Justification::centred, false); x += charW; }
                }
            };
            if (mode == 0)
            {
                auto top = cr.removeFromTop (cr.getHeight() / 2 + 2);
                drawBars (top, 23.0f, tr.isRecording() ? c.red : text);
                drawFixed (clock, cr, mono (18.0f, false), text.withAlpha (0.85f));
            }
            else
            {
                auto bottom = cr.removeFromBottom (12);
                if (mode == 1) drawBars (cr, 29.0f, tr.isRecording() ? c.red : text);
                else drawFixed (clock, cr, mono (28.0f, false), tr.isRecording() ? c.red : text);
                drawFixed (mode == 1 ? clock : bars, bottom, mono (11.0f, false), dim);
            }
        }
        // tempo  (each cell is drawn only when it is in the part being drawn: playing, only the position moves)
        if (! cells[1].isEmpty() && g.clipRegionIntersects (cells[1]))
        {
            // whole tempos without decimals (140, not 140.00); 92.5 stays 92.5
            auto bpmText = [] (double b) { return std::abs (b - std::round (b)) < 0.005 ? String ((int) std::round (b)) : String (b, 2).trimCharactersAtEnd ("0"); };
            if (pendingBpm) drawCell (g, cells[1], bpmText (*pendingBpm), "Tap", c.accent2);
            else drawCell (g, cells[1], bpmText (tempo), tapVisible ? "" : "Tempo");
        }
        // signature + groove
        if (! cells[2].isEmpty() && g.clipRegionIntersects (cells[2]))
        {
            auto groove = Groove::current (e);
            auto gridTxt = getGrid ? "Grid " + gridName (getGrid()) : String ("/16");
            drawCell (g, cells[2], String (sig.numerator.get()) + "/" + String (sig.denominator.get()),
                      groove.isEmpty() ? gridTxt : gridTxt + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + groove.fromFirstOccurrenceOf ("MPC ", false, false).upToFirstOccurrenceOf (" ", false, false).substring (0, 8));
        }
        // key
        // follows key detection / clip menus (2026-12-26, ui-21: "-" while none is set, it said Cm or the last project's)
        auto keyName = project.getEdit().state.getProperty ("maxKey").toString();
        if (keyName.isEmpty()) keyName = "-";
        if (! cells[3].isEmpty() && g.clipRegionIntersects (cells[3])) drawCell (g, cells[3], keyName, "Key");
        // cycle locators (click toggles the cycle)
        if (! cells[4].isEmpty() && g.clipRegionIntersects (cells[4]))
        {
            auto lr = tr.getLoopRange();
            auto fmt = [&] (te::TimePosition t) { // (2026-12-26, design-38: it always ended in "1 1") rounded to the tick, so 1.1.3 is not shown as 1.1.2.240
                auto x = ts.toBarsAndBeats (te::TimePosition::fromSeconds (t.inSeconds() + 1.0e-6));
                const auto f = x.getFractionalBeats().inBeats() * 4.0;
                return String (x.bars + 1) + " " + String (x.getWholeBeats() + 1) + " " + String ((int) std::floor (f) + 1) + " " + String ((int) std::floor (std::fmod (f, 1.0) * 240.0) + 1); };
            auto on = tr.looping.get();
            auto cr = cells[4].reduced (8, 7);
            auto row = [&] (Rectangle<int> rr, const char* l, const String& v)
            {
                g.setColour (dim); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText (l, rr.removeFromLeft (12), Justification::centredLeft);
                g.setColour (on ? text : text.withAlpha (0.35f)); g.setFont (FontOptions (UI::fs (13.5f), Font::plain));
                g.drawFittedText (v, rr, Justification::centredLeft, 1, 0.75f);
            };
            row (cr.removeFromTop (cr.getHeight() / 2), "L", fmt (lr.getStart()));
            row (cr, "R", fmt (lr.getEnd()));
        }
        // status lights
        if (! cells[5].isEmpty() && g.clipRegionIntersects (cells[5]))
        {
            auto cr = cells[5].reduced (6, 6);
            struct Light { const char* t; bool on; Colour col; };
            Light lights[] = { { "Rec", tr.isRecording(), c.redText }, { "Cycle", tr.looping.get(), c.mode2 },
                               { "Click", e.clickTrackEnabled.get(), c.mode2 }, { "Count", e.getCountInMode() != te::Edit::CountIn::none, c.mode2 },
                               { "Punch", e.recordingPunchInOut.get(), c.redText }, { "Swing", Groove::current (e).isNotEmpty(), c.mode2 } };
            auto h = cr.getHeight() / 3, w = cr.getWidth() / 2;
            for (int i = 0; i < 6; ++i)
            {
                auto lr = Rectangle<int> (cr.getX() + (i % 2) * w, cr.getY() + (i / 2) * h, w, h).reduced (2, 1).toFloat();
                // no boxes: the word is lit when its mode is on, faint when it is not
                g.setColour (lights[i].on ? (lights[i].col == c.accent ? c.accent2 : lights[i].col) : dim.brighter (0.25f));      // (2026-12-26, design-28: was 2.5 : 1)
                g.setFont (FontOptions (UI::fs (10.0f)));
                g.drawText (lights[i].t, lr, Justification::centred);
            }
        }

        g.setColour (Colours::black.withAlpha (0.35f));
        for (int i = 1; i < cells.size(); ++i)
            if (! cells[i].isEmpty()) g.fillRect (cells[i].getX(), 9, 1, getHeight() - 18);
    }

    int preferredWidth() const
    {
        int w = 8;
        for (auto x : widths()) w += x;
        return w;
    }

    void resized() override
    {
        auto cells = getCells();
        tapButton.setBounds (cells[1].withSizeKeepingCentre (54, 14).withY (getHeight() - 18));
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto cells = getCells();
        bool overBpm = ! cells[1].isEmpty() && cells[1].contains (e.getPosition());
        if (overBpm != tapVisible) { tapVisible = overBpm; tapButton.setVisible (overBpm); repaint(); }
    }

    void mouseExit (const MouseEvent&) override
    {
        if (! tapButton.isMouseOver()) { tapVisible = false; tapButton.setVisible (false); repaint(); }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto cells = getCells();
        dragStartBpm = TempoEdit::bpmHere (project.getEdit());
        auto at = [&] (int i) { return ! cells[i].isEmpty() && cells[i].contains (e.getPosition()); };
        draggingBpm = at (1) && ! e.mods.isPopupMenu();
        dragTempo = nullptr;
        if (draggingBpm) project.getEdit().getUndoManager().beginNewTransaction ("Tempo");
        if (at (0) && e.mods.isPopupMenu()) { showPositionMenu(); return; }
        if (at (2)) showTimeSigMenu();
        if (at (3) && onKeyClicked) onKeyClicked();
        if (at (4) && onToggleCycle) onToggleCycle();          // (2026-12-26, commands-27: as the button; it makes a range when there is none)
        if (at (5) && onCustomize) onCustomize();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (! draggingBpm) return;
        auto bpm = jlimit (20.0, 300.0, dragStartBpm + FineDrag::up (e, 0.1f) * 0.5);
        // (2026-12-26, commands-12) one drag changes one tempo point, the one under the playhead when it began (playing, every
        // mouse move made a new point where the playhead was by then)
        auto& ed = project.getEdit();
        bpm = std::round (bpm * 100.0) / 100.0;
        if (dragTempo == nullptr)
        {
            if (std::abs (bpm - dragStartBpm) < 0.005 || TempoEdit::lockedByTake (ed)) return;
            dragTempo = TempoEdit::target (ed, ed.getTransport().getPosition());
        }
        if (dragTempo != nullptr && dragTempo->state.getParent().isValid()) TempoEdit::setBpm (ed, *dragTempo, bpm);
    }

    void mouseUp (const MouseEvent&) override { dragTempo = nullptr; draggingBpm = false; }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto cells = getCells();
        if (! cells[0].isEmpty() && cells[0].contains (e.getPosition())) { typePosition(); return; }
        if (cells[1].isEmpty() || ! cells[1].contains (e.getPosition())) return;
        auto* ed = new TextEditor();
        const String before (TempoEdit::bpmHere (project.getEdit()), 2);
        const auto where = project.getEdit().getTransport().getPosition();
        ed->setText (before);
        ed->setJustification (Justification::centred);
        ed->setBounds (cells[1].reduced (6, 8));
        addAndMakeVisible (ed);
        ed->grabKeyboardFocus();
        ed->selectAll();
        auto commit = [this, ed, before, where]
        {
            // (2026-12-26, app-8-9) "93,5" is 93.5; what is no tempo is said (Return and the lost focus both come here: once)
            const auto typed = ed->getText().trim().replaceCharacter (',', '.');
            auto v = typed.getDoubleValue();
            if (typed == before || typed.isEmpty() || ed->getProperties().contains ("done")) {}      // (nothing typed: nothing changed)
            else if (! typed.containsOnly ("0123456789.") || v < 20 || v > 300) { if (onStatus) onStatus ("\"" + ed->getText().trim() + "\" is no tempo from 20 to 300 BPM: it stays " + before); }
            else
                { project.getEdit().getUndoManager().beginNewTransaction ("Tempo"); TempoEdit::set (project.getEdit(), v, where); }
            ed->getProperties().set ("done", true);
            MessageManager::callAsync ([gone = Component::SafePointer<TextEditor> (ed)] { delete gone.getComponent(); });
        };
        ed->onReturnKey = commit;
        ed->onFocusLost = commit;
        ed->onEscapeKey = [ed] { ed->getProperties().set ("done", true); MessageManager::callAsync ([gone = Component::SafePointer<TextEditor> (ed)] { delete gone.getComponent(); }); };
    }

    // Tap tempo: average of the last taps
    void tap()
    {
        auto now = Time::getMillisecondCounterHiRes();
        if (! taps.isEmpty() && now - taps.getLast() > 2000.0) taps.clear();
        if (taps.isEmpty()) tapFrom = project.getEdit().getTransport().getPosition();       // (the tempo changes from the first tap on)
        taps.add (now);
        while (taps.size() > 8) taps.remove (0);
        if (taps.size() >= 3)
        {
            double sum = 0;
            for (int i = 1; i < taps.size(); ++i) sum += taps[i] - taps[i - 1];
            // Only shown while tapping — the project tempo is NOT touched yet, so the
            // music keeps playing steadily and you can hear the beat you're tapping to.
            pendingBpm = std::round (60000.0 / (sum / (taps.size() - 1)));          // whole BPM (the project tempo)
            repaint();
        }
    }

    // applied once tapping has stopped for a moment
    void commitTapIfIdle()
    {
        if (! pendingBpm || taps.isEmpty()) return;
        if (Time::getMillisecondCounterHiRes() - taps.getLast() < 1600.0) return;
        project.getEdit().getUndoManager().beginNewTransaction ("Tap tempo");
        TempoEdit::set (project.getEdit(), *pendingBpm, tapFrom);
        pendingBpm.reset();
        taps.clear();
        repaint();
    }

    std::function<void()> onCustomize, onToggleCycle;
    std::function<void (const String&)> onStatus;    // a line for the status bar
    std::function<double()> getGrid;                 // beats per grid step (4 = bar ... 1/32 = 0.03125)
    std::function<void (double)> setGrid;

    static String gridName (double beats)
    {
        if (beats >= 4.0 - 1.0e-6) return "1 bar";
        return "1/" + String (roundToInt (4.0 / beats));
    }

    // right-click the position: what it shows
    void showPositionMenu()
    {
        PopupMenu m;
        auto cur = posMode();
        m.addItem ("Bars and Time", true, cur == 0, [this] { Settings::get().setValue ("lcdPosMode", 0); repaint(); });
        m.addItem ("Bars", true, cur == 1, [this] { Settings::get().setValue ("lcdPosMode", 1); repaint(); });
        m.addItem ("Time", true, cur == 2, [this] { Settings::get().setValue ("lcdPosMode", 2); repaint(); });
        m.addSeparator();
        m.addItem (String (juce::CharPointer_UTF8 ("Customize Control Bar and Display\xe2\x80\xa6")), [this] { if (onCustomize) onCustomize(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this));
    }

    // double-click the position: type a bar (29, 29.3, 29.3.2.1) or a time (1:23.5, 00:01:23.500) and go there
    void typePosition()
    {
        auto* ed = new TextEditor();
        ed->setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (18.0f), Font::bold));
        ed->setText (String (project.getEdit().tempoSequence.toBarsAndBeats (project.getEdit().getTransport().getPosition()).bars + 1));
        ed->setBounds (getCells()[0].reduced (6, 10));
        addAndMakeVisible (ed);
        ed->grabKeyboardFocus(); ed->selectAll();
        auto commit = [this, ed]
        {
            auto t = ed->getText().trim();
            auto& e = project.getEdit();
            if (t.containsChar (':'))
            {
                double s = 0;                                       // (2026-12-26, commands-13: hours too, as it is shown)
                for (auto& p : StringArray::fromTokens (t, ":", {})) s = s * 60.0 + p.getDoubleValue();
                e.getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, s)));
            }
            else if (t.isNotEmpty())
            {
                auto parts = StringArray::fromTokens (t, ". ", {});
                auto bar = jmax (1, parts[0].getIntValue()), beat = jmax (1, parts.size() > 1 ? parts[1].getIntValue() : 1);
                auto& ts = e.tempoSequence;
                const int six = jlimit (1, 4, parts.size() > 2 ? parts[2].getIntValue() : 1), tick = jlimit (1, 240, parts.size() > 3 ? parts[3].getIntValue() : 1);
                auto beats = ts.toBeats (te::tempo::BarsAndBeats { bar - 1, te::BeatDuration::fromBeats (beat - 1 + (six - 1) * 0.25 + (tick - 1) / 960.0) });
                e.getTransport().setPosition (ts.toTime (beats));
            }
            MessageManager::callAsync ([gone = Component::SafePointer<TextEditor> (ed)] { delete gone.getComponent(); });
        };
        ed->onReturnKey = commit;
        ed->onFocusLost = [ed] { MessageManager::callAsync ([gone = Component::SafePointer<TextEditor> (ed)] { delete gone.getComponent(); }); };
        ed->onEscapeKey = [ed] { MessageManager::callAsync ([gone = Component::SafePointer<TextEditor> (ed)] { delete gone.getComponent(); }); };
    }

private:
    Project& project;
    UI::FlatButton tapButton { "TAP" };
    bool tapVisible = false, draggingBpm = false;
    double dragStartBpm = 120;
    Array<double> taps;
    std::optional<double> pendingBpm;
    te::TimePosition tapFrom;
    te::TempoSetting::Ptr dragTempo;

    std::array<int, 6> widths() const
    {
        const char* ids[] = { "dPos", "dTempo", "dSig", "dKey", "dCycle", "dStatus" };
        const int w[] = { 232, 100, 78, 62, 116, 92 };
        std::array<int, 6> out {};
        for (int i = 0; i < 6; ++i) out[(size_t) i] = ControlBar::shown (ids[i]) ? w[i] : 0;
        return out;
    }

    // hidden parts are empty rectangles
    Array<Rectangle<int>> getCells() const
    {
        Array<Rectangle<int>> a;
        auto r = getLocalBounds().reduced (4, 0);
        for (auto x : widths()) a.add (x > 0 ? r.removeFromLeft (x) : Rectangle<int>());
        return a;
    }

    void drawCell (Graphics& g, Rectangle<int> r, const String& big, const String& small, Colour col = {})
    {
        auto& c = P();
        g.setColour (col.isTransparent() ? c.lcdText : col);
        g.setFont (FontOptions (UI::fs (20.0f)));
        g.drawText (big, r.withTrimmedBottom (16), Justification::centredBottom);
        g.setColour (c.lcdDim);
        g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText (small, r.withTrimmedTop (r.getHeight() - 18), Justification::centredTop);
    }

    void showTimeSigMenu()
    {
        PopupMenu m;
        // grid first: 1 bar ... 1/128
        if (getGrid && setGrid)
        {
            m.addSectionHeader ("Grid");
            auto curGrid = getGrid();
            for (auto beats : { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 0.0625, 0.03125 })
                m.addItem (gridName (beats), true, std::abs (curGrid - beats) < 1.0e-6, [this, beats] { setGrid (beats); repaint(); });
        }
        // (2026-12-26, commands-14) the signature shown (at the playhead now), not the one at bar 1
        const auto sigPos = project.getEdit().getTransport().getPosition();
        const auto& sigNow = project.getEdit().tempoSequence.getTimeSigAt (sigPos);
        const auto sigText = String (sigNow.numerator.get()) + "/" + String (sigNow.denominator.get());
        PopupMenu sigMenu;
        for (auto s : { "4/4", "3/4", "6/8", "12/8", "2/4", "5/8", "7/8", "9/8" })
            sigMenu.addItem (s, true, sigText == s, [this, s, sigPos]
            {
                auto parts = StringArray::fromTokens (s, "/", {});
                project.getEdit().getUndoManager().beginNewTransaction ("Time signature");   // (review Q10)
                auto& sig = project.getEdit().tempoSequence.getTimeSigAt (sigPos);
                TempoEdit::change (project.getEdit(), [&] { sig.numerator = parts[0].getIntValue(); sig.denominator = parts[1].getIntValue(); });
            });
        m.addSeparator();
        m.addSubMenu ("Time signature (" + sigText + ")", sigMenu);

        // every swing / groove lives in its own folder, the list stays short
        auto& edit = project.getEdit();
        Groove::ensureBuiltIns (project.engine);
        auto cur = Groove::current (edit);
        auto str = Groove::strength (edit);
        PopupMenu grooves;
        grooves.addItem ("None", true, cur.isEmpty(), [this] { Groove::set (project.getEdit(), {}, Groove::strength (project.getEdit())); });
        for (auto n : Groove::names (project.engine))
            if (! n.startsWith ("MPC "))
                grooves.addItem (n, true, cur == n, [this, n] { Groove::set (project.getEdit(), n, Groove::strength (project.getEdit())); });

        {
            // MPC swing folder: 16th and 8th swing, preset percentages + any value
            PopupMenu mpc;
            bool cur16 = true; double curPct = 0;
            bool isMpc = Groove::parseMpc (cur, cur16, curPct);
            for (int k = 0; k < 2; ++k)
            {
                bool sixteenths = k == 0;
                mpc.addSectionHeader (sixteenths ? "16th swing" : "8th swing");
                for (auto pct : Groove::mpcPresets())
                    mpc.addItem ((sixteenths ? "16 Swing " : "8 Swing ") + String ((int) pct) + "%" + (pct == 50 ? "  (straight)" : pct == 66 ? "  (triplet)" : ""),
                                 true, isMpc && cur16 == sixteenths && std::abs (curPct - pct) < 0.05,
                                 [this, sixteenths, pct] { Groove::set (project.getEdit(), Groove::makeMpc (project.engine, sixteenths, pct), Groove::strength (project.getEdit())); });
            }
            mpc.addSeparator();
            mpc.addItem (String (juce::CharPointer_UTF8 ("Swing Amount\xe2\x80\xa6  (any %)")), [this] { showSwingPanel(); });
            grooves.addSubMenu (String ("MPC Swing") + (isMpc ? "  (" + cur.fromFirstOccurrenceOf ("MPC ", false, false) + ")" : String()), mpc);
        }

        PopupMenu strengthMenu;
        for (int pct : { 25, 50, 75, 100, 125 })
            strengthMenu.addItem (String (pct) + "%", true, std::abs (str * 100.0f - (float) pct) < 1.0f,
                                  [this, pct] { Groove::set (project.getEdit(), Groove::current (project.getEdit()), (float) pct / 100.0f); });
        strengthMenu.addSeparator();
        strengthMenu.addItem (String (juce::CharPointer_UTF8 ("Any Amount\xe2\x80\xa6")), [this] { showSwingPanel(); });
        grooves.addSubMenu ("Strength", strengthMenu);
        grooves.addSeparator();
        grooves.addItem (String (juce::CharPointer_UTF8 ("Read Groove from File\xe2\x80\xa6")), [this] { readGrooveFromFile(); });
        auto selClips = project.getSelection().getItemsOfType<te::Clip>();
        grooves.addItem ("Read Groove from Selected Clip", ! selClips.isEmpty(), false, [this]
        {
            for (auto c : project.getSelection().getItemsOfType<te::Clip>())
            {
                auto take = [this, sp = Component::SafePointer<Component> (this), id = c->itemID]
                {
                    if (sp == nullptr) return;
                    auto* clip = te::findClipForID (project.getEdit(), id);
                    if (clip == nullptr) return;
                    String name;
                    auto r = Groove::extractFromClip (project, *clip, name);
                    project.getEdit().getUndoManager().beginNewTransaction ("Groove " + name);
                    if (r.wasOk()) Groove::set (project.getEdit(), name, Groove::strength (project.getEdit()));
                    else AlertWindow::showMessageBoxAsync (MessageBoxIconType::NoIcon, "Groove", r.getErrorMessage());
                };
                // (2026-12-26, midi-40) an audio clip's hits are found in the background first
                if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c); wc != nullptr && Tools::background())
                    Tools::background() ("Listening to " + wc->getName(), [part = Tools::partOf (*wc)] { Tools::clipTransients (part, 0.5f); }, take);
                else take();
                break;
            }
        });
        m.addSubMenu ("Swing / Groove" + (cur.isNotEmpty() ? "  (" + cur.substring (0, 24) + ")" : String()), grooves);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (getCells()[2])));       // (2026-12-26, app-8-12) under the signature
    }

    // live sliders: MPC swing % (16th / 8th) and groove strength %
    void showSwingPanel()
    {
        struct Panel : public Component
        {
            Panel (Project& p) : project (p)
            {
                for (auto* l : { &swingL, &strengthL }) { addAndMakeVisible (l); l->setColour (Label::textColourId, P().text2); }
                swingL.setText ("MPC swing", dontSendNotification);
                strengthL.setText ("Strength", dontSendNotification);
                for (auto* s : { &swing, &strength })
                {
                    addAndMakeVisible (s);
                    s->setSliderStyle (Slider::LinearHorizontal);
                    s->setTextBoxStyle (Slider::TextBoxRight, false, 64, 22);
                }
                swing.setRange (50.0, 75.0, 0.5); swing.setTextValueSuffix (" %");
                strength.setRange (0.0, 150.0, 1.0); strength.setTextValueSuffix (" %");
                addAndMakeVisible (grid16); addAndMakeVisible (grid8);
                grid16.setRadioGroupId (7); grid8.setRadioGroupId (7);
                bool six = true; double pct = 58;
                auto cur = Groove::current (project.getEdit());
                if (! Groove::parseMpc (cur, six, pct)) { six = true; pct = 50; }
                (six ? grid16 : grid8).setToggleState (true, dontSendNotification);
                swing.setValue (pct, dontSendNotification);
                strength.setValue (Groove::strength (project.getEdit()) * 100.0, dontSendNotification);
                swing.onValueChange = [this] { apply(); };
                grid16.onClick = [this] { apply(); };
                grid8.onClick = [this] { apply(); };
                strength.onValueChange = [this]
                {
                    Groove::set (project.getEdit(), Groove::current (project.getEdit()), (float) (strength.getValue() / 100.0));
                };
                setSize (340, 118);
            }
            void apply()
            {
                auto name = Groove::makeMpc (project.engine, grid16.getToggleState(), swing.getValue());
                Groove::set (project.getEdit(), name, (float) (strength.getValue() / 100.0));
            }
            void resized() override
            {
                auto r = getLocalBounds().reduced (10);
                auto row = r.removeFromTop (24);
                grid16.setBounds (row.removeFromLeft (110)); grid8.setBounds (row.removeFromLeft (110));
                r.removeFromTop (8);
                row = r.removeFromTop (26); swingL.setBounds (row.removeFromLeft (80)); swing.setBounds (row);
                r.removeFromTop (6);
                row = r.removeFromTop (26); strengthL.setBounds (row.removeFromLeft (80)); strength.setBounds (row);
            }
            void paint (Graphics& g) override { g.fillAll (P().bg2); }
            Project& project;
            Label swingL, strengthL;
            Slider swing, strength;
            ToggleButton grid16 { "16th swing" }, grid8 { "8th swing" };
        };
        CallOutBox::launchAsynchronously (std::make_unique<Panel> (project), getScreenBounds(), nullptr);
    }

    void readGrooveFromFile()
    {
        auto fc = std::make_shared<FileChooser> ("Read groove from an audio or MIDI file", File::getSpecialLocation (File::userMusicDirectory),
                                                 "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.mid;*.midi");
        fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc] (const FileChooser& c)
        {
            auto f = c.getResult();
            if (! f.existsAsFile()) return;
            String name;
            auto r = Groove::extractFromFile (project, f, name);
            if (r.wasOk()) Groove::set (project.getEdit(), name, Groove::strength (project.getEdit()));
            else AlertWindow::showMessageBoxAsync (MessageBoxIconType::NoIcon, "Groove", r.getErrorMessage());
        });
    }

    void timerCallback() override
    {
        commitTapIfIdle();
        if (! isShowing() || project.getEditPtr() == nullptr) return;
        auto& e = project.getEdit();
        auto& t = e.getTransport();
        auto pos = t.getPosition();
        // (291) the position alone moved (playing: 30 times a second): only its cell is drawn again - the whole LCD
        // (gradients, every cell's text) was, 0.8 ms a paint measured with uiperf
        gate.add (t.isPlaying()).add (t.isRecording()).add (t.looping.get())
            .add (t.getLoopRange().getStart().inSeconds()).add (t.getLoopRange().getEnd().inSeconds())
            .add (e.tempoSequence.getTempoAt (pos).getBpm()).add (e.clickTrackEnabled.get()).add ((int) e.getCountInMode())
            .add (e.recordingPunchInOut.get()).add (isMouseOver (true)).add (getWidth());
        const auto posKey = std::round (pos.inSeconds() * 1000.0);
        if (gate.changed (500.0)) repaint();
        else if (posKey != lastPosKey) repaint (getCells()[0]);
        lastPosKey = posKey;
    }
    RedrawGate gate;
    double lastPosKey = -1.0;
};

//==============================================================================
class CpuMeter : public Component, private Timer
{
public:
    CpuMeter (te::Engine& e) : engine (e) { startTimerHz (4); }
    void paint (Graphics& g) override
    {
        auto cpu = (float) engine.getDeviceManager().getCpuUsage();
        auto r = getLocalBounds().toFloat();
        g.setColour (ThemeManager::get().isLogicTheme() ? Colour (0xff2e2e2e) : P().text3);
        g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText ("CPU", r.removeFromLeft (28), Justification::centredLeft);
        auto bar = r.removeFromLeft (60).withSizeKeepingCentre (60, 5);
        g.setColour (P().bg0.withAlpha (0.6f)); g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (cpu > 0.8f ? P().red : P().green);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.02f, 1.0f, cpu)), 2.5f);
        g.setColour (ThemeManager::get().isLogicTheme() ? Colour (0xff2e2e2e) : P().text3);
        g.drawText (String (roundToInt (cpu * 100)) + "%", r.withTrimmedLeft (6), Justification::centredLeft);
    }
private:
    // (291) drawn again only when the shown number changes (it was 4 times a second, and the top bar under it)
    void timerCallback() override { const int v = roundToInt (engine.getDeviceManager().getCpuUsage() * 100); if (v != shown) { shown = v; repaint(); } }
    int shown = -1;
    te::Engine& engine;
};

//==============================================================================
class TopBar : public Component, private ChangeListener, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    TopBar (Project& p) : project (p), lcd (p), cpu (p.engine)
    {
        for (auto* b : { &rew, &playB, &stopB, &recB, &loopB, &clickB, &startB, &fwdB, &countB, &punchB, &lowLatB })
            addAndMakeVisible (b);
        lcd.onCustomize = [this] { showCustomizePanel(); };
        rew.setTooltip ("Rewind one bar (click and hold: keeps going)");
        fwdB.setTooltip ("Forward one bar");
        countB.setTooltip ("Count-in (right-click: length)");
        punchB.setTooltip ("Autopunch: record only inside the cycle");
        lowLatB.setTooltip ("Low Latency: bypass the plug-ins that delay the sound (for recording / playing live). Click again: they come back");
        lowLatB.onClick = [this] { if (onToggleLowLatency) onToggleLowLatency(); };
        startB.onClick = [this] { project.getEdit().getTransport().setPosition (te::TimePosition()); };
        fwdB.onClick = [this] { stepBars (1); };
        countB.onClick = [this]
        {
            auto& e = project.getEdit();
            if (e.getCountInMode() == te::Edit::CountIn::none)
            {
                // Settings > Recording > Count-in length
                const te::Edit::CountIn modes[] = { te::Edit::CountIn::oneBar, te::Edit::CountIn::twoBar, te::Edit::CountIn::oneBeat, te::Edit::CountIn::twoBeat };
                e.setCountInMode (modes[jlimit (0, 3, Settings::get().getIntValue ("countIn.length", 0))]);
            }
            else e.setCountInMode (te::Edit::CountIn::none);
        };
        countB.onRightClick = [this] { recB.onRightClick(); };
        punchB.onClick = [this] { auto& ed = project.getEdit(); ed.recordingPunchInOut = ! ed.recordingPunchInOut.get(); };
        for (auto* b : { &rew, &fwdB }) b->setRepeatSpeed (350, 120);
        int i = 0;
        for (auto* b : viewButtons())
        {
            addAndMakeVisible (b);
            b->onClick = [this, i] { if (onView) onView (i); };
            ++i;
        }
        addAndMakeVisible (lcd);
        addAndMakeVisible (quickFx);
        addAndMakeVisible (maxAi);
        addChildComponent (quickActions);     // hidden for now (Ctrl+Q still opens it)
        refreshKeyTips();
        quickActions.onClick = [this] { if (onQuickActions) onQuickActions(); };
        addAndMakeVisible (cpu);

        rew.onClick   = [this] { stepBars (-1); };
        playB.onClick = [this] { togglePlay(); };
        playB.onRightClick = [this] { showPlayMenu(); };
        playB.setTooltip ("Play (right-click: play-from options, Customize Control Bar)");
        stopB.onClick = [this] { auto& t = project.getEdit().getTransport(); if (t.isPlaying()) stopAndReturn(); else { t.setPosition (te::TimePosition()); lastLocate = te::TimePosition(); } };
        recB.onClick  = [this]
        {
            auto& t = project.getEdit().getTransport();
            if (t.isRecording()) { stopAndReturn(); return; }        // (2026-12-24: "true" threw the recording away; 2026-12-26, c3-2: back at once, as Stop does)
            startRecording();
        };
        recB.setTooltip ("Record (right-click: count-in, punch, loop takes)");
        recB.onRightClick = [this]
        {
            auto& e = project.getEdit();
            PopupMenu m;
            m.addSectionHeader ("Count-in");
            auto cur = e.getCountInMode();
            auto ci = [&] (const String& n, te::Edit::CountIn v) { m.addItem (n, true, cur == v, [this, v] { project.getEdit().setCountInMode (v); }); };
            ci ("None", te::Edit::CountIn::none); ci ("1 beat", te::Edit::CountIn::oneBeat); ci ("2 beats", te::Edit::CountIn::twoBeat);
            ci ("1 bar", te::Edit::CountIn::oneBar); ci ("2 bars", te::Edit::CountIn::twoBar);
            m.addSeparator();
            m.addSectionHeader ("Pre-roll (play before the recording starts)");
            auto pr = (int) e.state.getProperty ("maxPreRoll", 0);
            for (int bars : { 0, 1, 2, 4 })
                m.addItem (bars == 0 ? String ("Off") : String (bars) + (bars == 1 ? " bar" : " bars"), true, pr == bars,
                           [this, bars] { project.getEdit().state.setProperty ("maxPreRoll", bars, nullptr); });
            m.addSeparator();
            m.addItem ("Punch In / Out (record only inside the cycle)", true, e.recordingPunchInOut.get(), [this] { auto& ed = project.getEdit(); ed.recordingPunchInOut = ! ed.recordingPunchInOut.get(); });
            m.addItem ("Loop Recording Creates Takes (Shift+T to switch)", false, true, [] {});
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&recB));
        };
        loopB.onClick = [this] { if (onToggleCycle) onToggleCycle(); else { auto& t = project.getEdit().getTransport(); t.looping = ! t.looping.get(); } };
        clickB.onClick= [this]
        {
            auto& e = project.getEdit();
            e.clickTrackEnabled = ! e.clickTrackEnabled.get();
            if (e.clickTrackEnabled.get()) e.clickTrackRecordingOnly = Prefs::choice ("metronome.when") == 1;
        };
        clickB.onRightClick = [this]
        {
            auto& e = project.getEdit();
            PopupMenu m;
            m.addItem ("Metronome On", true, e.clickTrackEnabled.get(), [this] { auto& ed = project.getEdit(); ed.clickTrackEnabled = ! ed.clickTrackEnabled.get(); });
            m.addItem ("Only While Recording", true, e.clickTrackRecordingOnly.get(), [this]
            {
                auto& ed = project.getEdit();
                Prefs::S().set ("metronome.when", ed.clickTrackRecordingOnly.get() ? 0 : 1);      // (applies it)
            });
            m.addItem ("Accent the First Beat", true, e.clickTrackEmphasiseBars.get(), [this]
            {
                auto& st = Prefs::S();
                st.set ("metronome.accent", ! project.getEdit().clickTrackEmphasiseBars.get(), st.hasProjectValue ("metronome.accent"));
                project.getEdit().clickTrackEmphasiseBars = ! project.getEdit().clickTrackEmphasiseBars.get();      // (2026-12-24: only new projects took it)
            });
            PopupMenu vol;
            for (int pct : { 20, 40, 60, 80, 100 })
                vol.addItem (String (pct) + "%", true, std::abs (e.getClickTrackVolume() * 100.0f - (float) pct) < 5.0f,
                             [this, pct] { project.getEdit().setClickTrackVolume ((float) pct / 100.0f); });
            m.addSubMenu ("Volume", vol);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&clickB));
        };

        ThemeManager::get().addChangeListener (this);
        startTimerHz (10);
    }

    ~TopBar() override
    {
        ThemeManager::get().removeChangeListener (this);
        if (watchedSerial == (int64) project.editSerial && project.getEditPtr() != nullptr) project.getEdit().getTransport().removeListener (&takeWatch);
    }

    std::function<void()> onQuickFx, onQuickActions, onMaxAI;

    // left-hand view buttons
    enum View { vLibrary, vInspector, vHelp, vToolbar, vSmart, vMixer, vEditors };
    std::function<void (int)> onView;
    // (2026-12-26, app-8-16) the tooltips that name a key: written again when the keys change
    void refreshKeyTips()
    {
        startB.setTooltip (UI::withKey ("Go to beginning", "start"));
        const char* names[] = { "Library", "Inspector", "Quick Help", "Toolbar", "Quick Controls", "Mixer", "Editors" };
        const char* ids[] = { "library", "inspector", "help", "toolbar", "controls", "mixer", "editors" };
        int i = 0;
        for (auto* b : viewButtons()) { b->setTooltip (UI::withKey (names[i], ids[i])); ++i; }
        maxAi.setTooltip (UI::withKey ("Max AI: say what you want done", "maxAI"));
        quickFx.setTooltip (UI::withKey ("Quick FX", "quickFx"));
        quickActions.setTooltip (UI::withKey ("Quick Actions: any action or your macros", "quickActions"));
        clickB.setTooltip (UI::withKey ("Metronome", "click") + "  -  right-click: volume, accent, only while recording");
    }
    void setViewState (int v, bool on) { if (isPositiveAndBelow (v, 7)) viewButtons()[(size_t) v]->setToggleState (on, dontSendNotification); }

    //==============================================================================
    // Play-from modes (right-click the Play button)
    // Several can be on at once; when Play is pressed the first one that applies wins:
    // marquee selection > cycle > selected region > last locate > playhead.
    enum PlayFrom { fromMarquee = 1, fromCycle = 2, fromSelectedRegion = 4, fromLastLocate = 8 };

    static int playFromFlags()           { return Playback::playFromFlags(); }       // Settings > Playback > Play starts from
    static void togglePlayFromFlag (int f) { Playback::togglePlayFromFlag (f); }

    void togglePlay()
    {
        auto& e = project.getEdit();
        auto& t = e.getTransport();
        if (t.isPlaying()) { stopAndReturn(); return; }
        // a render (freeze, bounce) holds the edit: play as soon as it has let go
        if (e.isRendering())
        {
            whenNotRendering ([this] { togglePlay(); });
            return;
        }

        // (user 2026-11-13: the playhead put somewhere, Play started from somewhere else) a locate the 10 Hz poll has
        // not seen yet (click, then Space at once) counts here
        {
            const auto now = t.getPosition();
            const bool movedSinceStop = stoppedAt ? std::abs ((now - *stoppedAt).inSeconds()) > 0.05 : now != lastSeen;
            if (movedSinceStop) { lastLocate = now; stoppedAt.reset(); locateMs = Time::getMillisecondCounterHiRes(); }
        }
        auto flags = playFromFlags();
        auto marquee = project.getEdit().state.getProperty ("maxMarqueeStart");
        std::optional<te::TimePosition> region;
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
            if (! region || c->getPosition().getStart() < *region) region = c->getPosition().getStart();

        // (user 2026-11-13) the newest intent wins: a marquee or a clip selection made BEFORE the playhead was put
        // somewhere no longer pulls Play to itself; the cycle start applies only when the playhead is outside the cycle
        const bool marqueeNewer = marqueeMs >= locateMs, selNewer = selMs >= locateMs;
        const bool locInCycle = lastLocate && t.looping.get() && t.getLoopRange().contains (*lastLocate) && locateMs > 0;
        if ((flags & fromMarquee) && ! marquee.isVoid() && marqueeNewer)      t.setPosition (te::TimePosition::fromSeconds ((double) marquee));
        else if ((flags & fromCycle) && t.looping.get() && ! locInCycle)      t.setPosition (t.getLoopRange().getStart());
        else if ((flags & fromSelectedRegion) && region && selNewer)          t.setPosition (*region);
        else if ((flags & fromLastLocate) && lastLocate)                      t.setPosition (*lastLocate);
        if (! lastLocate) lastLocate = t.getPosition();
        project.wakeForPlay();
        t.play (false);
    }

    int waitToken = 0;         // (2026-12-26, ui-23) Space or R pressed again during a render: the last press counts, they do not both run
    void whenNotRendering (std::function<void()> then) { whenNotRendering (std::move (then), 0, ++waitToken); }
    void whenNotRendering (std::function<void()> then, int tries, int token)
    {
        if (token != waitToken || project.getEditPtr() == nullptr) return;
        auto& e = project.getEdit();
        if (! e.isRendering() || tries > 100)
        {
            if (e.shouldPlay()) e.getTransport().ensureContextAllocated();
            then();
            return;
        }
        Timer::callAfterDelay (15, [sp = Component::SafePointer<Component> (this), this, then, tries, token]
        {
            if (sp != nullptr) whenNotRendering (then, tries + 1, token);
        });
    }

    // Stop puts the playhead back where you placed it (the last locate), so the next
    // Play starts there again: place it on bar 29, play, stop, play = from bar 29.
    void stopAndReturn()
    {
        auto& t = project.getEdit().getTransport();
        t.stop (false, false);
        if (Settings::get().getBoolValue ("returnOnStop", true) && lastLocate)
            t.setPosition (*lastLocate);
        stoppedAt = t.getPosition();
        ignoreLocatesUntil = Time::getMillisecondCounterHiRes() + 400.0;   // the engine settles after a stop
    }

    double ignoreLocatesUntil = 0;

    // rewind / forward: to the previous / next bar line
    // (2026-12-26, ui-8) while the song plays the playhead is past the line at every press: for 0.4 s (half a bar at most) it still
    // counts as on it, so a second press or the held button goes on back
    static bool onBarLine (te::TransportControl& t, te::TempoSequence& ts)
    {
        const auto pos = t.getPosition();
        const auto bb = ts.toBarsAndBeats (pos);
        if (bb.beats.inBeats() < 1.0e-3) return true;
        if (! t.isPlaying()) return false;
        const double a = ts.toTime (te::tempo::BarsAndBeats { bb.bars, {} }).inSeconds(), b = ts.toTime (te::tempo::BarsAndBeats { bb.bars + 1, {} }).inSeconds();
        return pos.inSeconds() - a < jmin (0.4, (b - a) * 0.5);
    }
    void stepBars (int dir)
    {
        auto& e = project.getEdit();
        auto& t = e.getTransport();
        auto& ts = e.tempoSequence;
        auto bb = ts.toBarsAndBeats (t.getPosition());
        const bool onBar = onBarLine (t, ts);
        int bar = dir > 0 ? bb.bars + 1 : (onBar ? bb.bars - 1 : bb.bars);
        bar = jmax (0, bar);
        t.setPosition (ts.toTime (ts.toBeats (te::tempo::BarsAndBeats { bar, {} })));
    }

    void showPlayMenu()
    {
        PopupMenu m;
        auto flags = playFromFlags();
        auto item = [&] (const String& name, int f)
        {
            m.addItem (name, true, (flags & f) != 0, [f] { togglePlayFromFlag (f); });   // each one toggles on its own
        };
        item ("Play From Marquee Selection", fromMarquee);
        item ("Play From Cycle", fromCycle);
        item ("Play From Selected Region", fromSelectedRegion);
        item ("Play From Last Locate Position", fromLastLocate);
        m.addSeparator();
        auto ret = Settings::get().getBoolValue ("returnOnStop", true);
        m.addItem ("Return to Start Position on Stop", true, ret, [ret] { Settings::get().setValue ("returnOnStop", ! ret); });
        m.addSeparator();
        m.addItem (String (juce::CharPointer_UTF8 ("Customize Control Bar and Display\xe2\x80\xa6")), [this] { showCustomizePanel(); });
        m.addItem ("Apply Defaults", [this] { ControlBar::applyDefaults(); resized(); repaint(); lcd.resized(); });
        m.addItem ("Save As Defaults", [] { ControlBar::saveDefaults(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&playB));
    }

    // kept for older callers: 0 views, 1 transport, 2 modes, 3 LCD, 4 CPU
    static bool sectionShown (int i)
    {
        const char* ids[] = { "views", "record", "cycle", "lcd", "cpu" };
        return ControlBar::shown (ids[jlimit (0, 4, i)]);
    }

    void showCustomizeMenu() { showCustomizePanel(); }

    // Customize Control Bar and Display: tick what you want to see, grouped like the bar
    void showCustomizePanel()
    {
        struct Panel : public Component
        {
            Panel (std::function<void()> changed) : onChange (std::move (changed))
            {
                String lastGroup;
                for (auto& it : ControlBar::items())
                {
                    if (lastGroup != it.group) { auto* l = headers.add (new Label ({}, String (it.group))); l->setFont (FontOptions (UI::fs (10.0f), Font::bold)); l->setColour (Label::textColourId, P().text3); addAndMakeVisible (l); order.add (l); lastGroup = it.group; }
                    auto* t = toggles.add (new ToggleButton (it.name));
                    t->setToggleState (ControlBar::shown (it.id), dontSendNotification);
                    String id (it.id);
                    t->onClick = [this, t, id] { ControlBar::set (id.toRawUTF8(), t->getToggleState()); if (onChange) onChange(); };
                    addAndMakeVisible (t); order.add (t);
                }
                for (auto* b : { &defB, &saveB }) addAndMakeVisible (b);
                defB.onClick = [this]
                {
                    ControlBar::applyDefaults();
                    int i = 0;
                    for (auto& it : ControlBar::items()) toggles[i++]->setToggleState (ControlBar::shown (it.id), dontSendNotification);
                    if (onChange) onChange();
                };
                saveB.onClick = [] { ControlBar::saveDefaults(); };
                setSize (360, 30 + order.size() * 22 + 40);
            }
            void paint (Graphics& g) override
            {
                g.fillAll (P().bg2);
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
                g.drawText ("Customize Control Bar and Display", getLocalBounds().reduced (12, 0).removeFromTop (30), Justification::centredLeft);
            }
            void resized() override
            {
                auto r = getLocalBounds().reduced (12, 0);
                r.removeFromTop (30);
                for (auto* c : order) c->setBounds (r.removeFromTop (22).withTrimmedLeft (dynamic_cast<Label*> (c) ? 0 : 8));
                r.removeFromTop (8);
                auto row = r.removeFromTop (24);
                defB.setBounds (row.removeFromLeft (140)); row.removeFromLeft (8); saveB.setBounds (row.removeFromLeft (140));
            }
            std::function<void()> onChange;
            OwnedArray<ToggleButton> toggles;
            OwnedArray<Label> headers;
            Array<Component*> order;
            UI::FlatButton defB { "Apply Defaults" }, saveB { "Save as Defaults" };
        };
        CallOutBox::launchAsynchronously (std::make_unique<Panel> ([this] { resized(); repaint(); lcd.resized(); lcd.repaint(); }),
                                          lcd.isVisible() ? lcd.getScreenBounds() : getScreenBounds(), nullptr);
    }

    void paint (Graphics& g) override
    {
        auto grey = ThemeManager::get().isLogicTheme();
        // Logic Pro's control bar: Studio Grey = light grey #9b9b9b (dark symbols), Dark = #282828; the buttons in
        // Liquid Glass capsules (lighter on the grey bar, #474747 on the dark one)
        if (grey)
        {
            g.setGradientFill (ColourGradient (Colour (0xffa2a2a2), 0, 0, Colour (0xff959595), 0, (float) getHeight(), false));
            g.fillAll();
            g.setColour (Colour (0xff6b6b6b)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
        else
        {
            g.fillAll (Colour (0xff262626));
            g.setColour (Colour (0xff111111)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
        // the capsules the button groups sit on (Logic Pro 13: #444444 on the #272727 bar, fully round)
        for (auto& gr : groups)
        {
            g.setColour (grey ? Colour (0xffb4b4b4) : Colour (0xff3a3a3a));
            g.fillRoundedRectangle (gr, gr.getHeight() * 0.5f);
            if (! grey) continue;                        // (dark: flat, no rim)
            g.setColour (Colours::white.withAlpha (0.25f));
            g.drawRoundedRectangle (gr.reduced (0.5f), gr.getHeight() * 0.5f - 0.5f, 1.0f);
        }
    }

    void resized() override
    {
        using namespace ControlBar;
        auto r = getLocalBounds().reduced (14, 8);
        auto vb = viewButtons();
        // only Inspector and Toolbar up here: Help (?), Mixer (F3) and Editors (F7) are keys / menu items,
        // Library sits next to Quick FX, Quick Controls is B
        auto onBar = [this] (IconButton* b) { return b == &inspB || b == &toolB; };
        for (auto* b : vb) b->setVisible (shown ("views") && onBar (b));
        if (shown ("views"))
        {
            auto views = r.removeFromLeft (72);
            for (size_t i = 0; i < vb.size(); ++i)
            {
                if (! onBar (vb[i])) continue;
                vb[i]->setBounds (views.removeFromLeft (32).withSizeKeepingCentre (32, 32));
                views.removeFromLeft (4);
            }
            r.removeFromLeft (8);          // (2026-12-26, design-38: the transport touched them in a small window)
        }
        // display in the middle, transport on its left, modes on its right
        const bool lcdOn = shown ("lcd");
        lcd.setVisible (lcdOn);
        const int lcdW = lcdOn ? lcd.preferredWidth() : 0;
        int transW = 0;
        Array<Component*> trans;
        if (shown ("toStart")) trans.add (&startB);
        if (shown ("rewind"))  { trans.add (&rew); trans.add (&fwdB); }
        trans.add (&stopB); trans.add (&playB);
        if (shown ("record"))  trans.add (&recB);
        transW = trans.size() * 36;
        Array<Component*> modes;
        if (shown ("cycle"))   modes.add (&loopB);
        if (shown ("click"))   modes.add (&clickB);
        if (shown ("countIn")) modes.add (&countB);
        if (shown ("punch"))   modes.add (&punchB);
        if (shown ("lowLat"))  modes.add (&lowLatB);
        int modesW = modes.size() * 36;
        // (2026-11-14, tester: at the smallest window, 1100 px, the mode buttons and Quick FX ran off the right edge)
        // what is left out first when it does not fit: Punch / Low latency, then <</>>, then Go to start, then Count in
        // (each is also a key / menu item)
        {
            auto need = [&] { return transW + 12 + lcdW + 12 + modes.size() * 36 + 12 + 40; };
            for (auto* drop : { (Component*) &lowLatB, (Component*) &punchB, (Component*) &rew, (Component*) &startB, (Component*) &countB })
            {
                if (r.getWidth() >= need()) break;
                if (drop == &rew) { trans.removeFirstMatchingValue (&rew); trans.removeFirstMatchingValue (&fwdB); }
                else { trans.removeFirstMatchingValue (drop); modes.removeFirstMatchingValue (drop); }
                transW = trans.size() * 36;
            }
            modesW = modes.size() * 36;
        }

        // right side: Quick FX, Library, CPU - in a narrow window the CPU read-out goes first, then the Library
        // button, then Quick FX keeps only its icon (they drew over the display and the mode buttons before)
        const int core = transW + 12 + lcdW + 12 + modesW + 12;
        const int aiW = r.getWidth() >= core + 142 + 132 ? 124 : 40;   // the Max AI button sits left of Quick FX
        const bool cpuFits = r.getWidth() >= core + 142 + aiW + 6 + 44 + 124, libFits = r.getWidth() >= core + 142 + aiW + 6 + 44;
        const int qfxW = r.getWidth() >= core + 142 + 46 ? 136 : 40;
        auto rr = r;
        quickFx.setBounds (rr.removeFromRight (qfxW).withSizeKeepingCentre (qfxW, 34));
        rr.removeFromRight (6);
        maxAi.setBounds (rr.removeFromRight (aiW).withSizeKeepingCentre (aiW, 32));
        rr.removeFromRight (6);
        libB.setVisible (shown ("library") && libFits);
        if (libB.isVisible()) { libB.setBounds (rr.removeFromRight (32).withSizeKeepingCentre (32, 32)); rr.removeFromRight (12); }
        cpu.setVisible (shown ("cpu") && cpuFits);
        if (cpu.isVisible()) { cpu.setBounds (rr.removeFromRight (116)); rr.removeFromRight (8); }
        auto lcdX = jlimit (r.getX() + transW + 12, jmax (r.getX() + transW + 12, rr.getRight() - modesW - 12 - lcdW), (getWidth() - lcdW) / 2);
        if (lcdOn) lcd.setBounds (Rectangle<int> (lcdX, 0, lcdW, getHeight()).withSizeKeepingCentre (lcdW, getHeight() - 10));
        for (auto* b : { (Component*) &startB, (Component*) &rew, (Component*) &fwdB, (Component*) &stopB, (Component*) &playB, (Component*) &recB,
                         (Component*) &loopB, (Component*) &clickB, (Component*) &countB, (Component*) &punchB, (Component*) &lowLatB })
            b->setVisible (trans.contains (b) || modes.contains (b));
        auto left = Rectangle<int> (lcdX - 10 - transW, r.getY(), transW, r.getHeight());
        for (auto* b : trans) { b->setBounds (left.removeFromLeft (36).withSizeKeepingCentre (34, 34)); }
        auto right = Rectangle<int> (lcdX + lcdW + 10, r.getY(), modesW, r.getHeight());
        for (auto* b : modes) { b->setBounds (right.removeFromLeft (36).withSizeKeepingCentre (34, 34)); }

        // the glass capsules each group of buttons sits on (Studio Grey)
        groups.clear();
        auto group = [this] (std::initializer_list<Component*> cs)
        {
            Rectangle<int> u;
            for (auto* c : cs) if (c->isVisible()) u = u.isEmpty() ? c->getBounds() : u.getUnion (c->getBounds());
            if (! u.isEmpty()) groups.add (u.toFloat().expanded (4.0f, 2.0f));
        };
        group ({ &inspB, &toolB });
        group ({ &startB, &rew, &fwdB, &stopB, &playB, &recB });
        group ({ &loopB, &clickB, &countB, &punchB, &lowLatB });
        group ({ &libB });
        repaint();
    }
    Array<Rectangle<float>> groups;

    LCDDisplay lcd;

private:
    Project& project;
    std::optional<te::TimePosition> lastLocate, stoppedAt;
    double locateMs = 0, selMs = 0, marqueeMs = 0; int64 selHash = 0; String marqueeSeen;
    bool wasPlaying = false;
    RedrawGate leftGate;
    te::TimePosition lastSeen;
    double lastTick = 0;
    IconButton libB { IconButton::library }, inspB { IconButton::inspector }, helpB { IconButton::help }, toolB { IconButton::toolbar },
               smartB { IconButton::smart }, mixB { IconButton::mixer }, editB { IconButton::editors };
    std::array<IconButton*, 7> viewButtons() { return { &libB, &inspB, &helpB, &toolB, &smartB, &mixB, &editB }; }
    IconButton rew { IconButton::rewind }, playB { IconButton::play }, stopB { IconButton::stop },
               recB { IconButton::record }, loopB { IconButton::loop }, clickB { IconButton::metronome },
               startB { IconButton::toStart }, fwdB { IconButton::forward }, countB { IconButton::countIn }, punchB { IconButton::punch }, lowLatB { IconButton::lowLatency };
public:
    std::function<void()> onToggleCycle;      // the Cycle button (Main makes a cycle when there is none)
    std::function<void()> onToggleLowLatency;
    std::function<void (const Array<te::Clip::Ptr>&)> onTake;        // (app-1-12) the clips of the recording that has just stopped
private:
    CpuMeter cpu;

    // Quick FX (design B): a dark glass pill with a gradient edge (violet -> blue -> teal), the bolt in a glowing
    // gradient circle, the name and the shortcut; hover lights the edge, the press dims it
    struct QuickFxButton : public Button
    {
        QuickFxButton (const char* utf8Label = "Quick FX", bool playGlyph = false, const char* key = "\xe2\x8c\x83" "F")
            : Button ("Quick"), text (CharPointer_UTF8 (utf8Label)), shortcut (CharPointer_UTF8 (key)), play (playGlyph) {}
        String text, shortcut;
        bool play = false;
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            // flat (design/main_window_v2_*.png, approved 2026-12-22 08:15): the accent for Quick FX, a grey button for the other
            const auto& pal = P();
            auto fill = play ? pal.bg3 : ThemeManager::get().isLogicTheme() ? pal.bg3 : Colour (0xff3a3a3a);      // (grey since 22:11)
            g.setColour (fill.brighter (over ? 0.10f : 0.0f).darker (down ? 0.2f : 0.0f));
            g.fillRoundedRectangle (r, 8.0f);
            auto dot = Rectangle<float> (r.getHeight() - 10.0f, r.getHeight() - 10.0f).withPosition (r.getX() + 5.0f, r.getY() + 5.0f);
            const Colour white = play ? pal.text : Colours::white;
            Path glyph;
            const auto cx = dot.getCentreX(), cy = dot.getCentreY(), u = dot.getHeight() / 20.0f;
            if (play) glyph.addTriangle (cx - 3.0f * u, cy - 5.0f * u, cx - 3.0f * u, cy + 5.0f * u, cx + 5.5f * u, cy);
            else
            {
                glyph.startNewSubPath (cx + 1.5f * u, cy - 8.0f * u); glyph.lineTo (cx - 5.0f * u, cy + 1.0f * u); glyph.lineTo (cx - 0.5f * u, cy + 1.0f * u);
                glyph.lineTo (cx - 1.5f * u, cy + 8.0f * u); glyph.lineTo (cx + 5.0f * u, cy - 1.2f * u); glyph.lineTo (cx + 0.5f * u, cy - 1.2f * u); glyph.closeSubPath();
            }
            g.setColour (white); g.fillPath (glyph);
            // name + shortcut (only the glyph when the bar is narrow)
            if (r.getWidth() < 80.0f) return;
            auto tr = r.withTrimmedLeft (dot.getRight() - r.getX() + 8.0f).withTrimmedRight (10.0f);
            g.setColour (white);
            g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (text, tr, Justification::centredLeft, false);
            g.setColour (white.withAlpha (0.6f));
            g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText (shortcut, tr, Justification::centredRight, false);
        }
    } quickFx, quickActions { "Quick Actions", true, "\xe2\x8c\x83" "Q" };

    // Max AI (user 2026-11-18 10:21, design/max_ai_panel_v3.png): opens / closes the panel; lit while it is open,
    // the light flows along its sign while Max AI works
    struct MaxAiButton : public Button, private Timer
    {
        MaxAiButton() : Button ("Max AI") {}
        bool open = false, working = false; float phase = 0;
        void set (bool o, bool w) { open = o; working = w; if (w) startTimerHz (30); else stopTimer(); repaint(); }
        void timerCallback() override { phase += 1.0f / 30.0f; repaint(); }
        void paintButton (Graphics& g, bool over, bool down) override
        {
            const auto& p = P();
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            const bool lit = open || working;
            // flat: a grey button, the accent while the panel is open or it works (no rim, no glow)
            // (2026-12-26, design-5: black on dark grey in Studio Grey) the fill of Quick FX beside it, the ink by the fill
            const auto ink = lit ? p.onNeutral() : Colours::white.withAlpha (0.92f);
            g.setColour ((lit ? p.neutralOn : ThemeManager::get().isLogicTheme() ? p.bg3 : Colour (0xff3a3a3a)).brighter (over ? 0.08f : 0.0f).darker (down ? 0.15f : 0.0f));
            g.fillRoundedRectangle (r, 8.0f);
            auto ic = r.withWidth (r.getHeight()).reduced (6.0f).translated (4.0f, 0.0f);
            MaxAiGlyph::draw (g, ic, working ? phase * 0.9f : -1.0f, lit ? ink : Colour (0xffc4c4c4), ink, false);
            if (r.getWidth() < 80.0f) return;
            auto tr = r.withTrimmedLeft (ic.getRight() - r.getX() + 6.0f).withTrimmedRight (10.0f);
            g.setColour (ink); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText ("Max AI", tr, Justification::centredLeft, false);
            g.setColour (ink.withMultipliedAlpha (lit ? 0.75f : 0.65f)); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText (String (CharPointer_UTF8 ("\xe2\x8c\x98\xe2\x87\xa7K")), tr, Justification::centredRight, false);
        }
    } maxAi;
public:
    void setMaxAiState (bool open, bool working) { maxAi.set (open, working); }
private:

    void changeListenerCallback (ChangeBroadcaster*) override { repaint(); }

public:
    // Record (button, R key, controllers). With a pre-roll the song starts N bars earlier; the recording keeps that
    // audio hidden under the clip's start (trimmed to where you started, can be pulled out later)
    void startRecording()
    {
        auto& e = project.getEdit();
        auto& t = e.getTransport();
        if (t.isRecording()) { stopAndReturn(); return; }        // (2026-12-24: "true" threw the recording away; 2026-12-26, c3-2: back at once, as Stop does)
        if (e.isRendering())
        {
            whenNotRendering ([this] { startRecording(); });
            return;
        }
        // (2026-12-26, app-1-17) nothing is armed: said in the status line, before the bar shows REC
        t.ensureContextAllocated();
        bool armed = false;
        for (auto in : e.getAllInputDevices()) armed = armed || in->isRecordingActive();
        if (! armed)
        {
            // (2026-12-26, ideas-A 6) onto the selected audio track; its R goes off again after the take
            if (! armSelected()) return;
            armedForTake = std::make_pair ((int64) project.editSerial, project.selectedAudioTrack()->itemID);
        }
        // (2026-12-26, c3-2) the playhead comes back to exactly this place after the take, whatever the engine does before it (count-in,
        // pre-roll, the cycle's or the punch's start). Within 2 ms of the last place it is that place (the engine settles after a stop)
        const bool wasStopped = ! t.isPlaying();
        if (wasStopped)
        {
            if (lastLocate && std::abs ((t.getPosition() - *lastLocate).inSeconds()) < 0.002) t.setPosition (*lastLocate);
            else lastLocate = t.getPosition();
            stoppedAt.reset();
            locateMs = Time::getMillisecondCounterHiRes();
            ignoreLocatesUntil = 0;
        }
        const int bars = (int) e.state.getProperty ("maxPreRoll", 0);
        finishTakes();                           // (a take stopped just now: the timer has not cut it yet)
        watchTakes();
        sawRecording = false;
        // (2026-12-26, commands-15) not with the cycle on: the engine records from the cycle's start, and the part before the
        // playhead was hidden as if it were the pre-roll
        if (bars > 0 && ! t.isPlaying() && ! e.recordingPunchInOut.get() && ! t.looping.get())
        {
            auto& ts = e.tempoSequence;
            auto origin = t.getPosition();
            auto b = ts.toBeats (origin).inBeats();
            auto bpb = (double) ts.getTimeSigAt (origin).numerator.get();
            auto start = ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, b - bars * bpb)));
            if (start < origin)
            {
                preRollOrigin = origin; preRollSerial = (int64) project.editSerial;
                clipsBeforeRecording.clear();
                for (auto at : te::getAudioTracks (e)) for (auto c : at->getClips()) clipsBeforeRecording.insert (c->itemID.getRawID());
                t.setPosition (start);
            }
        }
        t.keepMidiFrom = preRollOrigin;          // (2026-12-26, app-1-9) what is played in the pre-roll is not kept
        t.record (false);
        t.keepMidiFrom.reset();
        // (session-2) it could not begin (no input, a read-only drive): the playhead goes back to where it was
        if (wasStopped && ! t.isPlaying() && ! t.isRecording())
        {
            preRollOrigin.reset();
            t.setPosition (*lastLocate);
        }
        if (t.isRecording()) wasPlaying = true;        // (a take shorter than the 10 Hz poll comes back too)
        else disarmAfterTake();
    }

private:
    // (2026-12-26, ideas-A 6) R with nothing armed: the selected audio track is armed for this one take. Not a folder, an instrument, a bus,
    // a frozen or a record-safe track
    std::optional<std::pair<int64, te::EditItemID>> armedForTake;
    bool armSelected()
    {
        auto say = [] (const String& s) { if (TrackHelpers::armStatus) TrackHelpers::armStatus (s); return false; };
        auto* at = project.masterSelected ? nullptr : project.selectedAudioTrack();
        if (at == nullptr || TrackHelpers::isInstrumentTrack (*at) || at->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() != nullptr)
            return say ("Nothing is armed: click R on the track you want to record");
        if (RecSafe::is (*at)) return say (at->getName() + " is record safe: Cmd-click its R, or arm another track");
        if (at->isFrozen (te::Track::anyFreeze)) return say (at->getName() + " is frozen: unfreeze it to record");
        if (! TrackHelpers::giveInputForArm (*at)) return false;        // (it says why)
        StringArray from;
        for (auto in : at->edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, *at, 0))
            {
                in->setRecordingEnabled (at->itemID, true);
                if (in->isRecordingActive (at->itemID)) from.add (in->getInputDevice().getName());
            }
        if (from.isEmpty()) return say ("Nothing is armed: click R on the track you want to record");
        say ("Recording onto " + at->getName() + " (" + from.joinIntoString (", ") + "). Its R goes off after the take");
        return true;
    }
    void disarmAfterTake()
    {
        const auto mine = std::exchange (armedForTake, std::nullopt);
        if (! mine || mine->first != (int64) project.editSerial) return;
        if (auto* at = te::findAudioTrackForID (project.getEdit(), mine->second))
            for (auto in : at->edit.getAllInputDevices())
                if (te::isOnTargetTrack (*in, *at, 0)) in->setRecordingEnabled (at->itemID, false);
    }

    bool wasRecording = false;
    std::optional<te::TimePosition> preRollOrigin;
    int64 preRollSerial = 0;
    std::set<uint64> clipsBeforeRecording;
    bool sawRecording = false;

    // after a pre-rolled recording: the new clips start where the recording was started
    void finishPreRoll()
    {
        auto origin = *preRollOrigin;
        preRollOrigin.reset();
        if (preRollSerial != (int64) project.editSerial) return;      // (another project is open now: its clips are not the take)
        auto& e = project.getEdit();
        Array<te::Clip::Ptr> gone;
        for (auto at : te::getAudioTracks (e))
            for (auto c : at->getClips())
                if (clipsBeforeRecording.count (c->itemID.getRawID()) == 0)
                {
                    auto pos = c->getPosition();
                    if (pos.getStart() >= origin) continue;
                    // (2026-12-26, app-1-8) stopped in the pre-roll: a clip lay in front of the place he wanted (its file stays on the disk)
                    if ((pos.getEnd() - origin).inSeconds() < 0.01) gone.add (c);
                    else c->setStart (origin, true, false);
                }
        for (auto& c : gone) c->removeFromParent();
        clipsBeforeRecording.clear();
    }

    // (2026-12-26, app-1-12) the clips a recording made. With "Overlapping clips: layer them" off a take cuts what is under it, as a moved
    // clip does, in the take's own undo step: called while the recording stops
    struct TakeWatch : te::TransportControl::Listener
    {
        TopBar& bar;
        TakeWatch (TopBar& b) : bar (b) {}
        void recordingFinished (te::InputDeviceInstance&, te::EditItemID, const ReferenceCountedArray<te::Clip>& clips) override { for (auto c : clips) bar.takes.addIfNotAlreadyThere (c->itemID); }
        void recordingStopped (te::SyncPoint, bool) override { bar.finishTakes(); }
    } takeWatch { *this };
    Array<te::EditItemID> takes;               // (by their ids: the project may be closed under a take)
    std::optional<int64> watchedSerial;

    void watchTakes()
    {
        if (watchedSerial == (int64) project.editSerial) return;
        watchedSerial = (int64) project.editSerial;
        takes.clear();
        project.getEdit().getTransport().addListener (&takeWatch);
    }
    void finishTakes()
    {
        if (preRollOrigin) finishPreRoll();
        Array<te::Clip::Ptr> made;
        if (watchedSerial == (int64) project.editSerial)
            for (auto& id : takes) if (auto* c = te::findClipForID (project.getEdit(), id)) made.add (c);
        takes.clear();
        if (! made.isEmpty() && onTake) onTake (made);
    }

    void timerCallback() override
    {
        auto& e = project.getEdit();
        auto& t = e.getTransport();
        if (preRollOrigin)
        {
            if (t.isRecording()) sawRecording = true;
            else if (sawRecording) { sawRecording = false; finishPreRoll(); }
        }
        watchTakes();
        if (armedForTake && ! t.isRecording()) disarmAfterTake();
        if (! takes.isEmpty() && ! t.isRecording()) finishTakes();      // (R taken off one of the tracks: no "stopped" is told)
        if (std::exchange (wasRecording, t.isRecording()) && ! wasRecording) project.followSelectionWithMidi();      // (2026-12-26, session-21)
        playB.setToggleState (t.isPlaying(), dontSendNotification);
        recB.setToggleState (t.isRecording(), dontSendNotification);
        loopB.setToggleState (t.looping.get(), dontSendNotification);
        clickB.setToggleState (e.clickTrackEnabled.get(), dontSendNotification);
        countB.setToggleState (e.getCountInMode() != te::Edit::CountIn::none, dontSendNotification);
        punchB.setToggleState (e.recordingPunchInOut.get(), dontSendNotification);
        lowLatB.setToggleState (TrackHelpers::lowLatencyOn (e), dontSendNotification);
        // a position change while stopped that we didn't cause = the user located somewhere
        auto pos = t.getPosition();
        auto now = Time::getMillisecondCounterHiRes();
        // stopped by anything else (FaderPort, keyboard controller, end of a recording...): return too
        if (wasPlaying && ! t.isPlaying() && now >= ignoreLocatesUntil)
        {
            if (Settings::get().getBoolValue ("returnOnStop", true) && lastLocate) t.setPosition (*lastLocate);
            pos = t.getPosition();
            stoppedAt = pos;
            ignoreLocatesUntil = now + 400.0;
        }
        // Settings > Playback: stop at the end of the project (not while cycling or recording)
        if (t.isPlaying() && ! t.looping.get() && ! t.isRecording() && Settings::get().getBoolValue ("playback.stopAtEnd", false))
        {
            auto len = project.getEdit().getLength();
            if (len.inSeconds() > 0.5 && pos.inSeconds() > len.inSeconds() + 0.25)
            {
                stopAndReturn();
                pos = t.getPosition();
            }
        }
        wasPlaying = t.isPlaying();
        if (! t.isPlaying())
        {
            // just after a stop the engine settles by a few samples: followed; a real move (a click) is a locate even then
            if (now < ignoreLocatesUntil && stoppedAt && std::abs ((pos - *stoppedAt).inSeconds()) < 0.05) stoppedAt = pos;
            else if (pos != lastSeen && ! (stoppedAt && std::abs ((pos - *stoppedAt).inSeconds()) < 0.05)) { lastLocate = pos; stoppedAt.reset(); locateMs = now; }
        }
        else
        {
            // a jump while playing (click on the ruler / lane) that isn't the cycle wrapping around, nor a recording's count-in (2026-12-26,
            // c3-2: every take began a bar earlier; a click stops a recording anyway)
            auto expected = lastSeen.inSeconds() + (now - lastTick) / 1000.0;
            auto jump = std::abs (pos.inSeconds() - expected) > 0.35;
            auto wrap = t.looping.get() && std::abs ((pos - t.getLoopRange().getStart()).inSeconds()) < 0.35;
            if (jump && ! wrap && ! t.isRecording()) { lastLocate = pos; locateMs = now; }
            if (! lastLocate) lastLocate = pos;
        }
        {
            // when the clip selection / the marquee last changed (the play-from rules compare it with the last locate)
            uint64 h = 0; for (auto c : project.getSelection().getItemsOfType<te::Clip>()) h = h * 31 + (uint64) (pointer_sized_uint) c;
            if ((int64) h != selHash) { selHash = (int64) h; if (h != 0) selMs = now; }
            const auto mq = project.getEdit().state.getProperty ("maxMarqueeStart").toString();
            if (mq != marqueeSeen) { marqueeSeen = mq; if (mq.isNotEmpty()) marqueeMs = now; }
        }
        lastSeen = pos;
        lastTick = now;
        quickFx.onClick = [this] { if (onQuickFx) onQuickFx(); };
        maxAi.onClick = [this] { if (onMaxAI) onMaxAI(); };
        leftGate.add (t.isPlaying()).add (t.isRecording()).add (getWidth());
        if (leftGate.changed (1000.0)) repaint (getLocalBounds().removeFromLeft (220));
    }
};
