#pragma once
#include "ChannelStrip.h"

//==============================================================================
// Quick Controls: the selected track's main knobs in one bottom panel —
// volume, pan and the first parameters of a chosen plugin in its chain.
class SmartControls : public Component, private ChangeListener, private Timer
{
public:
    SmartControls (Project& p) : project (p)
    {
        addAndMakeVisible (pluginBox);
        pluginBox.onChange = [this] { showPlugin (pluginBox.getSelectedItemIndex()); };
        addAndMakeVisible (openB);
        openB.onClick = [this] { if (current) current->showWindowExplicitly(); };
        addAndMakeVisible (volKnob);
        addAndMakeVisible (panKnob);
        project.selectionChanged.addChangeListener (this);
        startTimer (500);
    }

    ~SmartControls() override { project.selectionChanged.removeChangeListener (this); }

    void releaseEdit()
    {
        knobs.clear(); names.clear();
        volKnob.bind (nullptr); panKnob.bind (nullptr);
        current = nullptr; plugins.clear(); track = nullptr; master = false; shownKey = {};
        pluginBox.clear (dontSendNotification);
    }

    // (2026-12-26, mixer-40) a folder bus and the master too; the plug-in that is shown stays when the list changes
    te::PluginList* listShown()
    {
        if (project.getEditPtr() == nullptr) return nullptr;
        if (project.masterSelected) return &project.getEdit().getMasterPluginList();
        auto* t = project.selectedTrack.get();
        return t != nullptr && (t->isAudioTrack() || t->isFolderTrack()) ? &t->pluginList : nullptr;
    }
    String listKey()
    {
        String k (project.masterSelected ? "M" : project.selectedTrack != nullptr ? project.selectedTrack->itemID.toString() : String());
        if (auto* l = listShown()) for (auto pl : *l) k << "," << pl->itemID.toString();
        return k;
    }
    void timerCallback() override { if (isShowing() && project.getEditPtr() != nullptr && listKey() != shownKey) refresh(); }

    void refresh()
    {
        shownKey = listKey();
        master = project.masterSelected;
        track = master ? nullptr : project.selectedTrack.get();
        const te::Plugin::Ptr was = current;
        plugins.clear();
        pluginBox.clear (dontSendNotification);
        volKnob.bind (nullptr); panKnob.bind (nullptr);
        if (auto* list = listShown())
        {
            te::VolumeAndPanPlugin::Ptr vp;
            if (master) vp = project.getEdit().getMasterVolumePlugin(); else vp = ChannelStrip::volumeOf (*track);
            if (vp != nullptr)
            {
                volKnob.bind (vp->volParam.get());
                panKnob.bind (vp->panParam.get());
            }
            for (auto pl : list->getPlugins())
                if ((TrackHelpers::isFxPlugin (*pl) || pl->isSynth()) && dynamic_cast<te::VCAPlugin*> (pl) == nullptr)
                    plugins.add (pl);
            for (auto pl : plugins) pluginBox.addItem (pl->getName(), pluginBox.getNumItems() + 1);
        }
        volKnob.setEnabled (volKnob.isBound()); panKnob.setEnabled (panKnob.isBound());       // (a plain folder has no fader of its own)
        const int index = plugins.isEmpty() ? -1 : jmax (0, plugins.indexOf (was));
        pluginBox.setSelectedItemIndex (index, dontSendNotification);
        showPlugin (index);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (0, 0, getWidth(), 1);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (master ? String ("Master") : track ? track->getName() : String ("No track selected"), header.withWidth (220), Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        // (2026-12-26, design-38) right after the name, and called as in the menu
        const int nameW = GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (13.0f), Font::bold), track ? track->getName() : String ("No track selected"));
        g.drawText ("QUICK CONTROLS", header.withTrimmedLeft (jmin (220, nameW) + 12).withWidth (140), Justification::centredLeft);

