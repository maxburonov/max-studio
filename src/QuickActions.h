#pragma once
// included from Main.cpp

//==============================================================================
// Quick Actions (next to Quick FX, Ctrl+Q): any action as a button, plus your own
// macros = several actions run one after the other with a single click.
// Macros are kept by action name, so they survive updates. Every macro (no limit since 307) also shows up
// in the Action List ("Quick Action 1"...) and can get a shortcut.
namespace QuickMacros
{
    // id: its own number (the command is macroBase + id), kept when others are deleted (2026-12-26, commands-17: it was the
    // place in the list, so deleting one moved the shortcuts of all after it)
    struct Macro { String name; StringArray steps; int id = -1; };

    inline int freeId (const Array<Macro>& ms)
    {
        for (int n = 0;; ++n)
        {
            bool used = false;
            for (auto& m : ms) used = used || m.id == n;
            if (! used) return n;
        }
    }

    inline Array<Macro> load()
    {
        Array<Macro> out;
        if (auto xml = parseXML (Settings::get().getValue ("quickMacros")))
            for (auto* m : xml->getChildIterator())
            {
                Macro mac { m->getStringAttribute ("name"), {}, m->getIntAttribute ("id", out.size()) };      // (saved before: its place, as its shortcut has it)
                for (auto* st : m->getChildIterator()) mac.steps.add (st->getStringAttribute ("action"));
                out.add (mac);
            }
        return out;
    }

    inline void save (const Array<Macro>& ms)
    {
        XmlElement x ("MACROS");
        int place = 0;
        for (auto& m : ms)
        {
            auto* e = x.createNewChildElement ("MACRO");
            e->setAttribute ("name", m.name);
            e->setAttribute ("id", m.id >= 0 ? m.id : place);
            ++place;
            for (auto& s : m.steps) e->createNewChildElement ("STEP")->setAttribute ("action", s);
        }
        Settings::get().setValue ("quickMacros", x.toString());
    }

    // (2026-12-26, design-32) a macro keeps its steps by name: the names before a renaming still find their command
    inline String nowCalled (const String& name)
    {
        return name.replace ("Plugin", "Plug-in").replace ("Item Properties", "Clip Properties").replace ("Mute Item", "Mute Clip").replace ("Glue Items", "Glue Clips")
                   .replace ("Set Loop to Marquee", "Set Cycle to Marquee")
                   .replace (String (CharPointer_UTF8 ("\xe2\x80\xa6")), {}).replace ("...", {}).toLowerCase();          // (app-8-16: "Rebuild Song...", "Learn my sounds")
    }

    inline CommandID idForName (ApplicationCommandManager& cm, String name)
    {
        if (name == "Close Plugin Windows") name = "Close Plug-in Window";        // (renamed 2026-12-26: a step saved before)
        for (auto& cat : cm.getCommandCategories())
            for (auto id : cm.getCommandsInCategory (cat))
                if (nowCalled (cm.getNameOfCommand (id)) == nowCalled (name)) return id;
        return 0;
    }

    // runs the steps in order; a short pause between steps lets the edit settle
    inline void run (ApplicationCommandManager& cm, const Macro& m, int index = 0)
    {
        if (index >= m.steps.size()) return;
        if (auto id = idForName (cm, m.steps[index])) cm.invokeDirectly (id, false);
        if (index + 1 < m.steps.size())
            MessageManager::callAsync ([&cm, m, index] { run (cm, m, index + 1); });
    }
}

