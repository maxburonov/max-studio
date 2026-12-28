#pragma once
#include "ActionList.h"
// included from Main.cpp (after Dialogs.h)

//==============================================================================
// Keyboard shortcuts at a glance (Help > Keyboard Shortcuts, Cmd+/): every command that has a key, grouped by
// what it works on, in columns; type to filter ("zoom", "split", "cmd+d"). The keys come from the live key map,
// so the keys you changed show up as they are.
class ShortcutSheet : public Component, private ChangeListener, private ScrollBar::Listener
{
public:
    explicit ShortcutSheet (ApplicationCommandManager& cm) : commands (cm)
    {
        search.setTextToShowWhenEmpty (String ("Filter: a command or a key (zoom, split, ") + (SystemStats::getOperatingSystemType() & SystemStats::MacOSX ? "cmd+d)" : "ctrl+d)"), P().text3);
        commands.getKeyMappings()->addChangeListener (this);       // (2026-12-26, commands-24: a key changed while the sheet is open)
        bar.addListener (this); bar.setAutoHide (true);
        addAndMakeVisible (bar);
        search.setColour (TextEditor::backgroundColourId, P().bg0);
        search.setColour (TextEditor::outlineColourId, P().line);
        search.setFont (FontOptions (UI::fs (13.0f))); UI::styleField (search);
        search.onTextChange = [this] { collect(); repaint(); };
        addAndMakeVisible (search);
        collect();
        setSize (1280, 760);
    }

    ~ShortcutSheet() override { commands.getKeyMappings()->removeChangeListener (this); }

    struct Row { String name, keys; };
    struct Group { String name; std::vector<Row> rows; };

    // what the sheet shows (also for the tests)
    const std::vector<Group>& groups() const { return shown; }

