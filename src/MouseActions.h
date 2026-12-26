#pragma once
#include "Common.h"
//==============================================================================
// (307) Mouse actions: in each place (a clip, a clip edge, a note ...) the user chooses what a click / drag does with
// each modifier. Nothing set = the standard behaviour, exactly as before. A choice either points at an action that
// another modifier already does (the event is passed on with that modifier set, so the existing code does the work)
// or at one of a few new actions (copy and move, time only, up / down only, nothing).
// Kept in Settings "mouseActions", lines "place \t combo \t action key".
namespace MouseActions
{
    enum Combo { none = 0, shift, cmd, alt, altCmd, shiftAlt, ctrl, shiftCmd, numCombos };

    inline StringArray comboNames()
    {
        return { String (CharPointer_UTF8 ("\xe2\x80\x94  (none)")),
                 String (CharPointer_UTF8 ("\xe2\x87\xa7  Shift")),
                 String (CharPointer_UTF8 ("\xe2\x8c\x98  Cmd")),
                 String (CharPointer_UTF8 ("\xe2\x8c\xa5  Option")),
                 String (CharPointer_UTF8 ("\xe2\x8c\xa5\xe2\x8c\x98  Option + Cmd")),
                 String (CharPointer_UTF8 ("\xe2\x87\xa7\xe2\x8c\xa5  Shift + Option")),
                 String (CharPointer_UTF8 ("\xe2\x8c\x83  Control")),
                 String (CharPointer_UTF8 ("\xe2\x87\xa7\xe2\x8c\x98  Shift + Cmd")) };
    }

    inline int comboFlags (int c)
    {
        switch (c)
        {
            case shift:    return ModifierKeys::shiftModifier;
            case cmd:      return ModifierKeys::commandModifier;
            case alt:      return ModifierKeys::altModifier;
            case altCmd:   return ModifierKeys::altModifier | ModifierKeys::commandModifier;
            case shiftAlt: return ModifierKeys::shiftModifier | ModifierKeys::altModifier;
            case ctrl:     return ModifierKeys::ctrlModifier;
            case shiftCmd: return ModifierKeys::shiftModifier | ModifierKeys::commandModifier;
            default:       return 0;
        }
    }

    // which row a set of keys is (-1: a combination the table has no row for)
    inline int comboOf (ModifierKeys m)
    {
        const int keys = m.getRawFlags() & (ModifierKeys::shiftModifier | ModifierKeys::ctrlModifier
                                             | ModifierKeys::altModifier | ModifierKeys::commandModifier);
        for (int c = 0; c < numCombos; ++c)
            if (comboFlags (c) == keys) return c;
        return -1;
    }

    enum Special { plain = 0, nothing, copyMove, timeOnly, verticalOnly, pitchOnly, playFromHere, resetValue, fineDrag };

    struct Action { const char* key; const char* name; int combo; int special; };   // combo: the modifier that does it as standard (-1: a new action)
    struct Place  { const char* key; const char* group; const char* name; std::vector<Action> actions; };

