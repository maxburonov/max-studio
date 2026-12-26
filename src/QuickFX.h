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
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plug-ins", "Every VST3 bundle is already in the list.");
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
        g.setColour (P().text3); g.drawText ("Found " + String (added) + " plug-in(s) so far", r.removeFromTop (22), Justification::centredLeft);
    }

    void timerCallback() override
    {
        stopTimer();
        if (index >= files.size() || format == nullptr) { finish(); return; }
        auto& list = engine.getPluginManager().knownPluginList;
        auto f = files[index];
        list.removeFromBlacklist (f);
        if (BridgeSupport::isBlacklisted (f)) BridgeSupport::removeFromBlacklist (f);          // (2026-12-26, c7-16: Max Bridge has its own list)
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
        String msg = "Added " + String (added) + " plug-in(s).";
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
        String what = mode == Mode::slot ? (slot == 0 ? String ("Search instruments") : "Search plug-ins for slot " + String (slot))
                                         : "Search plug-ins for " + (target == nullptr ? String ("Master") : target->getName());
        hint.setText (what + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6  (name, maker or type)")), dontSendNotification);
        if (mode == Mode::palette && instruments) updateHint();
        hint.setColour (Label::textColourId, P().text3);
        hint.setFont (FontOptions (UI::fs (15.0f)));
        hint.setInterceptsMouseClicks (false, false);

        if (mode == Mode::palette)
        {
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&grid, false);
            viewport.onMove = [this] { if (! sidebar.isEmpty()) repaint (sidebar); };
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
        constrainer.setSizeLimits (420, 280, 1800, 1300);
        addAndMakeVisible (corner);
        auto key = String (mode == Mode::slot ? "slotSearch" : "quickFx2");
        setSize (Settings::get().getIntValue (key + "W", mode == Mode::slot ? 620 : 1000),
                 Settings::get().getIntValue (key + "H", mode == Mode::slot ? 440 : 680));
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
            if (! sidebar.isEmpty())
            {
                g.setColour (c.bg1); g.fillRoundedRectangle (sidebar.toFloat(), 9.0f);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText ("Types", sidebar.reduced (12, 0).withHeight (22).withY (sidebar.getY() + 2), Justification::centredLeft);
                const int vy = viewport.getViewPositionY();
                int cur = 0; for (int i = 0; i < grid.secs.size(); ++i) if (grid.secs[i].y <= vy + 4) cur = i;
                for (int i = 0; i < grid.secs.size(); ++i)
                {
                    const auto rr = sideRow (i); if (rr.getBottom() > sidebar.getBottom()) break;
                    const auto& sc = grid.secs.getReference (i);
                    if (i == cur) { g.setColour (c.accent.withAlpha (0.2f)); g.fillRoundedRectangle (rr.toFloat(), 6.0f); }
                    g.setColour (sc.col); g.fillRoundedRectangle (Rectangle<float> ((float) rr.getX() + 8, rr.getCentreY() - 4.0f, 8, 8), 2.0f);
                    g.setColour (i == cur ? c.text : c.text2); g.setFont (FontOptions (UI::fs (12.0f)));
                    g.drawText (sc.title, rr.withTrimmedLeft (24).withTrimmedRight (30), Justification::centredLeft, true);
                    g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
                    g.drawText (String (sc.count), rr.withTrimmedRight (8), Justification::centredRight);
                }
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
            }
            const String home = instruments ? "Quick instrument" : "Quick FX";
            String l = search.getText().isNotEmpty() ? String (juce::CharPointer_UTF8 ("RESULTS \xc2\xb7 ")) + String (shown.size())
                     : group != "Quick FX" ? group + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + String (shown.size())
                     : home;
            g.drawText (l, sectionLabel, Justification::centredLeft);
            if (search.getText().isEmpty() && favourites().isEmpty() && group == "Quick FX" && ! instruments)
            {
                g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawFittedText (String (juce::CharPointer_UTF8 ("Type to find a plug-in; \xe2\x8c\x98-click one to pin it here")),
                                  sectionLabel.withTrimmedLeft (70), Justification::centredLeft, 1, 0.85f);
            }
        }
        else
        {
            g.drawText (targetSlot == 0 ? "Instruments" : "Plug-ins  " + String (shown.size()), sectionLabel, Justification::centredLeft);
            // sortable column header
            g.setColour (c.bg1); g.fillRoundedRectangle (header.toFloat(), 4.0f);
            for (int i = 0; i < 4; ++i)
            {
                auto r = columnRect (i, header);
                bool active = sortColumn == i;
                g.setColour (active ? c.text : c.text3);
                g.setFont (FontOptions (UI::fs (10.5f), active ? Font::bold : Font::plain));
                String t = StringArray { "Name", "Maker", "Type", "Format" }[i];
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
        auto key = String (mode == Mode::slot ? "slotSearch" : "quickFx2");
        Settings::get().setValue (key + "W", getWidth());
        Settings::get().setValue (key + "H", getHeight());
        auto r = getLocalBounds().reduced (12);
        tabFx = tabInst = {};
        sidebar = {};
        if (mode == Mode::palette && r.getWidth() >= 680) { sidebar = r.removeFromLeft (160); r.removeFromLeft (12); }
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
        sortB.setVisible (false);   // (design/quickfx_layout.png) one order: pinned, recent, by type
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
        if (! sidebar.isEmpty() && sidebar.contains (e.getPosition()))
            for (int i = 0; i < grid.secs.size(); ++i)
                if (sideRow (i).contains (e.getPosition())) { viewport.setViewPosition (0, grid.secs[i].y); repaint(); return; }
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
        const int dy = k.isKeyCode (KeyPress::downKey) ? 1 : k.isKeyCode (KeyPress::upKey) ? -1 : 0;
        int dx = 0;
        if (dy == 0 && (! fromSearch || navActive)) dx = k.isKeyCode (KeyPress::rightKey) ? 1 : k.isKeyCode (KeyPress::leftKey) ? -1 : 0;
        if (dy == 0 && dx == 0) return false;
        if (! navActive && (dy > 0 || dx > 0)) { navActive = true; grid.highlight = 0; grid.repaint(); return true; }   // first Down enters the results
        if (navActive && dy < 0 && fromSearch && grid.neighbour (grid.highlight, 0, -1) == grid.highlight)
        { navActive = false; grid.repaint(); return true; }    // Up from the top row: back to typing
        navActive = true;
        grid.highlight = jlimit (0, last, grid.neighbour (grid.highlight, dx, dy));
        if (isPositiveAndBelow (grid.highlight, grid.rects.size()))
        {
            auto r = grid.rects[grid.highlight];
            auto vy = viewport.getViewPositionY(), vh = viewport.getViewHeight();
            if (r.getY() - 24 < vy) viewport.setViewPosition (0, jmax (0, r.getY() - 24));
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
    // Button grid (palette mode, design/quickfx_layout.png): sections - pinned, recent, then every plug-in by its type
    // (A-Z inside) - flowing side by side when they are short; each tile a picture of the plug-in's own window
    struct ButtonGrid : public Component
    {
        QuickFXPalette* owner = nullptr;
        int columns = 4, highlight = 0;
        static constexpr int tw = 128, th = 104, gap = 7, headH = 22, secGapX = 18, secGapY = 12, thumbH = 66;
        struct Sec { String title; Colour col; int first = 0, count = 0, x = 0, y = 0, cols = 1; };
        Array<Sec> secs;
        Array<Rectangle<int>> rects;

        void layoutButtons (int width)
        {
            columns = jmax (1, (width + gap) / (tw + gap));
            rects.clear();
            int x = 0, y = 0, rowH = 0;
            for (auto& sc : secs)
            {
                const int c = jmax (1, jmin (sc.count, columns)), rowsN = (sc.count + c - 1) / c;
                const int bw = c * tw + (c - 1) * gap, bh = headH + rowsN * (th + gap) - gap;
                if (x > 0 && x + bw > width) { x = 0; y += rowH + secGapY; rowH = 0; }
                sc.x = x; sc.y = y; sc.cols = c;
                for (int i = 0; i < sc.count; ++i)
                    rects.add ({ x + (i % c) * (tw + gap), y + headH + (i / c) * (th + gap), tw, th });
                x += bw + secGapX; rowH = jmax (rowH, bh);
            }
            setSize (width, jmax (60, y + rowH + 8));
            repaint();
        }

        void paint (Graphics& g) override
        {
            auto& c = P();
            auto favs = owner->favourites();
            const auto rec = owner->recent();
            for (auto& sc : secs)
            {
                auto hr = Rectangle<int> (sc.x, sc.y, sc.cols * (tw + gap), headH - 6);
                g.setColour (sc.col); g.fillRoundedRectangle (Rectangle<float> ((float) hr.getX() + 1, hr.getCentreY() - 4.0f, 8, 8), 2.0f);
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                g.drawText (sc.title + "  " + String (sc.count), hr.withTrimmedLeft (15), Justification::centredLeft, true);
            }
            const auto vis = getLocalBounds().toFloat();   // (the viewport clips; images load only when drawn)
            ignoreUnused (vis);
            for (int i = 0; i < rects.size() && i < owner->shown.size(); ++i)
            {
                if (! g.clipRegionIntersects (rects[i])) continue;
                auto& ch = owner->shown.getReference (i);
                auto r = rects[i].toFloat();
                bool hi = rects[i].contains (getMouseXYRelative()) && isMouseOver();
                bool sel = i == highlight && (owner->navActive || owner->searching());
                auto base = colourFor (ch.category);
                g.setColour (hi ? c.bg3.brighter (0.1f) : c.bg3);
                g.fillRoundedRectangle (r, 8.0f);
                // the picture (or the first letter in the type's colour)
                auto tr = r.reduced (5.0f).withHeight ((float) thumbH);
                const auto img = PluginThumbs::get (ch.id);
                {
                    Graphics::ScopedSaveState ss (g);
                    Path clip; clip.addRoundedRectangle (tr, 5.0f); g.reduceClipRegion (clip);
                    if (img.isValid())
                    {
                        const float sx = tr.getWidth() / img.getWidth(), sy = tr.getHeight() / img.getHeight(), k = jmax (sx, sy);
                        const float w = img.getWidth() * k, h = img.getHeight() * k;
                        g.drawImage (img, Rectangle<float> (tr.getCentreX() - w / 2, tr.getY(), w, h), RectanglePlacement::stretchToFit);
                    }
                    else
                    {
                        g.setColour (c.bg3); g.fillRect (tr);
                        // (2026-12-26, design-19) ten tiles said "M": the two letters after "Max" / "MS"
                        auto word = ch.name.startsWith ("Max ") ? ch.name.substring (4) : ch.name.startsWith ("MS ") ? ch.name.substring (3) : ch.name;
                        g.setColour (base); g.setFont (FontOptions (UI::fs (24.0f), Font::bold));
                        g.drawText (word.trimStart().substring (0, 2), tr, Justification::centred);
                    }
                }
                if (sel || hi) { g.setColour (c.accent); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, sel ? 1.8f : 1.0f); }
                auto txt = rects[i].reduced (6, 0).withTop (rects[i].getY() + thumbH + 9);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (ch.name, txt.removeFromTop (15), Justification::centredLeft, true);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
                g.drawText (ch.maker, txt.removeFromTop (13), Justification::centredLeft, true);
                auto mark = rects[i].reduced (9, 8).withHeight (14);
                if (favs.contains (ch.id)) { g.setColour (c.yellow); g.setFont (FontOptions (UI::fs (12.0f))); g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x98\x85")), mark, Justification::topRight); }
                else if (rec.contains (ch.id)) { g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f))); g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x86\xba")), mark, Justification::topRight); }
            }
            if (owner->shown.isEmpty())
            {
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText (owner->search.getText().isEmpty() ? String (CharPointer_UTF8 ("No plug-ins yet: Plug-in manager\xe2\x80\xa6 scans for them")) : String ("No plug-ins found"), getLocalBounds(), Justification::centred);
            }
        }

        static Colour colourFor (const String& cat)
        {
            // (2026-12-26, design-19) one colour per type, none twice among the usual ones, no amber (it was chance)
            struct K { const char* name; int hue, row; };
            static const K table[] = { { "EQ", 15, 0 }, { "Compressor", 11, 0 }, { "Dynamics", 11, 1 }, { "Limiter", 12, 1 }, { "De-esser", 10, 1 },
                                       { "Saturation", 1, 0 }, { "Distortion", 1, 1 }, { "Reverb", 17, 0 }, { "Delay", 13, 0 }, { "Modulation", 22, 0 },
                                       { "Pitch", 0, 0 }, { "Vocal", 23, 0 }, { "Stereo", 14, 1 }, { "Mastering", 6, 1 }, { "Metering", 16, 1 }, { "Instrument", 8, 0 } };
            for (auto& k : table) if (cat == k.name) return TrackPalette::wide (k.hue, k.row);
            return Colour (0xff7b8796);
        }

        // the tile nearest in a direction (arrows): up / down to the nearest row, left / right along the order
        int neighbour (int from, int dx, int dy) const
        {
            if (! isPositiveAndBelow (from, rects.size())) return 0;
            if (dy == 0) return jlimit (0, rects.size() - 1, from + dx);
            const auto c0 = rects[from].getCentre(); int best = from; double bd = 1e18;
            for (int i = 0; i < rects.size(); ++i)
            {
                const auto ci = rects[i].getCentre(); const int vy = (ci.y - c0.y) * dy;
                if (vy <= 0) continue;
                const double d = vy * 4.0 + std::abs (ci.x - c0.x);
                if (d < bd) { bd = d; best = i; }
            }
            return best;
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
    struct VP : public Viewport { std::function<void()> onMove; void visibleAreaChanged (const Rectangle<int>&) override { if (onMove) onMove(); } };
    VP viewport;
    ButtonGrid grid;
    UI::FlatButton manage { String (juce::CharPointer_UTF8 ("Plug-in manager\xe2\x80\xa6")) };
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
    // (2026-12-26, tools-27) the window is kept: a plug-in scanned since is in it when it opens again (the list itself is kept elsewhere)
    void reload() { all = PluginChoice::all (project.engine, true); filter(); }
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
    Rectangle<int> sectionLabel, header, footer, sidebar;   // sidebar: the sections, a click jumps to one (palette, wide windows)
    Rectangle<int> sideRow (int i) const { return { sidebar.getX() + 4, sidebar.getY() + 24 + i * 26, sidebar.getWidth() - 8, 24 }; }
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
                                  : "Search plug-ins for " + (targetTrack == nullptr ? String ("Master") : targetTrack->getName()) + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6  (\xe2\x8c\x98 click: pin to Quick FX)")),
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

        if (mode == Mode::palette)
        {
            // (design/quickfx_layout.png) pinned first (in your order), the last used, then every plug-in by its type,
            // A-Z inside each; a search shows one list of results (the pinned matches first)
            grid.secs.clear();
            auto addSec = [this] (const String& title, Colour col, const Array<PluginChoice>& items)
            {
                if (items.isEmpty()) return;
                ButtonGrid::Sec sc; sc.title = title; sc.col = col; sc.first = shown.size(); sc.count = items.size();
                grid.secs.add (sc); shown.addArray (items);
            };
            auto byName = [] (Array<PluginChoice>& a) { std::sort (a.begin(), a.end(), [] (auto& x, auto& y) { return x.name.compareNatural (y.name) < 0; }); };
            const auto favs = favourites();
            if (words.size() > 0)
            {
                Array<PluginChoice> pinnedHits, rest;
                for (auto& id : favs) if (auto c = findChoice (id)) if (allowed (*c) && matches (*c, words)) pinnedHits.add (*c);
                for (auto& c : all) if (allowed (c) && matches (c, words) && ! favs.contains (c.id)) rest.add (c);
                byName (rest); pinnedHits.addArray (rest);
                addSec ("Results", P().accent, pinnedHits);
            }
            else
            {
                Array<PluginChoice> pinned, rec;
                for (auto& id : favs) if (auto c = findChoice (id)) if (allowed (*c)) pinned.add (*c);
                addSec (String (juce::CharPointer_UTF8 ("\xe2\x98\x85 Pinned")), P().yellow, pinned);
                for (auto& id : recent()) if (! favs.contains (id)) if (auto c = findChoice (id)) if (allowed (*c)) rec.add (*c);
                addSec (String (juce::CharPointer_UTF8 ("\xe2\x86\xba Recent")), P().text3, rec);
                // the types in a studio order, then any others A-Z
                StringArray order { "EQ", "Compressor", "Dynamics", "Limiter", "De-esser", "Saturation", "Distortion", "Reverb", "Delay",
                                    "Modulation", "Pitch", "Vocal", "Stereo", "Mastering", "Metering", "Utility" };
                std::map<String, Array<PluginChoice>> byType;
                for (auto& c : all) if (allowed (c)) byType[c.category.isEmpty() ? String ("Other") : c.category].add (c);
                StringArray extra; for (auto& kv : byType) if (! order.contains (kv.first) && kv.first != "Other") extra.add (kv.first);
                extra.sortNatural(); order.addArray (extra); order.add ("Other");
                for (auto& t : order) if (auto it = byType.find (t); it != byType.end()) { byName (it->second); addSec (t, ButtonGrid::colourFor (t), it->second); }
            }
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
            if (! searching() && ! navActive) return;             // (2026-12-26, tools-50) nothing is marked: Return inserts nothing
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
        if (instruments && ! onChoose)          // (2026-12-26, tools-28) what the click and the Option click do on this tab
        {
            m.addItem ("New track with it", [this, ch] { insertChoice (ch, {}); });
            auto* t = dynamic_cast<te::AudioTrack*> (targetProvider ? targetProvider() : targetTrack);
            m.addItem (t != nullptr && TrackHelpers::findInstrument (t) != nullptr ? "On the selected track (replaces its instrument)" : "On the selected track", t != nullptr, false,
                       [this, ch] { insertChoice (ch, ModifierKeys::altModifier); });
        }
        else
        {
            m.addItem ("Insert on selected track", [this, ch] { insertChoice (ch, {}); });
            m.addItem ("Insert on all selected tracks", [this, ch] { insertChoice (ch, ModifierKeys::altModifier); });
        }
        m.addSeparator();
        const String where = instruments ? "Quick Instrument" : "Quick FX";
        m.addItem (favourites().contains (ch.id) ? "Unpin from " + where : "Pin to " + where, [this, ch] { togglePinned (ch); });
        m.addItem (PluginThumbs::has (ch.id) ? "Retake the picture (the next time its window is open)" : "The picture is taken the first time its window is open",
                   PluginThumbs::has (ch.id), false, [this, ch] { PluginThumbs::forget (ch.id); grid.repaint(); });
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
            m.addSubMenu ("Move to Group", gm);
        }
        m.showMenuAsync (PopupMenu::Options());
    }

    void insertChoice (const PluginChoice& choice, ModifierKeys mods)
    {
        if (mods.isCommandDown()) { togglePinned (choice); return; }
        remember (choice);
        if (onChoose) { onChoose (choice); close(); return; }     // a custom target (e.g. Clip FX)

        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Add " + choice.name);       // (2026-12-26, session-33)
        if (mode == Mode::palette && instruments)
        {
            // Quick Instrument: a new instrument track (named after it) with the instrument; Option = on the selected track
            if (targetProvider) targetTrack = targetProvider();
            te::Track* t = nullptr;
            if (mods.isAltDown() && dynamic_cast<te::AudioTrack*> (targetTrack) != nullptr) t = targetTrack;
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
            // (2026-12-26, tools-29) an instrument with the Master (or a folder) selected: a new track, not the master's inserts, where it is not shown
            if (choice.isInstrument && dynamic_cast<te::AudioTrack*> (targetTrack) == nullptr)
            {
                targetTrack = newInstrumentTrack ? newInstrumentTrack (choice.name) : nullptr;
                if (targetTrack == nullptr) { close(); return; }
            }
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
        m.addItem ("Clear list and rescan everything", [&pm, this]
        {
            // (2026-12-26, tools-30) it emptied the list at once and scanned nothing
            auto opts = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::QuestionIcon, "Rescan everything",
                                                               String (pm.knownPluginList.getNumTypes()) + " plug-ins will be scanned again. This takes minutes, and the list is empty until it is done.", "Rescan", "Cancel", this);
            AlertWindow::showAsync (opts, [sp = Component::SafePointer<QuickFXPalette> (this), &pm] (int r)
            {
                if (r != 1 || sp == nullptr) return;
                pm.knownPluginList.clear(); pm.knownPluginList.clearBlacklistedFiles(); BridgeSupport::blacklistFile().replaceWithText ({}); sp->showPluginScanner();
            });
        });
        m.addSeparator();
        m.addItem ("Find Missing VST3 Plug-ins (shell plug-ins etc.)", [this] { MissingVst3Scan::start (project.engine); close(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&manage));
    }

    // the list, scanning every format one after the other from the moment it opens (known plug-ins that did not change are quick)
    struct ScanningList : public PluginListComponent, private Timer
    {
        ScanningList (AudioPluginFormatManager& fm, KnownPluginList& l, const File& pedal, PropertiesFile* props) : PluginListComponent (fm, l, pedal, props), formats (fm) { startTimer (400); }
        void timerCallback() override
        {
            if (isScanning()) return;
            while (next < formats.getNumFormats())
            {
                auto* f = formats.getFormat (next++);
                if (! f->canScanForPlugins()) continue;
                const auto files = f->searchPathsForPlugins (f->getDefaultLocationsToSearch(), true, false);
                if (files.isEmpty()) continue;
                scanFor (*f, files); return;
            }
            stopTimer();
        }
        AudioPluginFormatManager& formats; int next = 0;
    };

    void showPluginScanner()
    {
        auto& engine = project.engine;
        DialogWindow::LaunchOptions o;
        o.dialogTitle = "Plug-ins";
        o.dialogBackgroundColour = P().bg1;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        auto v = new ScanningList (engine.getPluginManager().pluginFormatManager,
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
        // (a screen to the left has negative places; one unplugged since: the middle)
        auto place = getLocalBounds().withPosition (Settings::get().getIntValue ("quickFxWinX", -100000), Settings::get().getIntValue ("quickFxWinY", -100000));
        if (placeOnScreen (place)) setTopLeftPosition (place.getPosition()); else centreWithSize (getWidth(), getHeight());
        startTimer (250);
    }
    ~QuickFxWindow() override { stopTimer(); }

    void showAndFocus()
    {
        palette->reload();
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
        // (2026-12-26, app-8-15) not over a tool window or a dialog of ours that is being used (it opened behind this one)
        auto* active = TopLevelWindow::getActiveTopLevelWindow();
        auto front = Process::isForegroundProcess() && ! (active != nullptr && active != this && (active->getProperties().contains ("maxTool") || active->getProperties().contains ("maxDialog")));
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
        palette->refreshTarget();
    }
};