    void collect()
    {
        const auto words = KeyImport::searchWords (search.getText());
        std::map<String, Group> byCat;
        StringArray order;
        auto* km = commands.getKeyMappings();
        for (auto id : getAll())
        {
            auto* info = commands.getCommandForID (id);
            if (info == nullptr || info->shortName.isEmpty()) continue;
            Array<KeyPress> keys = km != nullptr ? km->getKeyPressesAssignedToCommand (id) : info->defaultKeypresses;
            StringArray ks;
            for (auto& k : keys) ks.add (pretty (k));
            ks.addArray (ContextKeys::textFor (id));            // the shortcuts of one place too
            if (ks.isEmpty()) continue;
            keys.addArray (ContextKeys::keysFor (id));
            Row r { info->shortName.trimCharactersAtEnd (String (CharPointer_UTF8 ("\xe2\x80\xa6")) + "."), ks.joinIntoString (" / ") };
            const auto hay = (r.name + " " + r.keys).toLowerCase();
            bool ok = true;
            for (auto& w : words) ok = ok && (hay.contains (w) || KeyImport::matchesKeys (keys, w));
            if (! ok) continue;
            auto cat = info->categoryName.isEmpty() ? String ("Other") : UI::categoryText (info->categoryName);
            if (! order.contains (cat)) order.add (cat);
            byCat[cat].name = cat;
            byCat[cat].rows.push_back (r);
        }
        shown.clear();
        for (auto& c : order) shown.push_back (byCat[c]);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (17.0f), Font::bold));
        g.drawText ("Keyboard Shortcuts", 20, 14, 300, 24, Justification::centredLeft);
        int total = 0; for (auto& gr : shown) total += (int) gr.rows.size();
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (String (total) + " shortcuts" + String (CharPointer_UTF8 (" \xc2\xb7 your own keys included")),
                    20, 38, 420, 16, Justification::centredLeft);

        // groups flow down the columns; the rows get as tight as needed to show everything
        const int cols = jmax (1, (getWidth() - 40) / 290);
        const float colW = (getWidth() - 40.0f - (cols - 1) * 20.0f) / cols;
        const float top = 72.0f;
        float bottom = getHeight() - 12.0f;
        auto layout = [&] (float rowH, bool draw)
        {
            int col = 0; float y = top;
            const float head = rowH + 2.0f;
            auto x0 = [&] { return 20.0f + col * (colW + 20.0f); };
            for (auto& gr : shown)
            {
                const float need = head + rowH * jmin<int> (3, (int) gr.rows.size());
                if (y + need > bottom && y > top) { ++col; y = top; }
                if (col >= cols) return false;
                if (draw)
                {
                    g.setColour (c.text); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));       // (2026-12-26, design-15: deep blue ink was 2.7 : 1)
                    g.drawText (gr.name, Rectangle<float> (x0(), y, colW, head - 4.0f), Justification::centredLeft);
                }
                y += head;
                for (auto& r : gr.rows)
                {
                    if (y + rowH > bottom) { ++col; y = top; if (col >= cols) return false; }
                    if (draw)
                    {
                        const float fs = jmin (12.0f, rowH * 0.6f);
                        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (fs)));
                        // (2026-12-26, design-22) the keys take what the name leaves: "Slip Contents" ended in three dots
                        const float nameW = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (fs)), r.name) + 14.0f;
                        auto keyW = jmin (jmax (colW * 0.55f, colW - nameW), (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (fs - 1.0f), Font::bold), r.keys) + 14.0f);
                        g.drawText (r.name, Rectangle<float> (x0(), y, colW - keyW - 6.0f, rowH), Justification::centredLeft, true);
                        auto kb = Rectangle<float> (x0() + colW - keyW, y + 1.5f, keyW, rowH - 3.0f);
                        g.setColour (c.bg3); g.fillRoundedRectangle (kb, 4.0f);
                        g.setColour (c.line); g.drawRoundedRectangle (kb.reduced (0.5f), 4.0f, 1.0f);
                        g.setColour (c.text); g.setFont (FontOptions (UI::fs (fs - 1.0f), Font::bold));
                        g.drawText (r.keys, kb, Justification::centred, true);
                    }
                    y += rowH;
                }
                y += rowH * 0.5f;
            }
            return true;
        };
        float rowH = 21.0f;
        while (rowH > 13.0f && ! layout (rowH, false)) rowH -= 0.5f;
        // (2026-12-26, commands-24) a small window: the columns get longer than the window and the wheel / the bar moves them
        const float seen = bottom - top;
        while (! layout (rowH, false) && bottom < 20000.0f) bottom += 40.0f;
        setScroll (seen, bottom - top);
        {
            Graphics::ScopedSaveState keep (g);
            g.reduceClipRegion (0, (int) top - 4, getWidth(), getHeight() - (int) top + 4);
            g.addTransform (AffineTransform::translation (0.0f, (float) -bar.getCurrentRangeStart()));
            layout (rowH, true);
        }
        if (shown.empty())
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText ("No shortcut matches", getLocalBounds().withTrimmedTop (60), Justification::centred);
        }
    }

    void resized() override { search.setBounds (getWidth() - 340, 16, 320, 28); bar.setBounds (getWidth() - 14, 72, 10, jmax (0, getHeight() - 84)); }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (! bar.isVisible()) return; bar.mouseWheelMove (e.getEventRelativeTo (&bar), w); }

    static String pretty (const KeyPress& k) { return UI::keyText (k); }

private:
    ScrollBar bar { true };
    void scrollBarMoved (ScrollBar*, double) override { repaint(); }
    void changeListenerCallback (ChangeBroadcaster*) override { collect(); repaint(); }
    float seenH = 0, wholeH = 0;
    void setScroll (float seen, float whole)
    {
        if (std::abs (seen - seenH) < 0.5f && std::abs (whole - wholeH) < 0.5f) return;
        seenH = seen; wholeH = whole;
        MessageManager::callAsync ([sp = SafePointer<ShortcutSheet> (this), seen, whole]      // (called from paint)
        {
            if (sp == nullptr) return;
            sp->bar.setRangeLimits (0.0, whole);
            sp->bar.setCurrentRange (jlimit (0.0, (double) jmax (0.0f, whole - seen), sp->bar.getCurrentRangeStart()), seen);
            sp->bar.setSingleStepSize (30.0);
        });
    }
    Array<CommandID> getAll() const
    {
        Array<CommandID> ids;
        for (auto& cat : commands.getCommandCategories())
            for (auto id : commands.getCommandsInCategory (cat)) ids.add (id);
        return ids;
    }

    ApplicationCommandManager& commands;
    // (2026-12-26, app-8-3) opens ready to type: a typed word ran as shortcuts on the song
    void parentHierarchyChanged() override { if (isShowing()) MessageManager::callAsync ([sp = SafePointer<ShortcutSheet> (this)] { if (sp != nullptr && sp->isShowing()) sp->search.grabKeyboardFocus(); }); }
    TextEditor search;
    std::vector<Group> shown;
};