    inline const std::vector<Place>& places()
    {
        static const std::vector<Place> p
        {
            { "clip", "Arrange", "Clip - click / drag",
              { { "move",      "Select and move (on the grid)",                    none,  plain },
                { "range",     "Select from the last clip, move off the grid",     shift, plain },
                { "toggle",    "Add / take out of the selection, move off the grid", cmd, plain },
                { "slip",      "Cut (click) / slip the audio inside (drag)",       alt,   plain },
                { "marker",    "Add a stretch marker",                             altCmd, plain },
                { "menu",      "Open the clip menu",                               ctrl,  plain },
                { "copy",      "Copy and move (the original stays)",               -1,    copyMove },
                { "timeOnly",  "Move in time only (same track)",                   -1,    timeOnly },
                { "trackOnly", "Move up / down only (same time)",                  -1,    verticalOnly },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "clipEdge", "Arrange", "Clip edge - drag",
              { { "trim",      "Trim (on the grid)",                               none,  plain },
                { "trimFree",  "Trim off the grid",                                shift, plain },
                { "stretch",   "Stretch the audio to fit (speed)",                 alt,   plain },
                { "menu",      "Open the clip menu",                               ctrl,  plain },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "lane", "Arrange", "Empty area - click / drag",
              { { "deselect",  "Clear the selection; drag: rubber band",           none,  plain },
                { "keep",      "Keep the selection; drag: add to it",              shift, plain },
                { "drawMidi",  "Drag: draw a MIDI region",                         cmd,   plain },
                { "timeRange", "Drag: a time range across the tracks",             alt,   plain },
                { "menu",      "Open the lane menu",                               ctrl,  plain },
                { "play",      "Play from here",                                   -1,    playFromHere },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "header", "Arrange", "Track header - click / drag",
              { { "select",    "Select only this track (drag: move it)",           none,  plain },
                { "range",     "Select from the last track",                       shift, plain },
                { "toggle",    "Add / take out of the selection",                  cmd,   plain },
                { "menu",      "Open the track menu",                              ctrl,  plain },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "ruler", "Arrange", "Ruler - click / drag",
              { { "locate",    "Move the playhead (on the grid with Snap on)",       none,  plain },
                { "free",      "Move the playhead off the grid",                   cmd,   plain },
                { "menu",      "Open the ruler menu",                              ctrl,  plain },
                { "play",      "Play from here",                                   -1,    playFromHere },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "automation", "Arrange", "Automation line - click / drag",
              { { "point",     "Add / move a point (on the grid)",                 none,  plain },
                { "valueOnly", "Move the value only",                              shift, plain },
                { "free",      "Off the grid",                                     cmd,   plain },
                { "remove",    "Remove the point; a drag beside it: a time range", alt,   plain },
                { "menu",      "Open the line menu (shapes)",                     ctrl,  plain },
                { "timeOnly",  "Move in time only (value stays)",                  -1,    timeOnly },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "fader", "Mixer", "Fader - click / drag",
              { { "move",      "Move the fader",                                   none,  plain },
                { "reset",     "Back to 0 dB",                                     alt,   plain },
                { "fine",      "Fine: a slow drag",                                shift, fineDrag },
                { "zero",      "Back to 0 dB (any key)",                           -1,    resetValue },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "pan", "Mixer", "Pan knob - click / drag",
              { { "move",      "Turn the knob",                                    none,  plain },
                { "reset",     "Back to the centre",                               alt,   plain },
                { "fine",      "Fine: a slow drag",                                shift, fineDrag },
                { "zero",      "Back to the centre (any key)",                     -1,    resetValue },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "note", "Piano Roll", "Note - click / drag",
              { { "move",      "Select and move",                                  none,  plain },
                { "range",     "Select from the last note",                        shift, plain },
                { "toggle",    "Add / take out of the selection",                  cmd,   plain },
                { "copy",      "Copy and move (the original stays)",               alt,   plain },
                { "erase",     "Delete the note",                                  ctrl,  plain },
                { "timeOnly",  "Move in time only (same pitch)",                   -1,    timeOnly },
                { "pitchOnly", "Move in pitch only (same time)",                   -1,    pitchOnly },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "grid", "Piano Roll", "Empty grid - click / drag",
              { { "add",       "The chosen tool (arrow: select, pencil: draw)",                                       none,  plain },
                { "lasso",     "The other tool while the key is held",                                     cmd,   plain },
                { "lassoAdd",  "Select, added to what is chosen",                      shiftCmd, plain },
                { "erase",     "Erase notes (drag over them)",                     ctrl,  plain },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
            { "marker", "Audio Editor", "Stretch marker - click / drag",
              { { "move",      "Move the marker (on the grid)",                    none,  plain },
                { "moveFree",  "Move the marker off the grid",                     shift, plain },
                { "remove",    "Remove the marker",                                alt,   plain },
                { "nothing",   "Nothing",                                          -1,    nothing } } },
        };
        return p;
    }

    inline const Place* place (const String& key)
    {
        for (auto& p : places()) if (key == p.key) return &p;
        return nullptr;
    }

    // the user's choices: place -> combo -> action key
    inline std::map<String, std::map<int, String>>& chosen() { static std::map<String, std::map<int, String>> m; return m; }

    inline void save()
    {
        StringArray lines;
        for (auto& [pl, row] : chosen())
            for (auto& [c, a] : row) lines.add (pl + "\t" + String (c) + "\t" + a);
        Settings::get().setValue ("mouseActions", lines.joinIntoString ("\n"));
    }
    inline void load()
    {
        chosen().clear();
        for (auto& l : StringArray::fromLines (Settings::get().getValue ("mouseActions")))
        {
            auto t = StringArray::fromTokens (l, "\t", {});
            if (t.size() >= 3 && place (t[0]) != nullptr && isPositiveAndBelow (t[1].getIntValue(), (int) numCombos))
                chosen()[t[0]][t[1].getIntValue()] = t[2];
        }
    }
    inline void loadOnce() { static bool done = false; if (! done) { done = true; load(); } }

    // the standard action of a row (nullptr: the row has no named action; the code does what it always did)
    inline const Action* standardFor (const Place& p, int combo)
    {
        for (auto& a : p.actions) if (a.combo == combo) return &a;
        return nullptr;
    }
    inline const Action* actionFor (const Place& p, int combo)
    {
        loadOnce();
        if (auto pl = chosen().find (p.key); pl != chosen().end())
            if (auto r = pl->second.find (combo); r != pl->second.end())
                for (auto& a : p.actions) if (r->second == a.key) return &a;
        return standardFor (p, combo);
    }
    inline void set (const String& pl, int combo, const String& actionKey)
    {
        auto* p = place (pl);
        if (p == nullptr) return;
        auto* st = standardFor (*p, combo);
        if ((st != nullptr && actionKey == st->key) || (st == nullptr && actionKey.isEmpty())) chosen()[pl].erase (combo);
        else chosen()[pl][combo] = actionKey;
        if (chosen()[pl].empty()) chosen().erase (pl);
        save();
    }
    inline void resetPlace (const String& pl) { chosen().erase (pl); save(); }
    inline void resetAll() { chosen().clear(); save(); }
    inline int changedCount (const String& pl) { auto i = chosen().find (pl); return i == chosen().end() ? 0 : (int) i->second.size(); }

    struct Result { ModifierKeys mods; int special = plain; };

    // what the code should see for these keys in this place. A right-click stays a right-click, a combination
    // without a row and a row left standard pass through unchanged.
    inline Result resolve (const String& pl, ModifierKeys physical)
    {
        if (physical.isRightButtonDown() || physical.isMiddleButtonDown()) return { physical };
        auto* p = place (pl);
        const int c = comboOf (physical);
        if (p == nullptr || c < 0) return { physical };
        loadOnce();
        if (auto i = chosen().find (pl); i == chosen().end() || i->second.count (c) == 0) return { physical };
        auto* a = actionFor (*p, c);
        if (a == nullptr) return { physical };
        const int buttons = physical.getRawFlags() & ModifierKeys::allMouseButtonModifiers;
        if (a->special != plain) return { ModifierKeys (buttons), a->special };
        return { ModifierKeys (buttons | comboFlags (a->combo)) };
    }

    // the same event with other modifier keys (the existing handlers then do the chosen action)
    inline MouseEvent withMods (const MouseEvent& e, ModifierKeys m)
    {
        return MouseEvent (e.source, e.position, m, e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY,
                           e.eventComponent, e.originalComponent, e.eventTime, e.mouseDownPosition, e.mouseDownTime,
                           e.getNumberOfClicks(), e.mouseWasDraggedSinceMouseDown());
    }

    // a slider (mixer fader, pan knob) that reads its clicks through the table; mousePlace empty = as standard
    template <typename Base>
    struct TableSlider : public Base
    {
        using Base::Base;
        String mousePlace;

        void mouseDown (const MouseEvent& e0) override
        {
            auto r = resolve (mousePlace, e0.mods);
            special = r.special;
            if (special == nothing) return;
            if (special == resetValue) { this->setValue (this->getDoubleClickReturnValue(), sendNotificationSync); return; }
            if (special == fineDrag)
            {
                this->setVelocityBasedMode (true);
                this->setVelocityModeParameters (0.15, 1, 0.0, false);
                fine = true;
            }
            else this->setVelocityModeParameters (1.0, 1, 0.0, false);       // (Cmd was fine by JUCE's own way, which jumps when the key is let go: mouseDrag does it now)
            // (2026-12-26, control-14) a fader is moved from where it stands: it jumped to the mouse, so taking the cap at its edge, or a click beside
            // it, changed the level (of every selected track). Double-click = 0 dB, Option + click, the number to type in: as before
            if (this->isHorizontal() || this->isVertical())
            {
                this->setSliderSnapsToMousePosition (false);
                this->setMouseDragSensitivity (jmax (40, roundToInt (std::abs (this->getPositionOfValue (this->getMaximum()) - this->getPositionOfValue (this->getMinimum())))));
            }
            Base::mouseDown (withMods (e0, r.mods));
        }
        void mouseDrag (const MouseEvent& e0) override
        {
            if (special == nothing || special == resetValue) return;
            const auto r = resolve (mousePlace, e0.mods);
            if (fine) { Base::mouseDrag (withMods (e0, r.mods)); return; }
            // Shift held = a fifth of the way, at any moment of the drag (as the knobs of our plug-ins)
            const auto f = withMods (e0, e0.mods.isShiftDown() || e0.mods.isCommandDown() ? e0.mods.withFlags (ModifierKeys::shiftModifier) : e0.mods);
            const Point<float> at (e0.mouseDownPosition.x + FineDrag::right (f), e0.mouseDownPosition.y - FineDrag::up (f));
            const auto m = withMods (e0, r.mods.withoutFlags (ModifierKeys::shiftModifier));
            Base::mouseDrag (MouseEvent (m.source, at, m.mods, m.pressure, m.orientation, m.rotation, m.tiltX, m.tiltY, m.eventComponent, m.originalComponent,
                                         m.eventTime, m.mouseDownPosition, m.mouseDownTime, m.getNumberOfClicks(), m.mouseWasDraggedSinceMouseDown()));
        }
        void mouseUp (const MouseEvent& e0) override
        {
            const int sp = special; special = plain;
            if (fine)
            {
                fine = false;
                this->setVelocityBasedMode (false);
                this->setVelocityModeParameters (1.0, 1, 0.0, false);
            }
            if (sp == nothing || sp == resetValue) return;
            Base::mouseUp (withMods (e0, resolve (mousePlace, e0.mods).mods));
        }

    private:
        int special = plain;
        bool fine = false;
    };

    inline String exportText() { return Settings::get().getValue ("mouseActions"); }
    // (2026-12-26, commands-32) false: no line of it is a mouse action - the present table stays
    inline bool importText (const String& s)
    {
        int good = 0;
        for (auto& l : StringArray::fromLines (s))
        {
            auto t = StringArray::fromTokens (l, "\t", {});
            if (t.size() < 3 || ! isPositiveAndBelow (t[1].getIntValue(), (int) numCombos)) continue;
            if (auto* p = place (t[0])) for (auto& a : p->actions) if (t[2] == a.key) { ++good; break; }
        }
        if (good == 0) return false;
        Settings::get().setValue ("mouseActions", s); load();
        return true;
    }

    //==========================================================================
    // the window: places on the left, one row per modifier on the right (design/307_mouse_actions.png)
    class View : public Component, private ListBoxModel
    {
    public:
        View()
        {
            loadOnce();
            for (auto& p : places()) rows.push_back (&p);
            addAndMakeVisible (title);   title.setText ("Mouse Actions", dontSendNotification);
            title.setFont (FontOptions (24.0f, Font::bold));
            addAndMakeVisible (sub);
            sub.setText ("What a click or a drag does in each place, with each modifier. Not changed = as standard.", dontSendNotification);
            addAndMakeVisible (list); list.setModel (this); list.setRowHeight (28);
            list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
            addAndMakeVisible (heading); heading.setFont (FontOptions (18.0f, Font::bold));
            for (int c = 0; c < numCombos; ++c)
            {
                auto* l = mods.add (new Label ({}, comboNames()[c])); addAndMakeVisible (l);
                auto* b = boxes.add (new ComboBox()); addAndMakeVisible (b);
                b->onChange = [this, c] { chosenInBox (c); };
                auto* s = standards.add (new Label()); addAndMakeVisible (s);
                s->setColour (Label::textColourId, P().text3);
            }
            for (auto* b : { &resetPlaceBtn, &resetAllBtn, &exportBtn, &importBtn }) addAndMakeVisible (b);
            resetPlaceBtn.setButtonText ("Reset this place"); resetAllBtn.setButtonText ("Reset all");
            exportBtn.setButtonText (String (CharPointer_UTF8 ("Export\xe2\x80\xa6"))); importBtn.setButtonText (String (CharPointer_UTF8 ("Import\xe2\x80\xa6")));
            resetPlaceBtn.onClick = [this] { resetPlace (rows[(size_t) current]->key); show (current); };
            resetAllBtn.onClick = [this] { resetAll(); show (current); };
            exportBtn.onClick = [this] { exportFile(); };
            importBtn.onClick = [this] { importFile(); };
            setSize (1100, 560);
            list.selectRow (0);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (24);
            title.setBounds (r.removeFromTop (32));
            sub.setBounds (r.removeFromTop (24));
            r.removeFromTop (12);
            auto foot = r.removeFromBottom (36);
            int x = foot.getX();
            for (auto* b : { &resetPlaceBtn, &resetAllBtn, &exportBtn, &importBtn })
            { const int w = b == &resetPlaceBtn ? 150 : 100; b->setBounds (x, foot.getY(), w, 34); x += w + 10; }
            r.removeFromBottom (12);
            list.setBounds (r.removeFromLeft (310));       // (2026-12-26, app-8-11)
            r.removeFromLeft (24);
            heading.setBounds (r.removeFromTop (30));
            r.removeFromTop (8);
            for (int c = 0; c < numCombos; ++c)
            {
                auto row = r.removeFromTop (40);
                mods[c]->setBounds (row.removeFromLeft (180));
                boxes[c]->setBounds (row.removeFromLeft (380).reduced (0, 4));
                row.removeFromLeft (16);
                standards[c]->setBounds (row);
            }
        }

        void paint (Graphics& g) override { g.fillAll (P().bg2); }

        // for the self-test
        void show (int index)
        {
            current = jlimit (0, (int) rows.size() - 1, index);
            auto& p = *rows[(size_t) current];
            heading.setText (String (p.group) + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + p.name, dontSendNotification);
            for (int c = 0; c < numCombos; ++c)
            {
                auto* b = boxes[c];
                b->clear (dontSendNotification);
                auto* st = standardFor (p, c);
                if (st == nullptr) b->addItem ("Nothing Special", 1);
                int id = 2;
                for (auto& a : p.actions) b->addItem (a.name, id++);
                auto* a = actionFor (p, c);
                int sel = 1;
                if (a != nullptr) for (size_t i = 0; i < p.actions.size(); ++i) if (&p.actions[i] == a) sel = (int) i + 2;
                b->setSelectedId (sel, dontSendNotification);
                const bool changed = chosen().count (p.key) != 0 && chosen()[p.key].count (c) != 0;
                standards[c]->setText ((changed ? String (CharPointer_UTF8 ("\xe2\x97\x8f  ")) : String())
                                       + "Standard: " + (st != nullptr ? String (st->name) : String ("nothing special")), dontSendNotification);
                standards[c]->setColour (Label::textColourId, changed ? P().accent : P().text3);
            }
            list.repaintRow (current);
            list.updateContent();
        }

    private:
        std::vector<const Place*> rows;
        int current = 0;
        Label title, sub, heading;
        ListBox list;
        OwnedArray<Label> mods, standards;
        OwnedArray<ComboBox> boxes;
        TextButton resetPlaceBtn, resetAllBtn, exportBtn, importBtn;
        std::unique_ptr<FileChooser> chooser;

        int getNumRows() override { return (int) rows.size(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (! isPositiveAndBelow (row, (int) rows.size())) return;
            auto& p = *rows[(size_t) row];
            if (selected) { g.setColour (P().accent.withAlpha (0.22f)); g.fillRoundedRectangle (0, 0, (float) w, (float) h, 5.0f);
                            g.setColour (P().accent); g.fillRect (0, 0, 3, h); }
            g.setColour (P().text3); g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (String (p.group), 12, 0, 90, h, Justification::centredLeft);
            g.setColour (selected ? P().text : P().text2); g.setFont (FontOptions (14.0f));
            g.drawText (p.name, 100, 0, w - 140, h, Justification::centredLeft);
            if (auto n = changedCount (p.key))
            {
                g.setColour (P().accent); g.fillRoundedRectangle ((float) w - 34, 6.0f, 24.0f, (float) h - 12, 8.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (11.0f, Font::bold));
                g.drawText (String (n), w - 34, 6, 24, h - 12, Justification::centred);
            }
        }
        void selectedRowsChanged (int row) override { if (row >= 0) show (row); }

        void chosenInBox (int c)
        {
            auto& p = *rows[(size_t) current];
            const int id = boxes[c]->getSelectedId();
            set (p.key, c, id >= 2 ? String (p.actions[(size_t) id - 2].key) : String());
            show (current);
        }

        void exportFile()
        {
            chooser = std::make_unique<FileChooser> ("Export mouse actions", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Mouse Actions.txt"), "*.txt");
            chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const FileChooser& fc) { auto f = fc.getResult(); if (f != File()) f.replaceWithText (exportText()); });
        }
        void importFile()
        {
            chooser = std::make_unique<FileChooser> ("Import mouse actions", File::getSpecialLocation (File::userDocumentsDirectory), "*.txt");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                  [this] (const FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) { sub.setText (importText (f.loadFileAsString()) ? "Mouse actions imported: " + f.getFileName() : "Not a mouse actions file: " + f.getFileName() + " - nothing was changed", dontSendNotification); show (current); } });
        }
    };
}
