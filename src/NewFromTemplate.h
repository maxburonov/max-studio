#pragma once
// "New from Template" window: cards instead of a plain menu (design/new_from_template_v1.png, approved by the user 2026-12-01 06:25).
// Empty project (no tracks), Beat starter, then every template the user saved (its saved picture and track count). Click selects,
// double click or Create makes the project, Cancel / Esc closes. Included from Main.cpp after StartupWindow.h (StartupData).
#include "StartupWindow.h"

struct NewFromTemplatePanel : public Component
{
    struct Item { int kind = 0; File file; String tag, title, text; StringArray chips; Image picture; };   // kind: 0 empty, 1 Beat starter, 2 a template file
    using Create = std::function<void (int kind, const File& file)>;

    explicit NewFromTemplatePanel (Create c) : create (std::move (c))
    {
        items.push_back ({ 0, {}, "Built in", "Empty project", "No tracks. Add what you need.", { "0 tracks" }, {} });
        items.push_back ({ 1, {}, "Built in", "Beat starter", "A 140 BPM drum groove.", { "Drums", "808", "Synth" }, {} });
        auto files = Settings::templatesDir().findChildFiles (File::findFiles, false, "*.maxs");
        files.sort();
        for (auto& f : files)
        {
            const auto info = StartupData::read (f, false);
            Item it; it.kind = 2; it.file = f; it.tag = "Your template"; it.title = f.getFileNameWithoutExtension(); it.picture = info.picture;
            it.text = info.read && info.tempo.isNotEmpty() ? StartupData::facts (info) : String ("Your own template.");
            if (info.tracks > 0) it.chips.add (String (info.tracks) + (info.tracks == 1 ? " track" : " tracks"));
            items.push_back (std::move (it));
        }
        selected = 1;                                                    // (as in the mockup, until he has chosen once)
        {
            const auto last = Settings::get().getValue ("newFromTemplateLast", "");   // the last choice is remembered (user 2026-12-02 plan)
            for (int i = 0; i < (int) items.size(); ++i) if (last.isNotEmpty() && keyOf (items[(size_t) i]) == last) selected = i;
        }
        addAndMakeVisible (cancelB); addAndMakeVisible (createB);
        cancelB.setButtonText ("Cancel"); createB.setButtonText ("Create");
        createB.setColour (TextButton::buttonColourId, P().accent); createB.setColour (TextButton::textColourOffId, Colours::white);
        cancelB.setColour (TextButton::buttonColourId, P().bg3);    cancelB.setColour (TextButton::textColourOffId, P().text);
        cancelB.onClick = [this] { close(); };
        createB.onClick = [this] { make(); };
        const int rows = jlimit (1, 2, ((int) items.size() + cols - 1) / cols);
        setSize (winW, headerH + 20 + rows * cardH + (rows - 1) * gap + 20 + footerH);
        setWantsKeyboardFocus (true);
    }

    void visibilityChanged() override { if (isShowing()) grabKeyboardFocus(); }

