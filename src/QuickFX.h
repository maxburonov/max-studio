#pragma once
#include "Session.h"
#include "bridge/BridgeProtocol.h"

//==============================================================================
// Quick FX
//  palette mode : search + plugins as BUTTONS (your Quick FX favourites; while
//                 typing, matching plugins also appear as buttons).
//                 click = insert after the last plugin of the selected track
//                 ⌥-click = all selected tracks · ⌘-click = add/remove favourite
//  slot mode    : search + sortable list (Name / Maker / Type / Format) for an
//                 empty insert slot or the instrument slot.
//==============================================================================
// Some VST3 bundles (Waves "WaveShell", other shells with hundreds of plugins inside)
// don't come back from the separate scan process. This scans every VST3 bundle that
// has nothing in the list yet directly in Max Studio, one bundle at a time, showing
// what it's doing, then says what it found.
struct MissingVst3Scan : public Component, private Timer
{
    static void start (te::Engine& e)
    {
        auto* s = new MissingVst3Scan (e);
        if (s->files.isEmpty())
        {
            delete s;
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plugins", "Every VST3 bundle is already in the list.");
            return;
        }
        DialogWindow::LaunchOptions o;
        o.dialogTitle = "Scanning VST3";
        o.dialogBackgroundColour = P().bg2;
        o.useNativeTitleBar = true;
        o.content.setOwned (s);
        o.launchAsync();
    }

    MissingVst3Scan (te::Engine& e) : engine (e)
    {
        auto& pm = engine.getPluginManager();
        for (int i = 0; i < pm.pluginFormatManager.getNumFormats(); ++i)
        {
            if (pm.pluginFormatManager.getFormat (i)->getName() == "VST3") format = pm.pluginFormatManager.getFormat (i);
            if (pm.pluginFormatManager.getFormat (i)->getName() == MaxBridge::formatName (MaxBridge::vst3)) intelFormat = pm.pluginFormatManager.getFormat (i);
        }
        if (format != nullptr)
        {
            auto known = pm.knownPluginList.getTypes();
            for (auto& path : format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false))
            {
                bool have = false;
                for (auto& d : known) if (d.fileOrIdentifier == path) { have = true; break; }
                if (! have) files.add (path);
            }
        }
        setSize (460, 120);
        startTimer (300);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        auto r = getLocalBounds().reduced (16);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText ("Scanning " + String (jmin (index + 1, files.size())) + " of " + String (files.size()), r.removeFromTop (20), Justification::centredLeft);
        g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText (File (files[jmin (index, files.size() - 1)]).getFileName(), r.removeFromTop (20), Justification::centredLeft, true);
        r.removeFromTop (10);
        auto bar = r.removeFromTop (6).toFloat();
        g.setColour (P().bg0); g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (P().accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) index / (float) jmax (1, files.size())), 3.0f);
        g.setColour (P().text3); g.drawText ("Found " + String (added) + " plugin(s) so far", r.removeFromTop (22), Justification::centredLeft);
    }

    void timerCallback() override
    {
        stopTimer();
        if (index >= files.size() || format == nullptr) { finish(); return; }
        auto& list = engine.getPluginManager().knownPluginList;
        auto f = files[index];
        list.removeFromBlacklist (f);
        OwnedArray<PluginDescription> found;
        // an Intel-only bundle goes through Max Bridge (Rosetta); the rest in this process, on the message thread
        auto* fmt = (intelFormat != nullptr && MaxBridge::needsBridge (File (f))) ? intelFormat : format;
        list.scanAndAddFile (f, true, found, *fmt);
        added += found.size();
        if (found.isEmpty()) failed.add (File (f).getFileName());
        ++index;
        repaint();
        startTimer (30);
    }

    void finish()
    {
        String msg = "Added " + String (added) + " plugin(s).";
        if (! failed.isEmpty())
            msg << "\n\nNothing found in:\n" << failed.joinIntoString ("\n").substring (0, 1500)
                << "\n\nIf these are shell plug-ins (one file that holds many, as some makers ship them), open that maker's licence manager, make sure the licences are activated, then try again.";
        AlertWindow::showMessageBoxAsync (added > 0 ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon, "VST3 scan", msg);
        if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0);
    }

    te::Engine& engine;
    AudioPluginFormat* format = nullptr, *intelFormat = nullptr;
    StringArray files, failed;
    int index = 0, added = 0;
};

class QuickFXPalette : public Component, private TextEditor::Listener, private ListBoxModel
{
public:
    std::function<void (const PluginChoice&)> onChoose;     // set: picking calls this instead of inserting on the track
    enum class Mode { palette, slot };
    // Quick Instrument (the second tab): makes a new instrument track with the instrument (set by the main window)
    static inline std::function<te::Track* (const String& name)> newInstrumentTrack;
    bool instruments = Settings::get().getBoolValue ("quickFxTab", false);      // the Quick Instrument tab is open