        g.setFont (FontOptions (UI::fs (10.5f)));
        auto label = [&] (Component& k, const String& t)
        {
            g.setColour (c.text2);
            g.drawText (t, k.getBounds().withY (k.getBottom()).withHeight (16).expanded (14, 0), Justification::centredTop, true);
        };
        label (volKnob, "Volume");
        label (panKnob, "Pan");
        for (int i = 0; i < knobs.size(); ++i) label (*knobs[i], names[i]);
        if ((track || master) && plugins.isEmpty())
        {
            g.setColour (c.text3);
            g.drawText (master ? "No plugins on the master yet" : "No plugins on this track yet", knobArea, Justification::centred);
        }
        g.setColour (c.line);
        g.fillRect (panKnob.getRight() + 18, header.getBottom() + 10, 1, getHeight() - header.getBottom() - 20);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 8);
        header = r.removeFromTop (24);
        auto h = header;
        openB.setBounds (h.removeFromRight (112));
        h.removeFromRight (6);
        pluginBox.setBounds (h.removeFromRight (220));
        r.removeFromTop (6);
        auto row = r.removeFromTop (jmin (70, r.getHeight() - 18));
        volKnob.setBounds (row.removeFromLeft (70).withSizeKeepingCentre (54, 54));
        panKnob.setBounds (row.removeFromLeft (70).withSizeKeepingCentre (54, 54));
        row.removeFromLeft (36);
        knobArea = row.withHeight (row.getHeight() + 18);
        for (auto* k : knobs)
            k->setBounds (row.removeFromLeft (78).withSizeKeepingCentre (54, 54));
    }

private:
    Project& project;
    te::Track::Ptr track;
    bool master = false;
    String shownKey;
    Array<te::Plugin::Ptr> plugins;
    te::Plugin::Ptr current;
    ComboBox pluginBox;
    UI::FlatButton openB { String (juce::CharPointer_UTF8 ("Open plug-in\xe2\x80\xa6")) };
    ParamKnob volKnob, panKnob;
    OwnedArray<ParamKnob> knobs;
    StringArray names;
    Rectangle<int> header, knobArea;

    void showPlugin (int index)
    {
        knobs.clear(); names.clear();
        current = isPositiveAndBelow (index, plugins.size()) ? plugins[index] : nullptr;
        openB.setEnabled (current != nullptr);
        if (current != nullptr)
        {
            int n = 0;
            for (auto param : current->getAutomatableParameters())
            {
                if (n >= 12) break;
                auto* k = knobs.add (new ParamKnob());
                k->bind (param);
                addAndMakeVisible (k);
                names.add (param->getParameterShortName (12).isNotEmpty() ? param->getParameterShortName (12) : param->getParameterName());
                ++n;
            }
        }
        resized();
        repaint();
    }

    void changeListenerCallback (ChangeBroadcaster*) override { if (isShowing()) refresh(); }
};

//==============================================================================
// Toolbar: a second row of one-click edit commands under the control bar.
class ToolbarRow : public Component
{
public:
    // the default buttons; your own set (Customize Toolbar...) is kept in the settings
    ToolbarRow (ApplicationCommandManager& cm, Array<CommandID> defaults) : commands (cm), defaultIds (std::move (defaults))
    {
        addChildComponent (moreB);
        moreB.setTooltip ("More: the buttons that have no room here");
        moreB.onClick = [this] { showRest(); };
        moreB.addMouseListener (this, false);
        setItems (load());
    }

    Array<CommandID> load() const
    {
        if (! Settings::get().containsKey ("toolbarItems")) return defaultIds;       // (2026-12-26, mixer-43: an empty list is a choice too)
        auto saved = Settings::get().getValue ("toolbarItems");
        Array<CommandID> out;
        for (auto& t : StringArray::fromTokens (saved, ",", {})) out.add (t.getIntValue());
        return out;
    }
    void save (const Array<CommandID>& ids)
    {
        StringArray t; for (auto id : ids) t.add (String (id));
        Settings::get().setValue ("toolbarItems", t.joinIntoString (","));
    }

    void setItems (const Array<CommandID>& ids)
    {
        items = ids;
        buttons.clear();
        for (auto id : ids)
        {
            if (id == 0 || commands.getCommandForID (id) == nullptr) { buttons.add (nullptr); continue; }   // separator
            auto* b = buttons.add (new UI::FlatButton (labelOf (id)));
            auto key = commands.getKeyMappings()->getKeyPressesAssignedToCommand (id);
            b->setTooltip (nameOf (id) + ": right-click to remove it or customize the toolbar"
                           + (key.isEmpty() ? String() : " (" + UI::keyText (key.getFirst()) + ")"));
            b->onClick = [this, id] { commands.invokeDirectly (id, true); };
            b->addMouseListener (this, false);
            addAndMakeVisible (b);
        }
        resized(); repaint();
    }

