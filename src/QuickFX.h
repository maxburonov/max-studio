#pragma once
#include "Session.h"
#include "QuickFxChain.h"
#include "bridge/BridgeProtocol.h"

//==============================================================================
// Quick FX
//  palette mode : (user 2026-12-27, design/quickfx_v2.png) the selected track's chain on top, the search, the types, the saved chains and the
//                 plug-ins as pictures, the most used first; the big window: all of them by type
//                 click = after the last plug-in (or where the "+" / Shift + click in the chain says) · drag = to a place in the chain
//                 Option + click = all selected tracks · Cmd + click = pin / unpin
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
            viewport.setScrollBarsShown (true, false);
            grid.owner = this;
            for (auto* c : std::initializer_list<Component*> { &trackB, &sizeB, &chain, &types, &chainCards }) addAndMakeVisible (c);
            addChildComponent (ghost);
            trackB.onClick = [this] { showTrackMenu(); }; trackB.setTooltip ("The track the plug-ins go to: the selected one. Click: choose another");
            sizeB.onClick = [this] { setFull (! full); }; sizeB.setTooltip ("Small window / all plug-ins by type");
            chain.onAdd = [this] { search.grabKeyboardFocus(); };
            chain.onChanged = [this] { resized(); repaint(); };
            types.onClick = [this] (const String& t) { type = t; filter(); viewport.setViewPosition (0, 0); };
            chainCards.owner = this;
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
        if (mode == Mode::palette) { manage.setButtonText (String (juce::CharPointer_UTF8 ("\xe2\x8b\xaf"))); manage.setTooltip ("Plug-in manager, chains folder"); refreshChain(); }
        filter();
        // resizable from the bottom-right corner; the size is remembered per window type
        constrainer.setSizeLimits (mode == Mode::slot ? 420 : 600, mode == Mode::slot ? 280 : 420, 1800, 1300);
        addAndMakeVisible (corner);
        const auto z = keptSize(); setSize (z.x, z.y);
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
            auto whole = tabFx.getUnion (tabInst).toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (whole, 8.0f);
            for (int i = 0; i < 2; ++i)
            {
                const bool on = (i == 1) == instruments;
                const auto tr = (i == 0 ? tabFx : tabInst).toFloat().reduced (2.0f);
                if (on) { g.setColour (c.neutralOn); g.fillRoundedRectangle (tr, 6.0f); }
                g.setColour (on ? c.onNeutral() : c.text2); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
                g.drawText (i == 0 ? "Quick FX" : "Quick Instrument", tr, Justification::centred);
            }
            if (! chainsTitle.isEmpty())
            {
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f), Font::bold)); g.drawText ("My chains", chainsTitle, Justification::centredLeft);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (String (juce::CharPointer_UTF8 ("click: add    \xe2\x8c\xa5 click: in place of all    right-click: more")), chainsTitle, Justification::centredRight);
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
                           : String (juce::CharPointer_UTF8 ("click add after the last    drag to any place in the chain    \xe2\x8c\xa5 click all selected tracks    \xe2\x8c\x98 click pin    tab instruments")))
            : String (juce::CharPointer_UTF8 ("click or \xe2\x86\xb5 insert + open    \xe2\x8c\xa5 all selected tracks    \xe2\x8c\x98\xe2\x86\xb5 pin to Quick FX    click a column to sort"));
        g.drawText (txt, footer.reduced (12, 0), Justification::centredLeft);
    }

    void resized() override
    {
        if (getWidth() < 200 || getHeight() < 200) return;             // (asked before it has a size: nothing to lay out, nothing to remember)
        corner.setBounds (getWidth() - 16, getHeight() - 16, 16, 16);
        corner.toFront (false);
        Settings::get().setValue (sizeKey() + "W", getWidth());
        Settings::get().setValue (sizeKey() + "H", getHeight());
        auto r = getLocalBounds().reduced (12);
        tabFx = tabInst = chainsTitle = {};
        const bool fx = mode == Mode::palette && ! instruments;
        if (mode == Mode::palette)
        {
            auto top = r.removeFromTop (32);
            auto tabs = top.removeFromLeft (jmin (top.getWidth(), 256));
            tabFx = tabs.removeFromLeft (108); tabInst = tabs;
            sizeB.setBounds (top.removeFromRight (32).withSizeKeepingCentre (32, 28)); top.removeFromRight (6);
            manage.setBounds (top.removeFromRight (34).withSizeKeepingCentre (34, 28));
            top.removeFromLeft (10); top.removeFromRight (10);
            trackB.setVisible (fx); trackB.setBounds (top.removeFromLeft (jmin (top.getWidth(), 220)).reduced (0, 2));
            r.removeFromTop (10);
            chain.setVisible (fx); types.setVisible (fx);
            if (fx) { chain.setBounds (r.removeFromTop (chain.wantedHeight())); r.removeFromTop (10); }
        }
        search.setBounds (r.removeFromTop (40));
        hint.setBounds (search.getBounds().reduced (9, 0));
        r.removeFromTop (10);
        footer = r.removeFromBottom (30);
        if (mode == Mode::palette)
        {
            sectionLabel = {};
            if (fx)
            {
                types.setBounds (r.removeFromTop (26)); r.removeFromTop (8);
                const bool some = r.getHeight() > 190 && (searching() ? ! chainCards.shown.isEmpty() : true) && type.isEmpty();
                chainCards.setVisible (some);
                if (some) { chainsTitle = r.removeFromTop (18); r.removeFromTop (5); chainCards.setBounds (r.removeFromTop (44)); r.removeFromTop (2); }
            }
            else chainCards.setVisible (false);
        }
        else
        {
            auto top = r.removeFromTop (22);
            manage.setBounds (top.removeFromRight (120).reduced (0, 1));
            sectionLabel = top;
        }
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
    struct ButtonGrid : public Component, public TooltipClient
    {
        String getTooltip() override
        {
            const int i = tileAt (getMouseXYRelative());
            if (! isPositiveAndBelow (i, owner->shown.size())) return {};
            auto& c = owner->shown.getReference (i);
            return c.name + "\n" + c.maker + ", " + c.category + (c.xmlType == te::ExternalPlugin::xmlTypeName ? ", " + c.desc.pluginFormatName : String());
        }
        QuickFXPalette* owner = nullptr;
        int columns = 4, highlight = 0, tw = 118, dragged = -1;
        static constexpr int th = 76, gap = 8, headH = 26, secGapX = 18, secGapY = 10, thumbH = 48;
        struct Sec { String title; Colour col; int first = 0, count = 0, x = 0, y = 0, cols = 1; bool dot = true; };
        Array<Sec> secs;
        Array<Rectangle<int>> rects;

        void layoutButtons (int width)
        {
            columns = jmax (1, (width + gap) / (118 + gap));
            tw = (width + gap) / columns - gap;                  // (the tiles fill the width)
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
            for (auto& sc : secs)
            {
                auto hr = Rectangle<int> (sc.x, sc.y, sc.cols * (tw + gap), headH - 6);
                if (sc.dot) { g.setColour (sc.col); g.fillRoundedRectangle (Rectangle<float> ((float) hr.getX() + 1, hr.getCentreY() - 4.0f, 8, 8), 2.0f); }
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (sc.title + (sc.dot ? "  " + String (sc.count) : String()), hr.withTrimmedLeft (sc.dot ? 15 : 0), Justification::centredLeft, true);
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
                        g.setColour (c.bg0); g.fillRect (tr);
                        drawKind (g, ch.category, tr, base);
                    }
                }
                if (sel || hi) { g.setColour (sel ? Colours::white : c.text2); g.drawRoundedRectangle (r.reduced (0.7f), 8.0f, sel ? 1.8f : 1.1f); }
                auto txt = rects[i].reduced (6, 0).withTop (rects[i].getY() + thumbH + 9);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawFittedText (ch.name, txt.removeFromTop (17), Justification::centredLeft, 1, 0.85f);
                if (favs.contains (ch.id))
                {
                    const auto m = Point<float> (r.getRight() - 15.0f, r.getY() + 14.0f);
                    Path st; st.addStar (m, 5, 2.8f, 6.0f);
                    g.setColour (Colours::black.withAlpha (0.6f)); g.strokePath (st, PathStrokeType (2.2f)); g.setColour (Colours::white); g.fillPath (st);
                }
            }
            if (owner->shown.isEmpty())
            {
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
                if (owner->searching() && owner->chainCards.isVisible()) return;
                g.drawText (owner->search.getText().isEmpty() ? String (CharPointer_UTF8 ("No plug-ins yet: Plug-in manager\xe2\x80\xa6 scans for them")) : String ("No plug-ins found"), getLocalBounds(), Justification::centred);
            }
        }

        // what kind of plug-in it is, as a small drawing, until the picture of its own window is there
        static void drawKind (Graphics& g, const String& cat, Rectangle<float> area, Colour col)
        {
            const auto r = area.reduced (area.getWidth() * 0.09f, area.getHeight() * 0.17f);
            auto X = [&] (float x) { return r.getX() + x * r.getWidth(); };
            auto Y = [&] (float y) { return r.getY() + y * r.getHeight(); };
            Path p; g.setColour (col);
            const PathStrokeType line (2.0f, PathStrokeType::curved, PathStrokeType::rounded);
            if (cat == "EQ")
            {
                p.startNewSubPath (X (0), Y (0.75f)); p.cubicTo (X (0.18f), Y (0.75f), X (0.18f), Y (0.1f), X (0.32f), Y (0.1f));
                p.cubicTo (X (0.48f), Y (0.1f), X (0.46f), Y (0.95f), X (0.62f), Y (0.95f)); p.cubicTo (X (0.78f), Y (0.95f), X (0.82f), Y (0.3f), X (1), Y (0.3f));
                g.strokePath (p, line);
            }
            else if (cat == "Compressor" || cat == "Limiter" || cat == "Dynamics" || cat == "De-esser" || cat == "Mastering")
            {
                p.startNewSubPath (X (0.05f), Y (1)); p.lineTo (X (0.52f), Y (0.35f)); p.lineTo (X (1), Y (cat == "Limiter" ? 0.35f : 0.1f));
                g.strokePath (p, line);
            }
            else if (cat == "Reverb")
                for (int i = 0; i < 16; ++i) { const float h = r.getHeight() * std::exp (-(float) i / 5.5f); g.fillRoundedRectangle (X ((float) i / 16.0f), r.getCentreY() - h * 0.5f, r.getWidth() * 0.028f, jmax (1.5f, h), 1.0f); }
            else if (cat == "Delay")
                for (int i = 0; i < 5; ++i)
                {
                    const float d = r.getHeight() * (0.72f - (float) i * 0.13f);
                    g.setColour (col.withMultipliedAlpha (1.0f - (float) i * 0.17f)); g.fillEllipse (Rectangle<float> (d, d).withCentre ({ X (0.1f + (float) i * 0.2f), r.getCentreY() }));
                }
            else if (cat == "Saturation" || cat == "Distortion")
            {
                p.startNewSubPath (X (0), Y (1)); p.cubicTo (X (0.4f), Y (1), X (0.35f), Y (0), X (0.55f), Y (0)); p.lineTo (X (1), Y (0)); g.strokePath (p, line);
            }
            else if (cat == "Vocal")
                for (int i = 0; i < 20; ++i)
                {
                    const float h = r.getHeight() * (0.18f + 0.82f * std::abs (std::sin ((float) i * 1.7f) * std::cos ((float) i * 0.5f)));
                    g.fillRoundedRectangle (X ((float) i / 20.0f), r.getCentreY() - h * 0.5f, r.getWidth() * 0.024f, h, 1.0f);
                }
            else if (cat == "Pitch")
            {
                p.startNewSubPath (X (0), Y (0.85f));
                for (auto [x, y] : { std::pair<float, float> { 0.22f, 0.85f }, { 0.22f, 0.45f }, { 0.45f, 0.45f }, { 0.45f, 0.65f }, { 0.66f, 0.65f }, { 0.66f, 0.1f }, { 1.0f, 0.1f } }) p.lineTo (X (x), Y (y));
                g.strokePath (p, line);
            }
            else if (cat == "Modulation")
            {
                for (int i = 0; i <= 60; ++i) { const float x = (float) i / 60.0f, y = 0.5f - 0.42f * std::sin (x * 12.566f); if (i == 0) p.startNewSubPath (X (x), Y (y)); else p.lineTo (X (x), Y (y)); }
                g.strokePath (p, line);
            }
            else if (cat == "Instrument")
            {
                for (int i = 0; i < 7; ++i) g.fillRoundedRectangle (X (0.14f + (float) i * 0.105f), Y (0), r.getWidth() * 0.09f, r.getHeight(), 1.5f);
                g.setColour (Colours::black.withAlpha (0.75f));
                for (int i : { 0, 1, 3, 4, 5 }) g.fillRect (X (0.14f + (float) i * 0.105f + 0.07f), Y (0), r.getWidth() * 0.06f, r.getHeight() * 0.58f);
            }
            else
                for (int i = 0; i < 9; ++i) { const float h = r.getHeight() * (0.3f + 0.7f * std::abs (std::sin ((float) i * 0.9f + 0.6f))); g.fillRoundedRectangle (X ((float) i / 9.0f + 0.02f), r.getBottom() - h, r.getWidth() * 0.07f, h, 1.5f); }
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

        int tileAt (Point<int> p) const { for (int i = 0; i < rects.size(); ++i) if (rects[i].contains (p)) return i; return -1; }
        // (2026-12-27) a tile dragged into the chain
        void mouseDrag (const MouseEvent& e) override
        {
            if (dragged < 0)
            {
                if (e.getDistanceFromDragStart() < 6 || e.mods.isPopupMenu() || owner->instruments) return;
                dragged = tileAt (e.getMouseDownPosition());
            }
            if (isPositiveAndBelow (dragged, owner->shown.size())) owner->dragOver (owner->shown.getReference (dragged).name, e.getEventRelativeTo (owner).getPosition());
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (const int d = std::exchange (dragged, -1); d >= 0)
            {
                if (isPositiveAndBelow (d, owner->shown.size())) { const auto ch = owner->shown[d]; owner->dropOn (e.getEventRelativeTo (owner).getPosition(), [o = owner, ch] (int place) { o->putAt (ch, place); }); }
                return;
            }
            if (e.getDistanceFromDragStart() > 5) return;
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
    UI::FlatButton manage { String (juce::CharPointer_UTF8 ("Plug-in manager\xe2\x80\xa6")) };
    //==============================================================================
    // (2026-12-27, design/quickfx_v2.png)
    FxChainView chain { project };
    bool full = Settings::get().getBoolValue ("quickFx.full", false);
    String type;                                            // the type chosen in the row of types (empty: all)
    String sizeKey() const { return mode == Mode::slot ? "slotSearch" : full ? "quickFx3Full" : "quickFx3"; }
    Point<int> keptSize() const
    {
        const bool slot = mode == Mode::slot;
        return { jmax (slot ? 420 : 600, Settings::get().getIntValue (sizeKey() + "W", slot ? 620 : full ? 1060 : 820)), jmax (slot ? 280 : 420, Settings::get().getIntValue (sizeKey() + "H", slot ? 440 : full ? 780 : 606)) };
    }
    struct TrackChip : public UI::FlatButton
    {
        using UI::FlatButton::FlatButton;
        Colour col { 0xff808080 };
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto& c = P(); auto r = getLocalBounds();
            g.setColour (c.bg3.brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (r.toFloat(), 7.0f);
            r.reduce (10, 0);
            g.setColour (col); g.fillRoundedRectangle (r.removeFromLeft (9).toFloat().withSizeKeepingCentre (9, 9), 2.0f); r.removeFromLeft (8);
            const auto m = r.removeFromRight (12).toFloat().getCentre();
            Path p; p.startNewSubPath (m.x - 3.5f, m.y - 1.8f); p.lineTo (m.x, m.y + 1.8f); p.lineTo (m.x + 3.5f, m.y - 1.8f);
            g.setColour (c.text2); g.strokePath (p, PathStrokeType (1.4f));
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold)); g.drawText (getButtonText(), r, Justification::centredLeft, true);
        }
    } trackB { "" };
    struct SizeButton : public UI::FlatButton
    {
        using UI::FlatButton::FlatButton;
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto& c = P(); g.setColour (c.bg3.brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
            const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (11, 11);
            Path p; p.startNewSubPath (r.getBottomLeft()); p.lineTo (r.getTopRight());
            p.startNewSubPath (r.getRight() - 5, r.getY()); p.lineTo (r.getTopRight()); p.lineTo (r.getRight(), r.getY() + 5);
            p.startNewSubPath (r.getX(), r.getBottom() - 5); p.lineTo (r.getBottomLeft()); p.lineTo (r.getX() + 5, r.getBottom());
            g.setColour (c.text); g.strokePath (p, PathStrokeType (1.5f));
        }
    } sizeB { "" };

    // the types as round buttons with their colours; those that do not fit are in the last one
    struct TypeRow : public Component
    {
        std::function<void (const String&)> onClick;
        void set (const StringArray& t, const String& sel) { if (t != items || sel != chosen) { items = t; chosen = sel; resized(); repaint(); } }
        void resized() override
        {
            cells.clear(); int x = 0; const int h = getHeight();
            auto width = [] (const String& t, bool dot) { return GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f), Font::bold), t) + (dot ? 38 : 26); };
            cells.push_back ({ 0, 0, width ("All", false), h }); x = cells[0].getRight() + 6;
            fits = 0;
            for (int i = 0; i < items.size(); ++i)
            {
                const int w = width (items[i], true);
                if (x + w > getWidth() - (i + 1 < items.size() ? 80 : 0)) break;
                cells.push_back ({ x, 0, w, h }); x += w + 6; ++fits;
            }
            more = fits < items.size() ? Rectangle<int> (x, 0, jmax (40, jmin (150, getWidth() - x)), h) : Rectangle<int>();
        }
        void paint (Graphics& g) override
        {
            auto& c = P();
            auto pill = [&] (Rectangle<int> a, const String& t, const String& kind, bool on, bool over)
            {
                const auto r = a.toFloat(); const float k = r.getHeight() * 0.5f;
                if (on) { g.setColour (c.neutralOn); g.fillRoundedRectangle (r, k); }
                else { if (over) { g.setColour (c.text.withAlpha (0.07f)); g.fillRoundedRectangle (r, k); } g.setColour (c.line.brighter (0.15f)); g.drawRoundedRectangle (r.reduced (0.5f), k, 1.0f); }
                auto t2 = a.reduced (10, 0);
                if (kind.isNotEmpty()) { g.setColour (ButtonGrid::colourFor (kind)); g.fillRoundedRectangle (t2.removeFromLeft (8).toFloat().withSizeKeepingCentre (8, 8), 2.0f); t2.removeFromLeft (6); }
                g.setColour (on ? c.onNeutral() : c.text2); g.setFont (FontOptions (UI::fs (12.0f), on ? Font::bold : Font::plain)); g.drawText (t, t2, kind.isEmpty() ? Justification::centred : Justification::centredLeft, true);
            };
            for (int i = 0; i < (int) cells.size(); ++i) pill (cells[(size_t) i], i == 0 ? String ("All") : items[i - 1], i == 0 ? String() : items[i - 1], i == 0 ? chosen.isEmpty() : items[i - 1] == chosen, i == over);
            if (! more.isEmpty()) { const bool in = items.indexOf (chosen) >= fits; pill (more, in ? chosen : String (juce::CharPointer_UTF8 ("More \xe2\x96\xbe")), in ? chosen : String(), in, over == 1000); }
        }
        int at (Point<int> p) const { for (int i = 0; i < (int) cells.size(); ++i) if (cells[(size_t) i].contains (p)) return i; return more.contains (p) ? 1000 : -1; }
        void mouseMove (const MouseEvent& e) override { if (const int a = at (e.getPosition()); a != over) { over = a; repaint(); } }
        void mouseExit (const MouseEvent&) override { over = -1; repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            const int i = at (e.getPosition()); if (i < 0) return;
            auto choose = [this] (const String& t) { if (onClick) onClick (t == chosen ? String() : t); };
            if (i < 1000) { choose (i == 0 ? String() : items[i - 1]); return; }
            PopupMenu m;
            for (int k = fits; k < items.size(); ++k) m.addItem (items[k], true, items[k] == chosen, [sp = SafePointer<TypeRow> (this), t = items[k]] { if (sp != nullptr && sp->onClick) sp->onClick (t == sp->chosen ? String() : t); });
            m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (more)));
        }
        StringArray items; String chosen; std::vector<Rectangle<int>> cells; Rectangle<int> more; int fits = 0, over = -1;
    } types;

    // the user's saved chains
    struct ChainCards : public Component, public SettableTooltipClient
    {
        QuickFXPalette* owner = nullptr;
        Array<FxChainFile> shown; bool search = false; int over = -1, fits = 0;
        void fill (const String& typed)
        {
            search = typed.isNotEmpty(); shown.clear();
            for (auto& c : FxChainFile::all()) if (typed.isEmpty() || FxSearch::score (typed, c.name, {}, c.plugins + " chain") > 0) shown.add (c);
            repaint();
        }
        // cards, then "all of them" when they do not fit, then "save"
        static constexpr int saveW = 138, gap = 8;
        int cardW() const { return jlimit (120, 210, (getWidth() - (search ? 0 : saveW + gap) + gap) / jmax (1, jmin (4, shown.size())) - gap); }
        Rectangle<int> cell (int i) const { return { i * (cardW() + gap), 0, cardW(), getHeight() }; }
        int count() const { const int room = getWidth() - (search ? 0 : saveW + gap), n = jmax (1, (room + gap) / (cardW() + gap)); return jmin (n, shown.size()); }
        Rectangle<int> save() const { return search ? Rectangle<int>() : Rectangle<int> (count() * (cardW() + gap), 0, saveW, getHeight()); }
        void paint (Graphics& g) override
        {
            auto& c = P(); const int n = count();
            for (int i = 0; i < n; ++i)
            {
                const auto r = cell (i); const bool rest = i == n - 1 && shown.size() > n;
                g.setColour (c.bg3.brighter (i == over ? 0.09f : 0.0f)); g.fillRoundedRectangle (r.toFloat(), 8.0f);
                auto t = r.reduced (10, 5);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
                if (rest) { g.drawText ("All " + String (shown.size()) + String (juce::CharPointer_UTF8 (" chains \xe2\x96\xbe")), r, Justification::centred, true); continue; }
                g.drawText (shown.getReference (i).name, t.removeFromTop (17), Justification::centredLeft, true);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f))); g.drawText (shown.getReference (i).plugins, t, Justification::centredLeft, true);
            }
            if (const auto s = save(); ! s.isEmpty())
            {
                Path o, d; o.addRoundedRectangle (s.toFloat().reduced (0.6f), 8.0f); const float dash[] = { 4.0f, 3.0f }; PathStrokeType (1.1f).createDashedStroke (d, o, dash, 2);
                g.setColour (over == 1000 ? c.text : c.text3); g.fillPath (d);
                g.setColour (over == 1000 ? c.text : c.text2); g.setFont (FontOptions (UI::fs (12.0f), Font::bold)); g.drawText ("+ Save This Chain", s, Justification::centred);
            }
        }
        int at (Point<int> p) const { for (int i = 0; i < count(); ++i) if (cell (i).contains (p)) return i; return save().contains (p) ? 1000 : -1; }
        void mouseMove (const MouseEvent& e) override { if (const int a = at (e.getPosition()); a != over) { over = a; repaint(); } }
        void mouseExit (const MouseEvent&) override { over = -1; repaint(); }
        String getTooltip() override { const int i = at (getMouseXYRelative()); return isPositiveAndBelow (i, count()) ? shown.getReference (i).name + "\n" + shown.getReference (i).plugins : String(); }
        void mouseUp (const MouseEvent& e) override
        {
            const int i = at (e.getPosition());
            if (i == 1000) { owner->saveChain(); return; }
            if (i < 0) return;
            if (i == count() - 1 && shown.size() > count())
            {
                PopupMenu m;
                for (auto& c : shown) { PopupMenu s; owner->fillChainMenu (s, c); m.addSubMenu (c.name + "   " + c.plugins, s, true, nullptr, false, 0); }
                m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cell (i))));
                return;
            }
            const auto c = shown[i];
            if (e.mods.isPopupMenu()) { PopupMenu m; owner->fillChainMenu (m, c); m.showMenuAsync (PopupMenu::Options().withMousePosition()); }
            else owner->putChain (c, e.mods.isAltDown());
        }
    } chainCards;

    // what is dragged, under the mouse
    struct Ghost : public Component
    {
        String text;
        Ghost() { setInterceptsMouseClicks (false, false); }
        void paint (Graphics& g) override
        {
            g.setColour (Colour (0xff17539c)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f); g.setColour (Colours::white.withAlpha (0.8f)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.6f), 7.0f, 1.2f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (12.0f), Font::bold)); g.drawFittedText (text, getLocalBounds().reduced (8, 0), Justification::centred, 1, 0.8f);
        }
    } ghost;

    void refreshChain()
    {
        if (mode != Mode::palette) return;
        const bool ok = project.getEditPtr() != nullptr && LiveEdit::current != nullptr;
        const int h = chain.wantedHeight();
        chain.refresh (ok ? targetTrack : nullptr, ok);
        auto col = targetTrack == nullptr ? Colour (0xff9a9a9a) : targetTrack->getColour(); if (col.isTransparent()) col = Colour (0xff9a9a9a);
        const auto name = targetTrack == nullptr ? String ("Master") : targetTrack->getName();
        if (trackB.getButtonText() != name || trackB.col != col) { trackB.col = col; trackB.setButtonText (name); trackB.repaint(); }
        if (h != chain.wantedHeight()) { resized(); repaint(); }
    }
    void setFull (bool f)
    {
        full = f; Settings::get().setValue ("quickFx.full", f);
        // (the sizes of both are kept; the window follows its content, inside the screen)
        const auto z = keptSize(); setSize (z.x, z.y);
        if (auto* top = findParentComponentOfClass<TopLevelWindow>())
            if (auto* d = Desktop::getInstance().getDisplays().getDisplayForRect (top->getScreenBounds()))
                top->setBounds (top->getBounds().constrainedWithin (d->userArea));
        filter();
    }
    void showTrackMenu()
    {
        if (project.getEditPtr() == nullptr) return;
        PopupMenu m;
        m.addItem ("Master", true, targetTrack == nullptr, [this] { project.selectMaster(); refreshTarget(); search.grabKeyboardFocus(); });
        m.addSeparator();
        for (auto* t : te::getAllTracks (project.getEdit()))
        {
            if (! t->isAudioTrack() && ! t->isFolderTrack()) continue;
            int depth = 0; for (auto* p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) ++depth;
            m.addItem (String::repeatedString ("    ", depth) + t->getName(), true, t == targetTrack, [this, id = t->itemID]
            { if (project.getEditPtr() != nullptr) if (auto* x = te::findTrackForID (project.getEdit(), id)) { project.selectTrack (x); refreshTarget(); search.grabKeyboardFocus(); } });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&trackB).withMinimumWidth (trackB.getWidth()));
    }

    // ---- a tile over the chain
    void dragOver (const String& name, Point<int> p)
    {
        if (ghost.text != name) { ghost.text = name; ghost.repaint(); }
        ghost.setBounds (Rectangle<int> (118, 34).withCentre (p)); ghost.setVisible (true); ghost.toFront (false);
        const int at = chain.placeAt (p - chain.getPosition());
        if (at != chain.dropAt) { chain.dropAt = at; chain.repaint(); }
    }
    void dropOn (Point<int> p, const std::function<void (int)>& put)
    {
        ghost.setVisible (false); chain.dropAt = -1; chain.repaint();
        const int at = chain.placeAt (p - chain.getPosition());
        if (at >= 0) put (at);
    }
    void putAt (const PluginChoice& ch, int place)
    {
        refreshTarget();
        chain.replacing = nullptr; chain.insertAt = jmin (place, (int) chain.items.size());
        insertChoice (ch, {});
    }

    // ---- the saved chains
    void putChain (const FxChainFile& c, bool replaceAll)
    {
        if (project.getEditPtr() == nullptr) return;
        if (targetProvider) targetTrack = targetProvider();
        if (Tools::loadChain (project.getEdit(), targetTrack, c.file, replaceAll, (replaceAll ? "Chain in place: " : "Add chain: ") + c.name) == 0)
        { AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Chain", "\"" + c.name + "\" has no plug-ins that can be loaded."); return; }
        FxChainFile::used (c.name);
        refreshChain();
        if (searching()) { search.setText ({}, true); } else filter();
        search.grabKeyboardFocus();
    }
    void fillChainMenu (PopupMenu& m, const FxChainFile& c)
    {
        auto sp = SafePointer<QuickFXPalette> (this);
        m.addItem ("Add", [sp, c] { if (sp != nullptr) sp->putChain (c, false); });
        m.addItem ("In Place of All Plug-ins of the Track", [sp, c] { if (sp != nullptr) sp->putChain (c, true); });
        m.addSeparator();
        m.addItem ("Save the Track's Chain into It", ! chain.items.empty(), false, [sp, c] { if (sp != nullptr) sp->writeChain (c.name); });
        m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [sp, c]
        {
            if (sp == nullptr) return;
            sp->askName ("Rename Chain", c.name, [sp, c] (const String& n)
            {
                const auto to = Tools::chainsDir().getChildFile (n + ".maxchain");
                if (n == c.name) return;
                if (to.existsAsFile()) { AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Rename Chain", "There is a chain with this name already."); return; }
                if (c.file.moveFileTo (to)) { FxChainFile::used (n); if (sp != nullptr) sp->filter(); }
            });
        });
        m.addItem ("Move to Trash", [sp, c] { c.file.moveToTrash(); if (sp != nullptr) sp->filter(); });
    }
    void askName (const String& title, const String& text, std::function<void (const String&)> done)
    {
        auto* w = new AlertWindow (title, {}, MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", text, "Name");
        w->addButton (title.startsWith ("Rename") ? "Rename" : "Save", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([w, done] (int r)
        {
            const auto n = File::createLegalFileName (w->getTextEditorContents ("name").trim()).substring (0, 60);
            if (r == 1 && n.isNotEmpty()) done (n);
        }), true);
        if (auto* e = w->getTextEditor ("name")) { e->grabKeyboardFocus(); e->selectAll(); }
    }
    void saveChain()
    {
        refreshTarget();
        auto* l = chain.list();
        if (l == nullptr || ! TrackHelpers::hasFx (*l)) { AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Save This Chain", "The track has no plug-ins yet."); return; }
        askName ("Save This Chain", targetTrack == nullptr ? String ("Master") : targetTrack->getName(), [sp = SafePointer<QuickFXPalette> (this)] (const String& n)
        {
            if (sp == nullptr) return;
            if (! Tools::chainsDir().getChildFile (n + ".maxchain").existsAsFile()) { sp->writeChain (n); return; }
            AlertWindow::showAsync (MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::QuestionIcon, "Save This Chain", "\"" + n + "\" is there already. Put this one in its place?", "Replace", "Cancel", sp),
                                    [sp, n] (int r) { if (r == 1 && sp != nullptr) sp->writeChain (n); });
        });
    }
    void writeChain (const String& n)
    {
        if (project.getEditPtr() == nullptr) return;
        if (targetProvider) targetTrack = targetProvider();
        if (Tools::saveChain (project.getEdit(), targetTrack, Tools::chainsDir().getChildFile (n + ".maxchain"))) FxChainFile::used (n);
        else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Chain", "The chain could not be saved.");
        filter();
    }
public:
    // a floating Quick FX window: stays open, inserts on whatever track is selected now
    bool stayOpen = false;
    std::function<te::Track*()> targetProvider;
    // (2026-12-26, tools-27) the window is kept: a plug-in scanned since is in it when it opens again (the list itself is kept elsewhere)
    void reload() { all = PluginChoice::all (project.engine, true); type = {}; refreshChain(); filter(); }
    // (test, hook "qfxtest")
    int selfTest (bool picture)
    {
        int fails = 0;
        auto ok = [&] (bool good, const String& what) { std::cout << "QFX " << (good ? "ok " : "FAIL ") << what << std::endl; if (! good) ++fails; };
        auto choice = [this] (const String& n) { for (auto& c : all) if (c.name == n) return c; std::cout << "QFX FAIL no " << n << std::endl; return PluginChoice(); };
        auto names = [this] { StringArray n; for (auto& i : chain.items) n.add (i.plugin->getName() + (i.plugin->isEnabled() ? "" : " off")); return n.joinIntoString (", "); };
        auto is = [&] (const String& want, const String& what) { refreshChain(); ok (names() == want, what + ": " + names()); };
        auto& um = project.getEdit().getUndoManager();
        refreshTarget();
        Tools::chainsDir().getChildFile ("QFX test.maxchain").deleteFile();
        for (auto& s : TrackHelpers::fxSlots (*chain.list())) s.second->deleteFromParent();
        is ({}, "empty track");
        for (auto n : { "Max EQ", "Max Compressor", "MS Delay" }) insertChoice (choice (n), {});
        const auto three = [&] { refreshChain(); return names(); }();
        const String eq = chain.items[0].plugin->getName(), comp = chain.items[1].plugin->getName(), del = chain.items[2].plugin->getName();
        ok (chain.items.size() == 3, "three added: " + three);
        chain.moveItem (2, 0); is (del + ", " + eq + ", " + comp, "the last one moved to the front");
        um.undo(); is (three, "undo");
        chain.moveItem (0, 3); is (comp + ", " + del + ", " + eq, "the first one moved to the end"); um.undo(); is (three, "undo");
        putAt (choice ("Max Tape"), 1); const String tape = chain.items[1].plugin->getName(); is (eq + ", " + tape + ", " + comp + ", " + del, "one dropped between two");
        um.undo(); is (three, "undo");
        // replace and compare
        auto a = chain.items[1].plugin; auto par = a->getAutomatableParameter (0); if (par != nullptr) par->setParameter (par->getValueRange().getStart() + par->getValueRange().getLength() * 0.3f, dontSendNotification);
        const float set = par != nullptr ? par->getCurrentValue() : 0.0f;
        chain.markReplace (a); insertChoice (choice ("Max G-Bus"), {}); refreshChain();
        const String gbus = chain.items[1].plugin->getName();
        is (eq + ", " + gbus + ", " + del, "replaced in its place"); ok (gbus != comp && ! a->isEnabled() && chain.pair().valid() && chain.hasRow(), "A waits, off; B is heard");
        FxCompare::choose (chain.pair(), false); is (eq + ", " + comp + ", " + del, "A is heard"); ok (! chain.pair().b->isEnabled(), "B is off");
        ok (par == nullptr || std::abs (par->getCurrentValue() - set) < 1.0e-4f, "A kept its settings");
        FxCompare::choose (chain.pair(), true); refreshChain();
        chain.moveItem (1, 0); is (gbus + ", " + eq + ", " + del, "the pair moved together"); ok (TrackHelpers::fxSlots (*chain.list()).size() == 4 && chain.pair().valid(), "still both there"); um.undo(); refreshChain();
        chain.markReplace (chain.items[1].plugin); insertChoice (choice ("MS Compressor"), {}); refreshChain();
        ok (TrackHelpers::fxSlots (*chain.list()).size() == 4 && chain.pair().a == a, "a third one takes the place of B (" + names() + ")");
        // saving a chain takes only what is heard
        const auto f = Tools::chainsDir().getChildFile ("QFX test.maxchain"); const auto heard = names();
        writeChain ("QFX test"); ok (Tools::chainSummary (f) == heard.replace (", ", String (CharPointer_UTF8 (" \xc2\xb7 "))), "the saved chain: " + Tools::chainSummary (f));
        FxCompare::choose (chain.pair(), false); refreshChain(); FxCompare::keep (chain.pair()); is (three, "Keep A: as before"); ok (TrackHelpers::fxSlots (*chain.list()).size() == 3 && ! chain.hasRow(), "B is gone");
        FxChainFile mine; for (auto& c : FxChainFile::all()) if (c.name == "QFX test") mine = c;
        putChain (mine, false); is (three + ", " + heard, "chain added after the others"); um.undo(); is (three, "undo");
        putChain (mine, true); is (heard, "chain in place of all"); um.undo(); is (three, "undo");
        // the search
        auto first = [&] (const String& q) { search.setText (q, false); filter(); return shown.isEmpty() ? String ("-") : shown.getReference (0).name; };
        ok (first ("mxcomp") == "Max Compressor", "mxcomp: " + first ("mxcomp")); ok (first ("gbus") == "Max G-Bus", "gbus: " + first ("gbus")); ok (first ("max eq") == "Max EQ", "max eq: " + first ("max eq"));
        ok (first ("xyzqq") == "-", "nonsense finds nothing"); ok (FxSearch::score ("proq", "Pro-Q 3", "Maker", "EQ") > 0 && FxSearch::score ("pro q", "Pro-Q 3", "Maker", "EQ") > 0, "proq finds Pro-Q 3");
        first ("qfx test"); ok (chainCards.shown.size() >= 1 && chainCards.shown[0].name == "QFX test", "a chain found by its name");
        search.setText ({}, false); filter();
        type = "Reverb"; filter(); { bool only = ! shown.isEmpty(); for (auto& c : shown) only = only && c.category == "Reverb"; ok (only, "a type: only that one (" + String (shown.size()) + ")"); } type = {}; filter();
        if (picture) { chain.markReplace (chain.items[1].plugin); insertChoice (choice ("Max G-Bus"), {}); chain.items[2].plugin->setEnabled (false); writeChain ("My Vocal"); writeChain ("Drum Bus"); refreshChain(); resized(); }
        else { const bool was = full; const auto z = getLocalBounds(); setFull (! was); const auto z2 = getLocalBounds(); setFull (was); ok (z == getLocalBounds() && z != z2 && z.getWidth() >= 600, "small and big window: " + z.toString() + " / " + z2.toString()); }
        ok (getWidth() >= 600 && grid.rects.size() == shown.size() && ! viewport.getBounds().isEmpty(), "the window has its size: " + String (getWidth()) + " x " + String (getHeight()));
        f.deleteFile(); filter();
        std::cout << "QFX done failed=" << fails << std::endl;
        return fails;
    }
    void letGo() { targetTrack = nullptr; chain.letGo(); }          // the project is about to close
    void refreshTarget()
    {
        if (! targetProvider) return;
        targetTrack = project.getEditPtr() != nullptr ? targetProvider() : nullptr;
        updateHint();
        refreshChain();
    }
private:
    ComponentBoundsConstrainer constrainer;
    ResizableCornerComponent corner { this, &constrainer };
    Rectangle<int> sectionLabel, header, footer, chainsTitle;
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
        type = {};
        updateHint();
        filter();
        resized();
        repaint();
    }
    void updateHint()
    {
        if (mode != Mode::palette) return;
        const auto t = instruments ? String (juce::CharPointer_UTF8 ("Search instruments\xe2\x80\xa6  (click: a new track, \xe2\x8c\xa5 click: the selected track, \xe2\x8c\x98 click: pin)"))
                                   : String (juce::CharPointer_UTF8 ("Search plug-ins and chains\xe2\x80\xa6"));
        if (hint.getText() != t) hint.setText (t, dontSendNotification);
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
        return words.isEmpty() || FxSearch::score (words.joinIntoString (" "), c.name, c.maker, c.category + " " + formatOf (c)) > 0;       // (2026-12-27: written short or without the space it is found too)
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
            // (2026-12-27, design/quickfx_v2.png) the most used (the pinned ones before them); the big window: then every plug-in by its type;
            // a type chosen above: only that one; a search: one list, the best answer first
            grid.secs.clear();
            auto addSec = [this] (const String& title, Colour col, const Array<PluginChoice>& items, bool dot = true)
            {
                if (items.isEmpty()) return;
                ButtonGrid::Sec sc; sc.title = title; sc.col = col; sc.first = shown.size(); sc.count = items.size(); sc.dot = dot;
                grid.secs.add (sc); shown.addArray (items);
            };
            const auto favs = favourites();
            auto& counts = TrackHelpers::fxCounts();
            const auto last = Settings::recentFx();
            auto usedOf = [&] (const PluginChoice& c) { const auto it = counts.find (c.id); return (it != counts.end() ? it->second * 100 : 0) + (last.contains (c.id) ? 50 - last.indexOf (c.id) : 0); };
            auto byUse = [&] (Array<PluginChoice>& a)
            {
                std::stable_sort (a.begin(), a.end(), [&] (auto& x, auto& y)
                {
                    const int fx = favs.indexOf (x.id), fy = favs.indexOf (y.id);
                    if ((fx >= 0) != (fy >= 0)) return fx >= 0;
                    if (fx >= 0) return fx < fy;
                    const int ux = usedOf (x), uy = usedOf (y);
                    return ux != uy ? ux > uy : x.name.compareNatural (y.name) < 0;
                });
            };
            // the types in a studio order, then any others A-Z
            StringArray order { "EQ", "Compressor", "Dynamics", "Limiter", "De-esser", "Saturation", "Distortion", "Reverb", "Delay",
                                "Modulation", "Pitch", "Vocal", "Stereo", "Mastering", "Metering", "Utility" };
            std::map<String, Array<PluginChoice>> byType;
            for (auto& c : all) if (allowed (c)) byType[c.category.isEmpty() ? String ("Other") : c.category].add (c);
            StringArray extra; for (auto& kv : byType) if (! order.contains (kv.first) && kv.first != "Other") extra.add (kv.first);
            extra.sortNatural(); order.addArray (extra); order.add ("Other");
            StringArray have; for (auto& t : order) if (byType.count (t) != 0) have.add (t);
            if (type.isNotEmpty() && ! have.contains (type)) type = {};
            types.set (have, type);
            if (words.size() > 0)
            {
                const auto typed = words.joinIntoString (" ");
                Array<PluginChoice> hits; std::map<String, int> points;
                for (auto& c : all)
                {
                    if (! allowed (c) || (type.isNotEmpty() && c.category != type)) continue;
                    const int s = FxSearch::score (typed, c.name, c.maker, c.category + " " + formatOf (c));
                    if (s <= 0) continue;
                    const auto it = counts.find (c.id);
                    points[c.id] = s + (favs.contains (c.id) ? 12 : 0) + (it != counts.end() ? jmin (24, roundToInt (8.0 * std::log2 (1.0 + it->second))) : 0) + (last.contains (c.id) ? 3 : 0);
                    hits.add (c);
                }
                std::stable_sort (hits.begin(), hits.end(), [&] (auto& a, auto& b) { const int x = points[a.id], y = points[b.id]; return x != y ? x > y : a.name.compareNatural (b.name) < 0; });
                addSec ("Results", P().text2, hits, false);
            }
            else if (type.isNotEmpty()) { auto a = byType[type]; byUse (a); addSec (type, ButtonGrid::colourFor (type), a); }
            else
            {
                Array<PluginChoice> top;
                for (auto& c : all) if (allowed (c)) top.add (c);
                byUse (top);
                // (pinned and used ones; a new library: filled up with the first of each type)
                int n = 0; while (n < top.size() && (favs.contains (top.getReference (n).id) || usedOf (top.getReference (n)) > 0)) ++n;
                const int wanted = instruments || full ? 12 : 24;
                Array<PluginChoice> most; for (int i = 0; i < jmin (n, jmax (wanted, favs.size())); ++i) most.add (top.getReference (i));
                auto isIn = [&most] (const PluginChoice& c) { for (auto& x : most) if (x.id == c.id) return true; return false; };
                for (int k = 0; k < 6 && most.size() < 12; ++k)
                    for (auto& t : have) { auto a = byType[t]; if (k < a.size() && most.size() < 12 && ! isIn (a.getReference (k))) most.add (a.getReference (k)); }
                addSec (instruments ? "Instruments you use most" : "Most used", P().text2, most, false);
                if (full || instruments)
                    for (auto& t : have) { auto a = byType[t]; std::sort (a.begin(), a.end(), [] (auto& x, auto& y) { return x.name.compareNatural (y.name) < 0; }); addSec (t, ButtonGrid::colourFor (t), a); }
            }
            chainCards.fill (words.joinIntoString (" "));
            resized();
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
            else if (! instruments && ! chainCards.shown.isEmpty()) putChain (chainCards.shown.getFirst(), mods.isAltDown());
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
            // (2026-12-27) the chain says where: in place of the one marked there, or between two
            const bool here = mode == Mode::palette && chain.there && chain.track == targetTrack;
            if (here && chain.replacing != nullptr)
            {
                const auto old = std::exchange (chain.replacing, te::Plugin::Ptr());
                if (const auto p = FxCompare::replace (edit, targetTrack, old, choice)) chain.shownPair = FxCompare::pairOf (*p);
            }
            else
            {
                const int at = here ? std::exchange (chain.insertAt, -1) : -1;
                TrackHelpers::addPluginToTrack (edit, targetTrack, choice, mode == Mode::slot ? targetSlot : at >= 0 ? chain.slotBefore (at) : -1);
            }
        }
        refreshChain();
        if (stayOpen) { search.setText ({}, true); search.grabKeyboardFocus(); return; }
        close();
    }

    void showManageMenu()
    {
        PopupMenu m;
        auto& pm = project.engine.getPluginManager();
        if (mode == Mode::palette)
        {
            m.addItem (String (CharPointer_UTF8 ("Open Chains Folder\xe2\x80\xa6")), [] { Tools::chainsDir().revealToUser(); });
            m.addSeparator();
        }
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
    void letGo() { palette->letGo(); }
    QuickFXPalette& content() { return *palette; }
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
        if (! isVisible() || LiveEdit::current == nullptr) return;
        // (2026-12-26, app-8-15) not over a tool window or a dialog of ours that is being used (it opened behind this one)
        auto* active = TopLevelWindow::getActiveTopLevelWindow();
        auto front = Process::isForegroundProcess() && ! (active != nullptr && active != this && (active->getProperties().contains ("maxTool") || active->getProperties().contains ("maxDialog")));
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
        palette->refreshTarget();
    }
};