    QuickFXPalette (Project& p, Mode m, te::Track* target, int slot)
        : project (p), mode (m), targetTrack (target), targetSlot (slot)
    {
        all = PluginChoice::all (project.engine, true);
        if (mode != Mode::palette) instruments = (targetSlot == 0);        // the instrument slot pins to Quick Instrument

        addAndMakeVisible (search);
        search.addListener (this);
        search.setFont (FontOptions (UI::fs (15.0f)));
        search.setIndents (12, 8);
        search.onReturnKey = [this] { activateCurrent (ModifierKeys::getCurrentModifiers()); };
        search.onEscapeKey = [this] { close(); };
        search.addKeyListener (&navKeys);     // arrows from the search box walk the results

        addAndMakeVisible (hint);
        String what = mode == Mode::slot ? (slot == 0 ? String ("Search instruments") : "Search plugins for slot " + String (slot))
                                         : "Search plugins for " + (target == nullptr ? String ("Master") : target->getName());
        hint.setText (what + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6  (name, maker or type)")), dontSendNotification);
        if (mode == Mode::palette && instruments) updateHint();
        hint.setColour (Label::textColourId, P().text3);
        hint.setFont (FontOptions (UI::fs (15.0f)));
        hint.setInterceptsMouseClicks (false, false);

        if (mode == Mode::palette)
        {
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&grid, false);
            viewport.setScrollBarsShown (true, false);
            grid.owner = this;
        }
        else
        {
            addAndMakeVisible (list);
            list.setModel (this);
            list.setRowHeight (28);
            list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
        }

        addAndMakeVisible (manage);
        manage.onClick = [this] { showManageMenu(); };
        if (mode == Mode::palette)
        {
            addAndMakeVisible (sortB);
            sortB.setTooltip ("Order of your Quick FX: by type, A-Z, or the order you pinned them");
            sortB.onClick = [this]
            {
                Settings::get().setValue ("quickFxSort", (Settings::get().getIntValue ("quickFxSort", 0) + 1) % 3);
                updateSortButton(); filter();
            };
            updateSortButton();
        }
        if (mode == Mode::palette)
        {
            // only your pinned Quick FX are shown; everything else comes up when you search
            group = "Quick FX";
        }
        filter();
        // resizable from the bottom-right corner; the size is remembered per window type
        constrainer.setSizeLimits (420, 280, 1400, 1100);
        addAndMakeVisible (corner);
        auto key = String (mode == Mode::slot ? "slotSearch" : "quickFx");
        setSize (Settings::get().getIntValue (key + "W", mode == Mode::slot ? 620 : 600),
                 Settings::get().getIntValue (key + "H", mode == Mode::slot ? 440 : 420));
    }

    void parentHierarchyChanged() override { search.grabKeyboardFocus(); }

    std::function<void()> onClose;