    //==============================================================================
    void paint (Graphics& g) override
    {
        const auto& c = P();
        g.fillAll (c.bg1);
        // header
        g.setColour (c.text);  g.setFont (FontOptions (UI::fs (16.0f), Font::bold));
        g.drawText ("New from template", 22, 0, 240, headerH, Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText ("pick a start, press Create", 22 + 188, 0, 300, headerH, Justification::centredLeft);
        g.setColour (c.line); g.fillRect (0, headerH - 1, getWidth(), 1);
        // the cards (scrolled when there are more than two rows)
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (gridArea());
            for (int i = 0; i < (int) items.size(); ++i) paintCard (g, i, cardRect (i));
        }
        // footer
        auto f = getLocalBounds().removeFromBottom (footerH);
        g.setColour (c.bg0.withAlpha (0.55f)); g.fillRect (f);
        g.setColour (c.line); g.fillRect (f.removeFromTop (1));
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.5f)));
        const String sel = "Selected: ";
        g.drawText (sel, 22, f.getY(), 80, f.getHeight(), Justification::centredLeft);
        const int sw = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), sel);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        if (isPositiveAndBelow (selected, (int) items.size()))
            g.drawText (items[(size_t) selected].title, 22 + sw, f.getY(), getWidth() - 340 - sw, f.getHeight(), Justification::centredLeft, true);
    }

    void resized() override
    {
        auto f = getLocalBounds().removeFromBottom (footerH).reduced (22, 0);
        createB.setBounds (f.removeFromRight (96).withSizeKeepingCentre (96, 34));
        f.removeFromRight (10);
        cancelB.setBounds (f.removeFromRight (88).withSizeKeepingCentre (88, 34));
    }

    //==============================================================================
    void mouseMove (const MouseEvent& e) override { setHover (cardAt (e.getPosition())); }
    void mouseExit (const MouseEvent&) override { setHover (-1); }
    void mouseDown (const MouseEvent& e) override { if (auto i = cardAt (e.getPosition()); i >= 0) { selected = i; repaint(); } }
    void mouseDoubleClick (const MouseEvent& e) override { if (auto i = cardAt (e.getPosition()); i >= 0) { selected = i; make(); } }
    Wheel::Pixels wheelY;           // (2026-12-26, control-3)
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
    {
        const int total = contentHeight(), view = gridArea().getHeight();
        if (total <= view) return;
        scroll = jlimit (0, total - view, scroll - wheelY.take (w.deltaY * 260.0));
        repaint();
    }
    bool keyPressed (const KeyPress& k) override
    {
        const int n = (int) items.size();
        if (k == KeyPress::returnKey) { make(); return true; }
        int d = k == KeyPress::leftKey ? -1 : k == KeyPress::rightKey ? 1 : k == KeyPress::upKey ? -cols : k == KeyPress::downKey ? cols : 0;
        if (d == 0) return false;
        selected = jlimit (0, n - 1, selected + d);
        const auto r = cardRect (selected), g = gridArea();                       // keep the selected card in view
        if (r.getY() < g.getY()) scroll -= g.getY() - r.getY() + 20; else if (r.getBottom() > g.getBottom()) scroll += r.getBottom() - g.getBottom() + 20;
        scroll = jlimit (0, jmax (0, contentHeight() - g.getHeight()), scroll);
        repaint();
        return true;
    }