//==============================================================================
// Macro editor: name + steps on the left, every action (searchable) on the right.
class MacroEditor : public Component, private ListBoxModel
{
public:
    MacroEditor (ApplicationCommandManager& cm, int macroIndex, std::function<void()> changed)
        : commands (cm), index (macroIndex), onChanged (std::move (changed))
    {
        auto ms = QuickMacros::load();
        if (isPositiveAndBelow (index, ms.size())) macro = ms[index];
        else { macro.name = "Macro " + String (ms.size() + 1); macro.id = QuickMacros::freeId (ms); }
        addAndMakeVisible (nameEd); nameEd.setText (macro.name, dontSendNotification);
        addAndMakeVisible (steps); steps.setModel (&stepModel); stepModel.owner = this; steps.setRowHeight (22);
        addAndMakeVisible (search); search.setTextToShowWhenEmpty ("Search actions", P().text3);
        UI::styleField (nameEd); UI::styleField (search);
        search.onTextChange = [this] { filter(); };
        addAndMakeVisible (all); all.setModel (this); all.setRowHeight (22);
        for (auto* b : { &addB, &removeB, &upB, &downB, &saveB, &cancelB }) addAndMakeVisible (b);
        addB.onClick = [this] { addSelected(); };
        removeB.onClick = [this] { auto r = steps.getSelectedRow(); if (isPositiveAndBelow (r, macro.steps.size())) { macro.steps.remove (r); steps.updateContent(); } };
        upB.onClick = [this] { auto r = steps.getSelectedRow(); if (r > 0) { macro.steps.move (r, r - 1); steps.updateContent(); steps.selectRow (r - 1); } };
        downB.onClick = [this] { auto r = steps.getSelectedRow(); if (r >= 0 && r + 1 < macro.steps.size()) { macro.steps.move (r, r + 1); steps.updateContent(); steps.selectRow (r + 1); } };
        saveB.main = true;
        saveB.onClick = [this]
        {
            macro.name = nameEd.getText().trim().isEmpty() ? String ("Macro") : nameEd.getText().trim();
            auto ms = QuickMacros::load();
            if (isPositiveAndBelow (index, ms.size())) ms.set (index, macro); else ms.add (macro);
            QuickMacros::save (ms);
            if (onChanged) onChanged();
            close();
        };
        cancelB.onClick = [this] { close(); };
        filter();
        setSize (720, 460);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText ("NAME", 12, 8, 60, 16, Justification::centredLeft);
        g.drawText ("STEPS (run top to bottom)", 12, 58, 220, 16, Justification::centredLeft);
        g.drawText ("ACTIONS  (double-click to add)", getWidth() / 2 + 6, 58, 260, 16, Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        r.removeFromTop (16);
        nameEd.setBounds (r.removeFromTop (26).withWidth (r.getWidth() / 2 - 12));
        r.removeFromTop (24);
        auto bottom = r.removeFromBottom (30);
        saveB.setBounds (bottom.removeFromRight (110)); bottom.removeFromRight (8);      // (2026-12-26, design-26: the main button at the right edge)
        cancelB.setBounds (bottom.removeFromRight (96));
        r.removeFromBottom (8);
        auto left = r.removeFromLeft (r.getWidth() / 2 - 6);
        r.removeFromLeft (12);
        auto lb = left.removeFromBottom (26);
        removeB.setBounds (lb.removeFromLeft (80)); lb.removeFromLeft (4);
        upB.setBounds (lb.removeFromLeft (40)); lb.removeFromLeft (4);
        downB.setBounds (lb.removeFromLeft (40));
        left.removeFromBottom (6);
        steps.setBounds (left);
        search.setBounds (r.removeFromTop (26));
        r.removeFromTop (6);
        addB.setBounds (r.removeFromBottom (26).removeFromLeft (140));
        r.removeFromBottom (6);
        all.setBounds (r);
    }

private:
    ApplicationCommandManager& commands;
    int index;
    std::function<void()> onChanged;
    QuickMacros::Macro macro;
    TextEditor nameEd, search;
    ListBox steps, all;
    StringArray shown;
    UI::FlatButton addB { CharPointer_UTF8 ("\xe2\x86\x90 Add step") }, removeB { "Remove" }, upB { CharPointer_UTF8 ("\xe2\x96\xb2") }, downB { CharPointer_UTF8 ("\xe2\x96\xbc") },
                   saveB { "Save macro" }, cancelB { "Cancel" };

    struct StepModel : public ListBoxModel
    {
        MacroEditor* owner = nullptr;
        int getNumRows() override { return owner->macro.steps.size(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
        {
            if (sel) g.fillAll (P().accent.withAlpha (0.3f));
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (String (row + 1) + ".", 4, 0, 24, h, Justification::centredRight);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (owner->macro.steps[row], 34, 0, w - 38, h, Justification::centredLeft, true);
        }
    } stepModel;

    void filter()
    {
        shown.clear();
        auto words = StringArray::fromTokens (search.getText().toLowerCase(), " ", {});
        words.removeEmptyStrings();
        for (auto& cat : commands.getCommandCategories())
            for (auto id : commands.getCommandsInCategory (cat))
            {
                auto name = commands.getNameOfCommand (id);
                if (name.startsWith ("Quick Action ")) continue;
                auto hay = (cat + " " + name).toLowerCase();
                bool ok = true;
                for (auto& w : words) if (! hay.contains (w)) { ok = false; break; }
                if (ok) shown.addIfNotAlreadyThere (name);
            }
        all.updateContent(); all.repaint();
    }

    void addSelected()
    {
        auto r = all.getSelectedRow();
        if (isPositiveAndBelow (r, shown.size())) { macro.steps.add (shown[r]); steps.updateContent(); steps.repaint(); }
    }

    int getNumRows() override { return shown.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
    {
        if (sel) g.fillAll (P().accent.withAlpha (0.3f));
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText (shown[row], 6, 0, w - 8, h, Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked (int, const MouseEvent&) override { addSelected(); }

    void close() { if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0); }
};

//==============================================================================
class QuickActionsPalette : public Component
{
public:
    QuickActionsPalette (ApplicationCommandManager& cm, std::function<void()> macrosChanged)
        : commands (cm), onMacrosChanged (std::move (macrosChanged))
    {
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty (String (CharPointer_UTF8 ("Search actions\xe2\x80\xa6  (\xe2\x86\xb5 runs the first one)")), P().text3);
        search.setFont (FontOptions (UI::fs (15.0f))); UI::styleField (search);
        search.onTextChange = [this] { rebuild(); };
        search.onReturnKey = [this] { if (auto* b = buttons[jmax (0, cur)]) b->triggerClick(); };
        search.onEscapeKey = [this] { close(); };
        search.addKeyListener (&navKeys);     // arrows walk the buttons, Return runs the highlighted one
        addAndMakeVisible (newB);
        newB.onClick = [this] { editMacro (-1); };
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&grid, false);
        viewport.setScrollBarsShown (true, false);
        rebuild();
        setSize (Settings::get().getIntValue ("quickActionsW", 560), Settings::get().getIntValue ("quickActionsH", 400));
        constrainer.setSizeLimits (380, 240, 1200, 1000);
        addAndMakeVisible (corner);
    }

    void parentHierarchyChanged() override { search.grabKeyboardFocus(); }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText (search.getText().isEmpty() ? String (CharPointer_UTF8 ("MACROS  \xc2\xb7  right-click to edit  \xc2\xb7  type to find any action")) : String ("RESULTS"), label, Justification::centredLeft);
    }

    void resized() override
    {
        Settings::get().setValue ("quickActionsW", getWidth());
        Settings::get().setValue ("quickActionsH", getHeight());
        corner.setBounds (getWidth() - 16, getHeight() - 16, 16, 16);
        auto r = getLocalBounds().reduced (12);
        search.setBounds (r.removeFromTop (38));
        r.removeFromTop (8);
        auto top = r.removeFromTop (22);
        newB.setBounds (top.removeFromRight (120));
        label = top;
        r.removeFromTop (6);
        viewport.setBounds (r);
        layoutGrid();
    }

private:
    ApplicationCommandManager& commands;
    std::function<void()> onMacrosChanged;
    TextEditor search;
    UI::FlatButton newB { "+ New macro" };
    Viewport viewport;
    Component grid;
    OwnedArray<UI::FlatButton> buttons;
    Rectangle<int> label;
    ComponentBoundsConstrainer constrainer;
    ResizableCornerComponent corner { this, &constrainer };

    void close() { if (auto* box = findParentComponentOfClass<CallOutBox>()) box->dismiss(); }

    int cols = 2, cur = -1;      // cur -1 = still typing in the search box
    struct NavKeys : public KeyListener
    {
        QuickActionsPalette& o;
        NavKeys (QuickActionsPalette& p) : o (p) {}
        bool keyPressed (const KeyPress& k, Component*) override { return o.navigate (k); }
    };
    NavKeys navKeys { *this };

    bool navigate (const KeyPress& k)
    {
        if (buttons.isEmpty()) return false;
        int d = k.isKeyCode (KeyPress::downKey) ? cols : k.isKeyCode (KeyPress::upKey) ? -cols : 0;
        if (d == 0 && cur >= 0) d = k.isKeyCode (KeyPress::rightKey) ? 1 : k.isKeyCode (KeyPress::leftKey) ? -1 : 0;
        if (d == 0) return false;
        int to = cur < 0 ? (d > 0 ? 0 : -1) : cur + d;
        if (to < 0 && d == -cols) to = -1;                       // Up from the top row: back to typing
        else to = jlimit (0, buttons.size() - 1, to);
        setCurrent (to);
        return true;
    }

    void setCurrent (int i)
    {
        cur = i;
        for (int n = 0; n < buttons.size(); ++n) buttons[n]->setToggleState (n == cur, dontSendNotification);
        if (auto* b = buttons[cur])
        {
            auto r = b->getBounds();
            auto vy = viewport.getViewPositionY(), vh = viewport.getViewHeight();
            if (r.getY() < vy) viewport.setViewPosition (0, r.getY());
            else if (r.getBottom() > vy + vh) viewport.setViewPosition (0, r.getBottom() - vh);
        }
    }

    void rebuild()
    {
        buttons.clear();
        auto q = search.getText().trim().toLowerCase();
        auto words = StringArray::fromTokens (q, " ", {});
        words.removeEmptyStrings();
        auto macros = QuickMacros::load();
        for (int i = 0; i < macros.size(); ++i)
        {
            auto m = macros[i];
            bool ok = true;
            for (auto& w : words) if (! m.name.toLowerCase().contains (w)) ok = false;
            if (! ok) continue;
            auto* b = buttons.add (new UI::FlatButton (String (CharPointer_UTF8 ("\xe2\x96\xb6 ")) + m.name));
            b->setTooltip (m.steps.joinIntoString (String (CharPointer_UTF8 ("  \xe2\x86\x92  "))));
            b->onClick = [this, m] { close(); auto& cm = commands; MessageManager::callAsync ([&cm, m] { QuickMacros::run (cm, m); }); };
            b->setConnectedEdges (0);
            b->getProperties().set ("macro", i);
            b->addMouseListener (this, false);
            grid.addAndMakeVisible (b);
        }
        if (! words.isEmpty())
            for (auto& cat : commands.getCommandCategories())
                for (auto id : commands.getCommandsInCategory (cat))
                {
                    auto name = commands.getNameOfCommand (id);
                    auto hay = (cat + " " + name).toLowerCase();
                    bool ok = true;
                    for (auto& w : words) if (! hay.contains (w)) { ok = false; break; }
                    if (! ok || buttons.size() > 80) continue;
                    auto* b = buttons.add (new UI::FlatButton (name));
                    auto keys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (id);
                    b->setTooltip (cat + (keys.isEmpty() ? String() : String (CharPointer_UTF8 ("  \xc2\xb7  ")) + keys.getFirst().getTextDescriptionWithIcons()));
                    b->onClick = [this, id] { close(); auto& cm = commands; MessageManager::callAsync ([&cm, id] { cm.invokeDirectly (id, false); }); };
                    grid.addAndMakeVisible (b);
                }
        layoutGrid();
        cur = -1;
        repaint();
    }

    void layoutGrid()
    {
        auto w = jmax (100, viewport.getWidth() - 10);
        cols = jmax (2, w / 170);
        int bw = (w - (cols - 1) * 6) / cols, bh = 40;
        for (int i = 0; i < buttons.size(); ++i)
            buttons[i]->setBounds ((i % cols) * (bw + 6), (i / cols) * (bh + 6), bw, bh);
        grid.setSize (w, jmax (40, ((buttons.size() + cols - 1) / cols) * (bh + 6)));
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return;
        if (auto* b = dynamic_cast<Button*> (e.eventComponent))
            if (b->getProperties().contains ("macro"))
            {
                int i = b->getProperties()["macro"];
                PopupMenu m;
                m.addItem (String (juce::CharPointer_UTF8 ("Edit Macro\xe2\x80\xa6")), [this, i] { editMacro (i); });
                m.addItem ("Delete Macro", [this, i] { deleteMacro (i); });
                m.showMenuAsync ({});
            }
    }

    void deleteMacro (int i)
    {
        auto ms = QuickMacros::load();
        if (! isPositiveAndBelow (i, ms.size())) return;
        const int id = ms[i].id;
        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Delete \"" + ms[i].name + "\"?", "The macro and its shortcut are deleted. There is no undo for this.", "Delete", "Cancel", nullptr,
            ModalCallbackFunction::create ([sp = SafePointer<QuickActionsPalette> (this), &cm = commands, changed = onMacrosChanged, id] (int r)
            {
                if (r == 0) return;
                auto list = QuickMacros::load();
                list.removeIf ([id] (const QuickMacros::Macro& x) { return x.id == id; });
                QuickMacros::save (list);
                cm.getKeyMappings()->clearAllKeyPresses (ActionIds::macroBase + id);        // (its number may be given to a new one)
                ContextKeys::clearCommand (ActionIds::macroBase + id);
                cm.removeCommand (ActionIds::macroBase + id);                               // (an empty slot is listed again by `changed`)
                if (changed) changed();
                if (sp != nullptr) sp->rebuild();
            }));
    }

    void editMacro (int i)
    {
        DialogWindow::LaunchOptions o;
        o.dialogTitle = i < 0 ? "New macro" : "Edit macro";
        o.dialogBackgroundColour = P().bg2;
        o.useNativeTitleBar = true;
        o.resizable = true;
        auto cb = onMacrosChanged;
        o.content.setOwned (new MacroEditor (commands, i, [cb] { if (cb) cb(); }));
        o.launchAsync();
        close();
    }
};