    // a button may name what it opens (the external editor chosen in the settings): the main window calls this now and then
    std::function<String (CommandID)> dynamicLabel, dynamicName;
    std::function<Colour (CommandID)> dynamicColour;       // (2026-12-26, design-16) an "on" that is not grey: violet = a transport mode, blue = snap
    String labelOf (CommandID id) const { auto t = dynamicLabel ? dynamicLabel (id) : String(); return t.isNotEmpty() ? t : commands.getNameOfCommand (id); }
    String nameOf (CommandID id) const  { auto t = dynamicName ? dynamicName (id) : String(); return t.isNotEmpty() ? t : commands.getNameOfCommand (id); }
    // an on / off action shows its state on its button (lit = on)
    void refreshTicks()
    {
        for (int i = 0; i < buttons.size(); ++i)
            if (auto* b = buttons[i])
            {
                ApplicationCommandInfo info (items[i]);
                bool on = false;
                if (dynamicColour) b->onColour = dynamicColour (items[i]);
                if (auto* t = commands.getTargetForCommand (items[i], info)) { (void) t; on = (info.flags & ApplicationCommandInfo::isTicked) != 0; }
                if (b->getToggleState() != on) b->setToggleState (on, dontSendNotification);
            }
    }
    void refreshLabels()
    {
        for (int i = 0; i < buttons.size(); ++i)
            if (buttons[i] != nullptr && buttons[i]->getButtonText() != labelOf (items[i])) { setItems (items); return; }
    }

    void paint (Graphics& g) override
    {
        g.fillAll (ThemeManager::get().isLogicTheme() ? Colour (0xff8f8f8f) : P().bg1);
        g.setColour (P().line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 5);
        auto widthOf = [] (const Button& b) { return GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f), Font::bold), b.getButtonText()) + 22; };
        // (2026-12-26, app-8-10) what does not fit is in a menu behind the last button (it was gone without a sign)
        int total = -4;
        for (auto* b : buttons) total += b == nullptr ? 14 : widthOf (*b) + 4;
        firstHidden = buttons.size();
        const bool more = total > r.getWidth();
        const int right = r.getRight() - (more ? 38 : 0);
        for (int i = 0; i < buttons.size(); ++i)
        {
            auto* b = buttons[i];
            if (b == nullptr) { r.removeFromLeft (14); continue; }
            const int w = widthOf (*b);
            if (firstHidden == buttons.size() && r.getX() + w > right) firstHidden = i;
            b->setVisible (i < firstHidden);
            if (i >= firstHidden) continue;
            b->setBounds (r.removeFromLeft (w));
            r.removeFromLeft (4);
        }
        moreB.setVisible (more);
        moreB.setBounds (r.getX(), r.getY(), 34, r.getHeight());
    }

    // the buttons that have no room, as a menu with their keys and ticks
    void showRest()
    {
        PopupMenu m;
        for (int i = firstHidden; i < items.size(); ++i)
            if (i < buttons.size() && buttons[i] != nullptr) m.addCommandItem (&commands, items[i], nameOf (items[i])); else m.addSeparator();
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&moreB));
    }
    int numHidden() const { int n = 0; for (int i = firstHidden; i < buttons.size(); ++i) if (buttons[i] != nullptr) ++n; return n; }      // (tests)

    void mouseDown (const MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return;
        int index = -1;
        for (int i = 0; i < buttons.size(); ++i) if (buttons[i] != nullptr && e.eventComponent == buttons[i]) index = i;
        PopupMenu m;
        if (index >= 0)
            m.addItem ("Remove \"" + labelOf (items[index]) + "\" from the toolbar", [this, index] { auto ids = items; ids.remove (index); save (ids); setItems (ids); });
        m.addItem (String (juce::CharPointer_UTF8 ("Customize Toolbar\xe2\x80\xa6")), [this] { customize(); });
        m.addItem ("Reset to the Default Buttons", [this] { Settings::get().removeValue ("toolbarItems"); setItems (defaultIds); });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    void customize();

private:
    ApplicationCommandManager& commands;
    Array<CommandID> defaultIds, items;
    OwnedArray<UI::FlatButton> buttons;
    UI::FlatButton moreB { ">>" };
    int firstHidden = 0;
};