    //==============================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg2);
        g.setColour (c.text3);
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));

        if (mode == Mode::palette)
        {
            // the two tabs: Quick FX | Quick Instrument
            {
                auto whole = tabFx.getUnion (tabInst).toFloat();
                g.setColour (c.bg1); g.fillRoundedRectangle (whole, 9.0f);
                g.setColour (c.line); g.drawRoundedRectangle (whole.reduced (0.5f), 9.0f, 1.0f);
                for (int i = 0; i < 2; ++i)
                {
                    const bool on = (i == 1) == instruments;
                    auto tr = (i == 0 ? tabFx : tabInst).toFloat().reduced (2.5f);
                    if (on) { g.setColour (c.accent.withAlpha (0.18f)); g.fillRoundedRectangle (tr, 7.0f); g.setColour (c.accent.withAlpha (0.5f)); g.drawRoundedRectangle (tr, 7.0f, 1.0f); }
                    g.setColour (on ? c.text : c.text3); g.setFont (FontOptions (UI::fs (12.0f), on ? Font::bold : Font::plain));
                    g.drawText (i == 0 ? "Quick FX" : "Quick Instrument", tr, Justification::centred);
                }
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            }
            const String home = instruments ? "QUICK INSTRUMENT" : "QUICK FX";
            String l = search.getText().isNotEmpty() ? String (juce::CharPointer_UTF8 ("RESULTS \xc2\xb7 ")) + String (shown.size())
                     : group != "Quick FX" ? group.toUpperCase() + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + String (shown.size())
                     : home;
            g.drawText (l, sectionLabel, Justification::centredLeft);
            if (search.getText().isEmpty() && favourites().isEmpty() && group == "Quick FX" && ! instruments)
            {
                g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawFittedText (String (juce::CharPointer_UTF8 ("Type to find a plugin; \xe2\x8c\x98-click one to pin it here")),
                                  sectionLabel.withTrimmedLeft (70), Justification::centredLeft, 1, 0.85f);
            }
        }
        else
        {
            g.drawText (targetSlot == 0 ? "INSTRUMENTS" : "PLUGINS  " + String (shown.size()), sectionLabel, Justification::centredLeft);
            // sortable column header
            g.setColour (c.bg1); g.fillRoundedRectangle (header.toFloat(), 4.0f);
            for (int i = 0; i < 4; ++i)
            {
                auto r = columnRect (i, header);
                bool active = sortColumn == i;
                g.setColour (active ? c.text : c.text3);
                g.setFont (FontOptions (UI::fs (10.5f), active ? Font::bold : Font::plain));
                String t = StringArray { "NAME", "MAKER", "TYPE", "FORMAT" }[i];
                if (active) t << (sortAscending ? String (juce::CharPointer_UTF8 ("  \xe2\x96\xb2")) : String (juce::CharPointer_UTF8 ("  \xe2\x96\xbc")));
                g.drawText (t, r.reduced (8, 0), i == 3 ? Justification::centredRight : Justification::centredLeft);
            }
        }

        g.setColour (c.line);
        g.fillRect (footer.withHeight (1));
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        auto txt = mode == Mode::palette
            ? (instruments ? String (juce::CharPointer_UTF8 ("tab Quick FX    click a new track    \xe2\x8c\xa5 on the selected track    \xe2\x8c\x98 pin / unpin    esc close"))
                           : String (juce::CharPointer_UTF8 ("tab instruments    click insert    \xe2\x8c\xa5 all selected tracks    \xe2\x8c\x98 pin / unpin    esc close")))
            : String (juce::CharPointer_UTF8 ("click or \xe2\x86\xb5 insert + open    \xe2\x8c\xa5 all selected tracks    \xe2\x8c\x98\xe2\x86\xb5 pin to Quick FX    click a column to sort"));
        g.drawText (txt, footer.reduced (12, 0), Justification::centredLeft);
    }

    void resized() override
    {
        corner.setBounds (getWidth() - 16, getHeight() - 16, 16, 16);
        corner.toFront (false);
        auto key = String (mode == Mode::slot ? "slotSearch" : "quickFx");
        Settings::get().setValue (key + "W", getWidth());
        Settings::get().setValue (key + "H", getHeight());
        auto r = getLocalBounds().reduced (12);
        tabFx = tabInst = {};
        if (mode == Mode::palette)
        {
            auto tabs = r.removeFromTop (30).withWidth (jmin (r.getWidth(), 320));
            tabFx = tabs.removeFromLeft (tabs.getWidth() / 2); tabInst = tabs;
            r.removeFromTop (8);
        }
        search.setBounds (r.removeFromTop (40));
        hint.setBounds (search.getBounds().reduced (9, 0));
        r.removeFromTop (10);
        footer = r.removeFromBottom (30);
        if (! chips.isEmpty())
        {
            // chips wrap onto as many rows as needed
            int x = r.getX(), y = r.getY(), rowH = 24;
            for (auto* b : chips)
            {
                auto w = GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f), Font::bold), b->getButtonText()) + 20;
                if (x + w > r.getRight()) { x = r.getX(); y += rowH + 4; }
                b->setBounds (x, y, w, rowH);
                x += w + 4;
            }
            r.removeFromTop (y + rowH - r.getY() + 8);
        }
        auto top = r.removeFromTop (22);
        manage.setBounds (top.removeFromRight (120).reduced (0, 1));
        if (mode == Mode::palette) { top.removeFromRight (6); sortB.setBounds (top.removeFromRight (104).reduced (0, 1)); }
        sectionLabel = top;
        r.removeFromTop (6);

        if (mode == Mode::palette)
        {
            viewport.setBounds (r);
            grid.layoutButtons (r.getWidth() - 10);
        }
        else
        {
            header = r.removeFromTop (24).withTrimmedRight (list.getVerticalScrollBar().getWidth());
            r.removeFromTop (2);
            list.setBounds (r);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (tabFx.contains (e.getPosition()))   { setTab (false); return; }
        if (tabInst.contains (e.getPosition())) { setTab (true); return; }
        if (mode == Mode::slot && header.contains (e.getPosition()))
            for (int i = 0; i < 4; ++i)
                if (columnRect (i, header).contains (e.getPosition()))
                {
                    if (sortColumn == i) sortAscending = ! sortAscending;
                    else { sortColumn = i; sortAscending = true; }
                    Settings::get().setValue ("slotSortColumn", sortColumn);
                    Settings::get().setValue ("slotSortAsc", sortAscending);
                    filter();
                    return;
                }
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (mode == Mode::palette && k.isKeyCode (KeyPress::tabKey)) { setTab (! instruments); return true; }
        return navigate (k, false);
    }
    void focusSearch() { search.grabKeyboardFocus(); }

    // Up/Down (and Left/Right in the grid once you're in it) move through the results,
    // Page Up/Down and Home/End jump; Return picks. Typing keeps going to the search box.
    bool navigate (const KeyPress& k, bool fromSearch)
    {
        if (shown.isEmpty()) return false;
        auto last = shown.size() - 1;
        if (mode == Mode::slot)
        {
            last = rows.size() - 1;
            auto row = list.getSelectedRow();
            int page = jmax (1, list.getHeight() / jmax (1, list.getRowHeight()) - 1);
            int to = k.isKeyCode (KeyPress::downKey) ? (row < 0 ? 0 : row + 1)
                   : k.isKeyCode (KeyPress::upKey) ? row - 1
                   : k.isKeyCode (KeyPress::pageDownKey) ? row + page
                   : k.isKeyCode (KeyPress::pageUpKey) ? row - page
                   : (! fromSearch && k.isKeyCode (KeyPress::homeKey)) ? 0
                   : (! fromSearch && k.isKeyCode (KeyPress::endKey)) ? last : INT_MIN;
            if (to == INT_MIN) return false;
            list.selectRow (jlimit (0, last, to));
            list.scrollToEnsureRowIsOnscreen (list.getSelectedRow());
            return true;
        }
        int d = k.isKeyCode (KeyPress::downKey) ? grid.columns : k.isKeyCode (KeyPress::upKey) ? -grid.columns : 0;
        if (d == 0 && (! fromSearch || navActive))
            d = k.isKeyCode (KeyPress::rightKey) ? 1 : k.isKeyCode (KeyPress::leftKey) ? -1 : 0;
        if (d == 0) return false;
        if (! navActive && d > 0) d = 0;                       // first Down just enters the results
        if (navActive && d < 0 && grid.highlight + d < 0 && fromSearch && d == -grid.columns)
        { navActive = false; grid.repaint(); return true; }    // Up from the top row: back to typing
        navActive = true;
        grid.highlight = jlimit (0, last, grid.highlight + d);
        if (isPositiveAndBelow (grid.highlight, grid.rects.size()))
        {
            auto r = grid.rects[grid.highlight];
            auto vy = viewport.getViewPositionY(), vh = viewport.getViewHeight();
            if (r.getY() < vy) viewport.setViewPosition (0, r.getY());
            else if (r.getBottom() > vy + vh) viewport.setViewPosition (0, r.getBottom() - vh);
        }
        grid.repaint();
        return true;
    }

    struct NavKeys : public KeyListener
    {
        QuickFXPalette& o;
        NavKeys (QuickFXPalette& p) : o (p) {}
        bool keyPressed (const KeyPress& k, Component*) override
        {
            // Tab (or Shift+Tab) switches Quick FX <-> Quick Instrument
            if (o.mode == Mode::palette && k.isKeyCode (KeyPress::tabKey)) { o.setTab (! o.instruments); return true; }
            return o.navigate (k, true);
        }
    };
    NavKeys navKeys { *this };
    bool navActive = false;

    // ListBoxModel (slot mode)
    // slot mode: plugins in folders by maker; a search opens every folder that has a match
    struct Row { int item = -1; String maker; int count = 0; };
    Array<Row> rows;
    StringArray openMakers { StringArray::fromTokens (Settings::get().getValue ("slotOpenMakers"), "|", {}) };

    bool searching() const { return search.getText().trim().isNotEmpty(); }

    void buildRows()
    {
        rows.clear();
        std::map<String, Array<int>> byMaker;
        for (int i = 0; i < shown.size(); ++i)
        {
            auto m = shown.getReference (i).maker.trim();
            byMaker[m.isEmpty() ? String ("Other") : m].add (i);
        }
        StringArray makers;
        for (auto& kv : byMaker) makers.add (kv.first);
        makers.sortNatural();
        if (makers.contains ("Max Studio")) { makers.removeString ("Max Studio"); makers.insert (0, "Max Studio"); }
        for (auto& m : makers)
        {
            auto& items = byMaker[m];
            rows.add ({ -1, m, items.size() });
            if (searching() || openMakers.contains (m))
                for (auto i : items) rows.add ({ i, m, 0 });
        }
    }

    void toggleMaker (const String& m)
    {
        if (searching()) return;
        if (openMakers.contains (m)) openMakers.removeString (m); else openMakers.add (m);
        Settings::get().setValue ("slotOpenMakers", openMakers.joinIntoString ("|"));
        auto keep = list.getSelectedRow();
        buildRows();
        list.updateContent();
        list.selectRow (jlimit (0, jmax (0, rows.size() - 1), keep));
        list.repaint();
    }

    int getNumRows() override { return rows.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
    {
        if (! isPositiveAndBelow (row, rows.size())) return;
        auto& c = P();
        auto& rw = rows.getReference (row);
        auto full = Rectangle<int> (0, 0, w, h);
        if (rw.item < 0)
        {
            g.setColour (selected ? c.accent.withAlpha (0.22f) : c.bg1.withAlpha (0.6f));
            g.fillRoundedRectangle (full.toFloat().reduced (2.0f, 1.0f), 6.0f);
            bool open = searching() || openMakers.contains (rw.maker);
            auto r = full.reduced (8, 0);
            g.setColour (c.text2);
            Path tri;
            auto tr = r.removeFromLeft (14).toFloat().withSizeKeepingCentre (8, 8);
            if (open) tri.addTriangle (tr.getX(), tr.getY() + 1, tr.getRight(), tr.getY() + 1, tr.getCentreX(), tr.getBottom() - 1);
            else      tri.addTriangle (tr.getX() + 1, tr.getY(), tr.getRight() - 1, tr.getCentreY(), tr.getX() + 1, tr.getBottom());
            g.fillPath (tri);
            // folder glyph
            auto fr = r.removeFromLeft (22).toFloat().withSizeKeepingCentre (16, 12);
            g.setColour (c.accent.withAlpha (0.85f));
            g.fillRoundedRectangle (fr.withTrimmedTop (2), 2.0f);
            g.fillRoundedRectangle (fr.withWidth (7).withHeight (4), 1.5f);
            g.setColour (selected ? c.accent2 : c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (rw.maker, r.reduced (4, 0), Justification::centredLeft, true);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (String (rw.count), r.reduced (8, 0), Justification::centredRight);
            return;
        }
        auto& ch = shown.getReference (rw.item);
        if (selected) { g.setColour (c.accent.withAlpha (0.22f)); g.fillRoundedRectangle (2.0f, 1.0f, w - 4.0f, h - 2.0f, 6.0f); }
        bool fav = favourites().contains (ch.id);
        auto nameR = columnRect (0, full).withTrimmedLeft (28);
        g.setColour (selected ? c.accent2 : c.text); g.setFont (FontOptions (UI::fs (13.0f)));
        g.drawText ((fav ? String (juce::CharPointer_UTF8 ("\xe2\x98\x85 ")) : String()) + ch.name, nameR.reduced (8, 0), Justification::centredLeft, true);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText (ch.maker, columnRect (1, full).reduced (8, 0), Justification::centredLeft, true);
        g.drawText (ch.category, columnRect (2, full).reduced (8, 0), Justification::centredLeft, true);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (formatOf (ch), columnRect (3, full).reduced (8, 0), Justification::centredRight);
    }

    // a folder opens / closes; a plugin is inserted and opened (arrow keys + return work too)
    void listBoxItemClicked (int row, const MouseEvent& e) override
    {
        if (! isPositiveAndBelow (row, rows.size()) || e.mods.isPopupMenu()) return;
        auto rw = rows[row];
        if (rw.item < 0) toggleMaker (rw.maker);
        else insertChoice (shown[rw.item], e.mods);
    }

private:
    //==============================================================================
    // Button grid (palette mode)
    struct ButtonGrid : public Component
    {
        QuickFXPalette* owner = nullptr;
        int columns = 4, highlight = 0;
        static constexpr int bh = 54, gap = 6;
        Array<Rectangle<int>> rects;

        void layoutButtons (int width)
        {
            columns = jmax (2, width / 140);
            auto bw = (width - gap * (columns - 1)) / columns;
            rects.clear();
            for (int i = 0; i < owner->shown.size(); ++i)
                rects.add ({ (i % columns) * (bw + gap), (i / columns) * (bh + gap), bw, bh });
            setSize (width, jmax (60, ((owner->shown.size() + columns - 1) / columns) * (bh + gap)));
            repaint();
        }

        void paint (Graphics& g) override
        {
            auto& c = P();
            auto favs = owner->favourites();
            for (int i = 0; i < rects.size() && i < owner->shown.size(); ++i)
            {
                auto& ch = owner->shown.getReference (i);
                auto r = rects[i].toFloat();
                bool hi = rects[i].contains (getMouseXYRelative()) && isMouseOver();
                bool sel = i == highlight;
                auto base = colourFor (ch.category);
                g.setColour (hi ? c.bg3.brighter (0.1f) : c.bg3);
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (base);
                g.fillRoundedRectangle (r.withWidth (4.0f).reduced (0.0f, 8.0f), 2.0f);
                if (sel || hi) { g.setColour (c.accent); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, sel ? 1.6f : 1.0f); }
                auto tr = rects[i].reduced (12, 7);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
                g.drawText (ch.name, tr.removeFromTop (20), Justification::centredLeft, true);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
                g.drawText (ch.category + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + ch.maker, tr, Justification::centredLeft, true);
                if (favs.contains (ch.id))
                {
                    g.setColour (c.yellow); g.setFont (FontOptions (UI::fs (11.0f)));
                    g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x98\x85")), rects[i].reduced (8, 6), Justification::topRight);
                }
                else if (owner->search.getText().isEmpty())   // (302) recently used, not pinned
                {
                    g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
                    g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x86\xba")), rects[i].reduced (8, 6), Justification::topRight);
                }
            }
            if (owner->shown.isEmpty())
            {
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText (owner->search.getText().isEmpty() ? String (juce::CharPointer_UTF8 ("Search above, then \xe2\x8c\x98-click a result to pin it here")) : String ("No plugins found"), getLocalBounds(), Justification::centred);
            }
        }

        static Colour colourFor (const String& cat)
        {
            auto t = trackColours();
            return t[(int) (cat.hashCode() & 0x7fffffff) % t.size()];
        }

        void mouseMove (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }

        void mouseUp (const MouseEvent& e) override
        {
            if (e.mouseWasDraggedSinceMouseDown()) return;
            for (int i = 0; i < rects.size(); ++i)
                if (rects[i].contains (e.getPosition()) && isPositiveAndBelow (i, owner->shown.size()))
                {
                    auto ch = owner->shown[i];
                    if (e.mods.isPopupMenu()) owner->showButtonMenu (ch);
                    else owner->insertChoice (ch, e.mods);
                    return;
                }
        }
    };

    Project& project;
    Mode mode;
    te::Track* targetTrack;
    int targetSlot;
    Array<PluginChoice> all, shown;
    TextEditor search;
    Label hint;
    ListBox list;
    Viewport viewport;
    ButtonGrid grid;
    UI::FlatButton manage { String (juce::CharPointer_UTF8 ("Plugin manager\xe2\x80\xa6")) };
    UI::FlatButton sortB { "Sort" };
    void updateSortButton()
    {
        const char* names[] = { "Sort: by type", "Sort: A-Z", "Sort: my order" };
        sortB.setButtonText (names[jlimit (0, 2, Settings::get().getIntValue ("quickFxSort", 0))]);
    }
public:
    // a floating Quick FX window: stays open, inserts on whatever track is selected now
    bool stayOpen = false;
    std::function<te::Track*()> targetProvider;
    void refreshTarget()
    {
        if (! targetProvider) return;
        targetTrack = targetProvider();
        updateHint();
    }
private:
    OwnedArray<UI::FlatButton> chips;
    String group = "Quick FX";
    ComponentBoundsConstrainer constrainer;

    void updateChips()
    {
        for (auto* b : chips) b->setToggleState (b->getButtonText() == group, dontSendNotification);
    }
    ResizableCornerComponent corner { this, &constrainer };
    Rectangle<int> sectionLabel, header, footer;
    int sortColumn = Settings::get().getIntValue ("slotSortColumn", 0);
    bool sortAscending = Settings::get().getBoolValue ("slotSortAsc", true);

    StringArray favourites() const { return instruments ? Settings::quickInst() : Settings::quickFx(); }

    // (302) the plug-ins used last (the list every insert already keeps, Settings::recentFx), shown after the pinned
    // ones with an arrow, up to 8
    StringArray recent() const { auto r = Settings::recentFx(); while (r.size() > 8) r.remove (r.size() - 1); return r; }
    void remember (const PluginChoice& c) { Settings::pushRecentFx (c.id); }
    void setFavourites (const StringArray& a) const { if (instruments) Settings::setQuickInst (a); else Settings::setQuickFx (a); }
    Rectangle<int> tabFx, tabInst;
    void setTab (bool inst)
    {
        if (instruments == inst) return;
        instruments = inst;
        Settings::get().setValue ("quickFxTab", inst);
        search.setText ({}, false);
        updateHint();
        filter();
        repaint();
    }
    void updateHint()
    {
        if (mode != Mode::palette) return;
        hint.setText (instruments ? String (juce::CharPointer_UTF8 ("Search instruments\xe2\x80\xa6  (click: a new track, \xe2\x8c\xa5 click: the selected track, \xe2\x8c\x98 click: pin)"))
                                  : "Search plugins for " + (targetTrack == nullptr ? String ("Master") : targetTrack->getName()) + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6  (\xe2\x8c\x98 click: pin to Quick FX)")),
                      dontSendNotification);
    }

    static String formatOf (const PluginChoice& ch)
    {
        return ch.xmlType == te::ExternalPlugin::xmlTypeName ? ch.desc.pluginFormatName : String ("Built-in");
    }

    Rectangle<int> columnRect (int i, Rectangle<int> r) const
    {
        const float w[] = { 0.40f, 0.25f, 0.20f, 0.15f };
        float x = (float) r.getX();
        for (int k = 0; k < i; ++k) x += w[k] * (float) r.getWidth();
        return { (int) x, r.getY(), (int) (w[i] * (float) r.getWidth()), r.getHeight() };
    }

    std::optional<PluginChoice> findChoice (const String& id)
    {
        for (auto& c : all) if (c.id == id) return c;
        return {};
    }

    void textEditorTextChanged (TextEditor&) override { filter(); }

    bool allowed (const PluginChoice& c) const
    {
        if (mode == Mode::slot && targetSlot == 0) return c.isInstrument;   // instrument slot
        if (mode == Mode::slot) return ! c.isInstrument;
        return instruments ? c.isInstrument : ! c.isInstrument;              // Quick FX = effects, Quick Instrument = instruments
    }

    bool matches (const PluginChoice& c, const StringArray& words) const
    {
        auto hay = (c.name + " " + c.maker + " " + c.category + " " + formatOf (c)).toLowerCase();
        for (auto& w : words) if (! hay.contains (w)) return false;
        return true;
    }

    void filter()
    {
        shown.clear();
        hint.setVisible (search.getText().isEmpty());
        auto q = search.getText().trim().toLowerCase();
        auto words = StringArray::fromTokens (q, " ", {});
        words.removeEmptyStrings();

        auto inGroup = [this] (const PluginChoice& c) { return group == "Quick FX" || group == "All" || c.category == group; };
        if (mode == Mode::palette && group != "Quick FX")
        {
            for (auto& c : all)
                if (allowed (c) && inGroup (c) && (words.isEmpty() || matches (c, words))) shown.add (c);
            std::sort (shown.begin(), shown.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
            grid.highlight = 0; navActive = false;
            grid.layoutButtons (jmax (100, viewport.getWidth() - 10));
        }
        else if (mode == Mode::palette)
        {
            // only your Quick FX (pinned plugins); the search filters them; the plugin manager / slot search has the rest
            for (auto& id : favourites())
                if (auto c = findChoice (id))
                    if (allowed (*c) && (words.isEmpty() || matches (*c, words))) shown.add (*c);
            const int pinnedCount = shown.size();
            // the rows hold only what you pinned (Cmd+click or right-click > Pin); a search also finds every other
            // plugin / instrument (after the pinned ones)
            if (words.size() > 0)
                for (auto& c : all)
                    if (allowed (c) && matches (c, words) && ! favourites().contains (c.id)) shown.add (c);
            auto sortMode = Settings::get().getIntValue ("quickFxSort", 0);
            if (sortMode == 0)
            {
                // by type in a studio order (EQ, dynamics, colour, space, modulation...), then by name
                const StringArray order { "EQ", "Compressor", "Dynamics", "De-esser", "Saturation", "Distortion", "Reverb", "Delay",
                                          "Modulation", "Pitch", "Vocal", "Stereo", "Mastering", "Metering", "Utility", "Other" };
                auto rank = [&order] (const PluginChoice& c) { auto i = order.indexOf (c.category); return i < 0 ? 100 : i; };
                std::stable_sort (shown.begin(), shown.end(), [&rank] (auto& a, auto& b)
                    { return rank (a) != rank (b) ? rank (a) < rank (b) : a.name.compareNatural (b.name) < 0; });
            }
            else if (sortMode == 1)
                std::sort (shown.begin(), shown.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
            // the recently used ones that are not pinned come after the pinned ones (with no search)
            ignoreUnused (pinnedCount);
            if (words.isEmpty())
                for (auto& id : recent())
                    if (! favourites().contains (id))
                        if (auto c = findChoice (id)) if (allowed (*c)) shown.add (*c);
            grid.highlight = 0; navActive = false;
            grid.layoutButtons (jmax (100, viewport.getWidth() - 10));
        }
        else
        {
            for (auto& c : all)
                if (allowed (c) && matches (c, words)) shown.add (c);

            auto key = [this] (const PluginChoice& c) -> String
            {
                switch (sortColumn)
                {
                    case 1: return c.maker + " " + c.name;
                    case 2: return c.category + " " + c.name;
                    case 3: return formatOf (c) + " " + c.name;
                }
                return c.name;
            };
            std::stable_sort (shown.begin(), shown.end(), [&] (auto& a, auto& b)
            {
                auto r = key (a).compareNatural (key (b));
                return sortAscending ? r < 0 : r > 0;
            });
            buildRows();
            list.updateContent();
            int first = 0;
            if (searching()) for (int i = 0; i < rows.size(); ++i) if (rows[i].item >= 0) { first = i; break; }
            list.selectRow (first);
        }
        repaint();
    }

    void activateCurrent (ModifierKeys mods)
    {
        if (mode == Mode::palette)
        {
            if (isPositiveAndBelow (grid.highlight, shown.size())) insertChoice (shown[grid.highlight], mods);
        }
        else
        {
            auto row = list.getSelectedRow();
            if (isPositiveAndBelow (row, rows.size()))
            {
                auto rw = rows[row];
                if (rw.item < 0) toggleMaker (rw.maker);
                else insertChoice (shown[rw.item], mods);
            }
        }
    }

    void togglePinned (const PluginChoice& choice)
    {
        auto ids = favourites();
        if (ids.contains (choice.id)) ids.removeString (choice.id); else ids.add (choice.id);
        setFavourites (ids);
        filter();
    }

    void showButtonMenu (const PluginChoice& ch)
    {
        PopupMenu m;
        m.addItem ("Insert on selected track", [this, ch] { insertChoice (ch, {}); });
        m.addItem ("Insert on all selected tracks", [this, ch] { insertChoice (ch, ModifierKeys::altModifier); });
        m.addSeparator();
        const String where = instruments ? "Quick Instrument" : "Quick FX";
        m.addItem (favourites().contains (ch.id) ? "Unpin from " + where : "Pin to " + where, [this, ch] { togglePinned (ch); });
        if (ch.xmlType == te::ExternalPlugin::xmlTypeName)
        {
            PopupMenu gm;
            for (auto& gname : PluginChoice::groups())
                gm.addItem (gname, true, ch.category == gname, [this, ch, gname]
                {
                    Settings::get().setValue ("fxGroup:" + ch.id, gname);
                    PluginChoice::invalidate();
                    for (auto& c : all) if (c.id == ch.id) c.category = gname;
                    filter();
                });
            gm.addSeparator();
            gm.addItem ("Automatic", [this, ch]
            {
                Settings::get().removeValue ("fxGroup:" + ch.id);
                PluginChoice::invalidate();
                for (auto& c : all) if (c.id == ch.id) c.category = PluginChoice::categoryFor (c.desc);
                filter();
            });
            m.addSubMenu ("Move to group", gm);
        }
        m.showMenuAsync (PopupMenu::Options());
    }

    void insertChoice (const PluginChoice& choice, ModifierKeys mods)
    {
        if (mods.isCommandDown()) { togglePinned (choice); return; }
        remember (choice);
        if (onChoose) { onChoose (choice); close(); return; }     // a custom target (e.g. Clip FX)

        auto& edit = project.getEdit();
        if (mode == Mode::palette && instruments)
        {
            // Quick Instrument: a new instrument track (named after it) with the instrument; Option = on the selected track
            if (targetProvider) targetTrack = targetProvider();
            te::Track* t = nullptr;
            if (mods.isAltDown() && targetTrack != nullptr) t = targetTrack;
            else if (newInstrumentTrack) t = newInstrumentTrack (choice.name);
            if (t != nullptr) TrackHelpers::addPluginToTrack (edit, t, choice, 0);
            if (stayOpen) { search.setText ({}, true); search.grabKeyboardFocus(); return; }
            close(); return;
        }
        if (mods.isAltDown())
        {
            if (targetProvider) targetTrack = targetProvider();   // (2026-11-14, review C8: never the pointer from the last refresh)
            auto sel = project.getSelection().getItemsOfType<te::AudioTrack>();
            if (sel.isEmpty()) TrackHelpers::addPluginToTrack (edit, targetTrack, choice);
            for (auto t : sel) TrackHelpers::addPluginToTrack (edit, t, choice, -1, sel.size() == 1);
        }
        else
        {
            if (targetProvider) targetTrack = targetProvider();
            TrackHelpers::addPluginToTrack (edit, targetTrack, choice, mode == Mode::slot ? targetSlot : -1);
        }
        if (stayOpen) { search.setText ({}, true); search.grabKeyboardFocus(); return; }
        close();
    }

    void showManageMenu()
    {
        PopupMenu m;
        auto& pm = project.engine.getPluginManager();
        m.addItem ("Scan for new or changed plugins", [this] { showPluginScanner(); });
        m.addItem ("Clear list and rescan everything", [&pm, this] { pm.knownPluginList.clear(); pm.knownPluginList.clearBlacklistedFiles(); showPluginScanner(); });
        m.addSeparator();
        m.addItem ("Find missing VST3 plugins (shell plug-ins etc.)", [this] { MissingVst3Scan::start (project.engine); close(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&manage));
    }

    void showPluginScanner()
    {
        auto& engine = project.engine;
        DialogWindow::LaunchOptions o;
        o.dialogTitle = "Plugins";
        o.dialogBackgroundColour = P().bg1;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        auto v = new PluginListComponent (engine.getPluginManager().pluginFormatManager,
                                          engine.getPluginManager().knownPluginList,
                                          engine.getTemporaryFileManager().getTempFile ("PluginScanDeadMansPedal"),
                                          std::addressof (engine.getPropertyStorage().getPropertiesFile()));
        v->setSize (800, 600);
        o.content.setOwned (v);
        o.launchAsync();
    }

    void close()
    {
        if (onClose) onClose();
    }
};

//==============================================================================
// Quick FX as a floating window: stays open while you click other tracks or plugins
// (it always inserts on the track selected at that moment); Ctrl+F, the Quick FX button,
// Esc or the close button hide it.
class QuickFxWindow : public DocumentWindow, private Timer
{
public:
    QuickFxWindow (Project& p, std::function<te::Track*()> target)
        : DocumentWindow ("Quick FX", P().bg2, DocumentWindow::closeButton, true)
    {
        palette = new QuickFXPalette (p, QuickFXPalette::Mode::palette, target(), -1);
        palette->stayOpen = true;
        palette->targetProvider = std::move (target);
        palette->onClose = [this] { hide(); };
        setUsingNativeTitleBar (true);
        setContentOwned (palette, true);
        setResizable (true, false);
        auto x = Settings::get().getIntValue ("quickFxWinX", -1), y = Settings::get().getIntValue ("quickFxWinY", -1);
        if (x >= 0 && y >= 0) setTopLeftPosition (x, y); else centreWithSize (getWidth(), getHeight());
        startTimer (250);
    }
    ~QuickFxWindow() override { stopTimer(); }

    void showAndFocus()
    {
        palette->refreshTarget();
        setVisible (true);
        toFront (true);
        palette->focusSearch();
    }
    void hide()
    {
        Settings::get().setValue ("quickFxWinX", getX()); Settings::get().setValue ("quickFxWinY", getY());
        setVisible (false);
    }
    void closeButtonPressed() override { hide(); }
    // keys that reach the window itself (its content not focused yet) go to the palette (Tab, arrows, Esc)
    bool keyPressed (const KeyPress& k) override
    {
        if (palette != nullptr && palette->keyPressed (k)) return true;
        return DocumentWindow::keyPressed (k);
    }

private:
    QuickFXPalette* palette = nullptr;
    void timerCallback() override
    {
        if (! isVisible()) return;
        auto front = Process::isForegroundProcess();
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
        palette->refreshTarget();
    }
};