private:
    static constexpr int winW = 720, headerH = 58, footerH = 70, cardH = 262, gap = 14, cols = 3, thumbH = 96;
    std::vector<Item> items;
    Create create;
    int selected = 1, hover = -1, scroll = 0;
    TextButton cancelB, createB;

    static String keyOf (const Item& it) { return it.kind == 0 ? "empty" : it.kind == 1 ? "starter" : "file:" + it.file.getFileName(); }
    Rectangle<int> gridArea() const { return { 0, headerH, getWidth(), getHeight() - headerH - footerH }; }
    int contentHeight() const { const int rows = ((int) items.size() + cols - 1) / cols; return 20 + rows * cardH + (rows - 1) * gap + 20; }
    Rectangle<int> cardRect (int i) const
    {
        const int cw = (winW - 44 - (cols - 1) * gap) / cols;
        return { 22 + (i % cols) * (cw + gap), headerH + 20 + (i / cols) * (cardH + gap) - scroll, cw, cardH };
    }
    int cardAt (Point<int> p) const
    {
        if (! gridArea().contains (p)) return -1;
        for (int i = 0; i < (int) items.size(); ++i) if (cardRect (i).contains (p)) return i;
        return -1;
    }
    void setHover (int i) { if (i != hover) { hover = i; repaint(); } }
    void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }
    void make()
    {
        if (! isPositiveAndBelow (selected, (int) items.size())) return;
        const auto it = items[(size_t) selected];
        Settings::get().setValue ("newFromTemplateLast", keyOf (it)); Settings::get().saveIfNeeded();
        close();
        if (create) MessageManager::callAsync ([cb = create, kind = it.kind, f = it.file] { cb (kind, f); });   // (after the window is gone)
    }

    void paintCard (Graphics& g, int i, Rectangle<int> r) const
    {
        const auto& c = P(); const auto& it = items[(size_t) i];
        const bool on = i == selected, hot = i == hover;
        auto rf = r.toFloat();
        if (on) { g.setColour (c.accent.withAlpha (0.20f)); g.drawRoundedRectangle (rf.expanded (2.0f), 14.0f, 3.0f); }
        g.setColour (on ? c.bg2.overlaidWith (c.accent.withAlpha (0.12f)) : hot ? c.bg2.brighter (0.06f) : c.bg2);
        g.fillRoundedRectangle (rf, 12.0f);
        g.setColour (on ? c.accent : c.line); g.drawRoundedRectangle (rf.reduced (0.75f), 12.0f, 1.5f);

        // the picture
        auto t = r.reduced (14, 14).withHeight (thumbH);
        g.setColour (c.bg0); g.fillRoundedRectangle (t.toFloat(), 8.0f);
        {
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addRoundedRectangle (t.toFloat(), 8.0f); g.reduceClipRegion (clip, AffineTransform());           // (the picture stays inside its box)
            if (it.picture.isValid()) g.drawImage (it.picture, t.toFloat(), RectanglePlacement::centred | RectanglePlacement::fillDestination);
            else if (it.kind == 0)
            {
                g.setColour (c.text3.withAlpha (0.6f)); g.setFont (FontOptions (UI::fs (30.0f)));
                g.drawText ("+", t, Justification::centred);
            }
            else
            {
                // bars standing for tracks (the colours follow the name, so every template looks its own)
                static const uint32 cols5[] = { 0xffff3d2e, 0xffff7a1a, 0xff7c4dff, 0xff2f8cff, 0xffff3d9a, 0xff1fd16a };
                const int seed = it.kind == 1 ? 0 : (int) (it.title.hashCode() & 0x7fffffff);
                for (int k = 0; k < 5; ++k)
                {
                    const int w = 40 + ((seed >> (k * 3)) + k * 17) % 45;                    // percent of the box
                    const int x = k % 2 == 0 ? 0 : 20 + (seed >> (k + 2)) % 15;
                    auto bar = Rectangle<float> (t.getX() + 10 + (t.getWidth() - 20) * x / 100.0f, t.getY() + 12.0f + k * 16.0f, (t.getWidth() - 20) * (float) w / 100.0f * 0.9f, 9.0f);
                    g.setColour (Colour (cols5[(k + (it.kind == 1 ? 0 : seed % 6)) % 6]).withAlpha (0.95f)); g.fillRoundedRectangle (bar, 3.0f);
                }
            }
        }
        g.setColour (c.line); g.drawRoundedRectangle (t.toFloat().reduced (0.5f), 8.0f, 1.0f);

        // the words (short: a long name is cut with ...)
        int y = t.getBottom() + 12;
        Font tagF (FontOptions (UI::fs (9.5f), Font::bold)); tagF.setExtraKerningFactor (0.12f);
        g.setColour (c.text3); g.setFont (tagF);
        g.drawText (it.tag, r.getX() + 14, y, r.getWidth() - 28, 14, Justification::centredLeft, true);
        y += 18;
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
        g.drawText (it.title, r.getX() + 14, y, r.getWidth() - 28, 20, Justification::centredLeft, true);
        y += 22;
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawFittedText (it.text, r.getX() + 14, y, r.getWidth() - 28, 34, Justification::topLeft, 2, 1.0f);
        // the chips along the bottom edge
        int x = r.getX() + 14; const int cy = r.getBottom() - 14 - 20;
        g.setFont (FontOptions (UI::fs (11.0f)));
        for (auto& chip : it.chips)
        {
            const int w = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), chip) + 18;
            if (x + w > r.getRight() - 14) break;
            g.setColour (c.bg3); g.fillRoundedRectangle ((float) x, (float) cy, (float) w, 20.0f, 10.0f);
            g.setColour (c.text); g.drawText (chip, x, cy, w, 20, Justification::centred);
            x += w + 5;
        }
    }
};