// Customize Toolbar: your buttons on the left (order, separators), every action on the right (search, add)
class ToolbarCustomizer : public Component, private ListBoxModel
{
public:
    ToolbarCustomizer (ApplicationCommandManager& cm, ToolbarRow& t) : commands (cm), bar (t)
    {
        ids = bar.load();
        addAndMakeVisible (current); current.setModel (this); current.setRowHeight (22);
        addAndMakeVisible (search); search.setTextToShowWhenEmpty ("Search actions to add", P().text3); UI::styleField (search);
        search.onTextChange = [this] { filter(); };
        search.onReturnKey = [this] { addSelected(); };
        allModel.owner = this; addAndMakeVisible (all); all.setModel (&allModel); all.setRowHeight (22);
        for (auto* b : { &upB, &downB, &removeB, &sepB, &addB }) addAndMakeVisible (b);
        upB.onClick = [this] { move (-1); };
        downB.onClick = [this] { move (1); };
        removeB.onClick = [this] { auto r = current.getSelectedRow(); if (isPositiveAndBelow (r, ids.size())) { ids.remove (r); apply(); } };
        sepB.onClick = [this] { auto r = current.getSelectedRow(); ids.insert (r < 0 ? ids.size() : r + 1, 0); apply(); };
        addB.onClick = [this] { addSelected(); };
        filter();
        setSize (720, 440);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText ("YOUR TOOLBAR", 12, 8, 200, 16, Justification::centredLeft);
        g.drawText ("ADD AN ACTION", getWidth() / 2 + 6, 8, 200, 16, Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12).withTrimmedTop (18);
        auto left = r.removeFromLeft (r.getWidth() / 2 - 6); r.removeFromLeft (12);
        auto lb = left.removeFromBottom (28); left.removeFromBottom (6);
        current.setBounds (left);
        const int w = lb.getWidth() / 4;        // (2026-12-26, design-14: a quarter of the whole row, not of what is left)
        for (auto* b : { &upB, &downB, &removeB, &sepB }) b->setBounds (lb.removeFromLeft (w).reduced (2, 0));
        search.setBounds (r.removeFromTop (28)); r.removeFromTop (6);
        addB.setBounds (r.removeFromBottom (28)); r.removeFromBottom (6);
        all.setBounds (r);
    }

    int getNumRows() override { return ids.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
    {
        if (selected) g.fillAll (P().accent.withAlpha (0.35f));
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f)));
        auto id = ids[row];
        g.drawText (id == 0 ? String (juce::CharPointer_UTF8 ("\xe2\x80\x94 separator \xe2\x80\x94")) : commands.getNameOfCommand (id), 8, 0, w - 16, h, Justification::centredLeft, true);
    }

private:
    ApplicationCommandManager& commands;
    ToolbarRow& bar;
    Array<CommandID> ids, shown;
    ListBox current, all;
    TextEditor search;
    UI::FlatButton upB { "Up" }, downB { "Down" }, removeB { "Remove" }, sepB { "Separator" }, addB { "Add to toolbar" };

    struct AllModel : public ListBoxModel
    {
        ToolbarCustomizer* owner = nullptr;
        int getNumRows() override { return owner != nullptr ? owner->shown.size() : 0; }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (selected) g.fillAll (P().accent.withAlpha (0.35f));
            auto id = owner->shown[row];
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText (owner->commands.getNameOfCommand (id), 8, 0, w - 90, h, Justification::centredLeft, true);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
            if (auto* ci = owner->commands.getCommandForID (id)) g.drawText (UI::categoryText (ci->categoryName), w - 90, 0, 84, h, Justification::centredRight, true);
        }
        void listBoxItemDoubleClicked (int, const MouseEvent&) override { owner->addSelected(); }
    } allModel;

    void filter()
    {
        shown.clear();
        auto words = StringArray::fromTokens (search.getText().toLowerCase(), " ", {});
        Array<CommandID> every;
        for (int i = 0; i < commands.getNumCommands(); ++i) if (auto* ci = commands.getCommandForIndex (i)) every.add (ci->commandID);
        for (auto id : every)
        {
            auto name = commands.getNameOfCommand (id).toLowerCase();
            if (name.isEmpty()) continue;
            bool ok = true;
            for (auto& w : words) if (! name.contains (w)) ok = false;
            if (ok) shown.add (id);
        }
        std::sort (shown.begin(), shown.end(), [this] (CommandID a, CommandID b) { return commands.getNameOfCommand (a).compareNatural (commands.getNameOfCommand (b)) < 0; });
        all.updateContent(); all.repaint();
        if (! shown.isEmpty()) all.selectRow (0);
    }

    void addSelected()
    {
        auto r = all.getSelectedRow();
        if (! isPositiveAndBelow (r, shown.size())) return;
        ids.add (shown[r]);
        apply();
        current.selectRow (ids.size() - 1);
    }

    void move (int d)
    {
        auto r = current.getSelectedRow();
        if (! isPositiveAndBelow (r, ids.size()) || ! isPositiveAndBelow (r + d, ids.size())) return;
        ids.swap (r, r + d);
        apply();
        current.selectRow (r + d);
    }

    void apply()
    {
        bar.save (ids);
        bar.setItems (ids);
        current.updateContent(); current.repaint();
    }
};

inline void ToolbarRow::customize()
{
    DialogWindow::LaunchOptions o;
    o.dialogTitle = "Customize Toolbar";
    o.dialogBackgroundColour = P().bg2;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.content.setOwned (new ToolbarCustomizer (commands, *this));
    o.launchAsync();
}
