#pragma once
#include "Project.h"

//==============================================================================
// (302) Track > Track Manager: every track in one table (design/302_track_manager.png).
// Per track: shown in the arrange / in the mixer, on / off, mute, solo, record, freeze, input, output, plug-ins,
// latency. A click on a cell changes it; when the row is one of several selected rows, all of them change to the same
// value. A click on a column head sets that column for the selected rows (or every row listed when none is selected).
// Click / Cmd-click / Shift-click on a name selects as in the Finder; double-click renames. Filter by name, and
// All / Audio / Instrument / Bus. Hidden tracks keep playing - hiding only takes them off the screen.
class TrackManager : public Component, private Timer
{
public:
    explicit TrackManager (Project& p) : project (p)
    {
        filter.setTextToShowWhenEmpty (String (CharPointer_UTF8 ("Filter by name\xe2\x80\xa6")), P().text3);
        UI::styleField (filter);
        filter.onTextChange = [this] { refresh(); };
        addAndMakeVisible (filter);
        for (int i = 0; i < 4; ++i)
        {
            auto* b = tabs.add (new TextButton (StringArray { "All", "Audio", "Instrument", "Bus" }[i]));
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { kind = i; refresh(); };
            addAndMakeVisible (b);
        }
        rows.owner = this;
        vp.setViewedComponent (&rows, false);
        vp.setScrollBarsShown (true, false);
        addAndMakeVisible (vp);
        rename.onReturnKey = [this] { finishRename (true); };
        rename.onEscapeKey = [this] { finishRename (false); };
        rename.onFocusLost = [this] { finishRename (true); };
        rows.addChildComponent (rename);
        setSize (980, 560);
        refresh();
        startTimerHz (4);
    }

    //==============================================================================
    enum Col { cName, cArrange, cMixer, cOn, cMute, cSolo, cRec, cFreeze, cInput, cOutput, cPlugins, cLatency, numCols };
    static constexpr int colX[numCols + 1] = { 16, 236, 300, 358, 396, 428, 460, 494, 552, 676, 790, 860, 964 };
    static constexpr int rowH = 31;

    // (2026-11-14, review C6) Track::Ptr, not raw pointers: a track deleted while the window was open (Shift+Delete) was
    // drawn / clicked from freed memory until the next refresh. Before acting, rows whose track left the project refresh.
    Array<te::Track::Ptr> listed;             // after filter / kind (tests read it)
    bool listedStale()
    {
        for (auto& t : listed) if (t == nullptr || te::findTrackForID (project.getEdit(), t->itemID) != t.get()) return true;
        return false;
    }
    std::set<te::EditItemID> selected;

    void refresh()
    {
        auto& edit = project.getEdit();
        listed.clear();
        const auto f = filter.getText().trim();
        for (auto* t : te::getAllTracks (edit))
        {
            auto* at = dynamic_cast<te::AudioTrack*> (t);
            auto* ft = dynamic_cast<te::FolderTrack*> (t);
            if (at == nullptr && ft == nullptr) continue;
            if (f.isNotEmpty() && ! t->getName().containsIgnoreCase (f)) continue;
            const bool bus = ft != nullptr || TrackHelpers::roleOf (*t) == "bus" || (at != nullptr && at->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() != nullptr);
            const bool inst = ! bus && TrackHelpers::isInstrumentTrack (*t);
            if (kind == 1 && (bus || inst)) continue;
            if (kind == 2 && ! inst) continue;
            if (kind == 3 && ! bus) continue;
            listed.add (t);
        }
        for (auto it = selected.begin(); it != selected.end();)
        {
            bool still = false; for (auto& t : listed) if (t->itemID == *it) still = true;
            it = still ? std::next (it) : selected.erase (it);
        }
        for (int i = 0; i < tabs.size(); ++i)
        {
            tabs[i]->setColour (TextButton::buttonColourId, i == kind ? P().neutralOn : P().bg2);      // (2026-12-26, design-16 / 17)
            tabs[i]->setColour (TextButton::textColourOffId, i == kind ? P().onNeutral() : P().text);
        }
        rows.setSize (jmax (100, vp.getWidth() - (vp.isVerticalScrollBarShown() ? vp.getScrollBarThickness() : 0)), jmax (10, listed.size() * rowH + 8));
        rows.repaint();
        repaint();
    }

    // one cell's value / change, for a track (also used for every selected row)
    bool get (te::Track& t, int col) const
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        switch (col)
        {
            case cArrange: return TrackVis::inArrange (t);
            case cMixer:   return TrackVis::inMixer (t);
            case cOn:      return ! (bool) t.state.getProperty ("maxTrackOff", false);
            case cMute:    return t.isMuted (false);
            case cSolo:    return t.isSolo (false);
            case cRec:     return at != nullptr && armed (*at);
            case cFreeze:  return at != nullptr && at->isFrozen (te::Track::individualFreeze);
            default:       return false;
        }
    }

    void set (te::Track& t, int col, bool v)
    {
        auto& edit = project.getEdit();
        auto* um = &edit.getUndoManager();
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        switch (col)
        {
            case cArrange: if (v) t.state.removeProperty (TrackVis::hideArrange, um); else t.state.setProperty (TrackVis::hideArrange, true, um); break;
            case cMixer:   if (v) t.state.removeProperty (TrackVis::hideMixer, um);   else t.state.setProperty (TrackVis::hideMixer, true, um);   break;
            case cOn:
                if (get (t, cOn) == v) break;
                t.state.setProperty ("maxTrackOff", ! v, um);
                t.setProcessing (v);
                edit.restartPlayback();
                break;
            case cMute: t.state.setProperty (te::IDs::mute, v, um); break;      // (2026-12-26, mixer-17: setMute / setSolo write past Undo)
            case cSolo: t.state.setProperty (te::IDs::solo, v, um); break;
            case cRec:  if (at != nullptr && armed (*at) != v && ! (v && RecSafe::is (*at))) setArmed (*at, v); break;   // (a record-safe track stays off)
            case cFreeze:
                if (at != nullptr && at->isFrozen (te::Track::individualFreeze) != v)
                    if (auto r = at->setFrozen (v, te::Track::individualFreeze); r.failed()) lastError = r.getErrorMessage();
                break;
            default: break;
        }
    }

    // (2026-12-26, mixer-17) with Exclusive solo the later rows do not un-solo the first
    void setAll (const Array<te::Track::Ptr>& targets, int col, bool v)
    {
        for (int i = 0; i < targets.size(); ++i)
        {
            const ScopedValueSetter<bool> keep (Project::addingSolo(), i > 0);
            set (*targets[i], col, v);
        }
    }

    // (2026-12-26, c4-7) the row whose value decides on / off: `first`, or when it has no such cell (R and FREEZE of a folder, R of a
    // record-safe track: always off, so the column could only be switched on) the first one that has
    te::Track& deciding (const Array<te::Track::Ptr>& targets, te::Track& first, int col) const
    {
        if (col != cRec && col != cFreeze) return first;
        auto has = [col] (te::Track& t) { auto* at = dynamic_cast<te::AudioTrack*> (&t); return at != nullptr && ! (col == cRec && RecSafe::is (*at)); };
        if (has (first)) return first;
        for (auto& t : targets) if (has (*t)) return *t;
        return first;
    }

    // a cell clicked: this row, or every selected row when it is one of them
    void clickCell (int row, int col)
    {
        if (listedStale()) { refresh(); return; }
        if (! isPositiveAndBelow (row, listed.size())) return;
        lastError = {};                       // (2026-12-26, mixer-35: one failed freeze hid the help line for good)
        auto* t = listed[row].get();
        if (col == cOutput || col == cInput)
        {
            // (mixer-35) every selected row, as the help line says; the input could only be read
            Array<te::AudioTrack::Ptr> targets;
            if (auto* at = dynamic_cast<te::AudioTrack*> (t)) targets.add (at);
            if (selected.count (t->itemID) > 0)
                for (auto& o : listed) if (auto* at = dynamic_cast<te::AudioTrack*> (o.get()); at != nullptr && at != t && selected.count (at->itemID) > 0) targets.add (at);
            if (dynamic_cast<te::AudioTrack*> (t) != nullptr) { if (col == cInput) showInputMenu (targets); else showOutputMenu (targets); }
            repaint();
            return;
        }
        if (col < cArrange || col > cFreeze) return;
        bool v = ! get (*t, col);
        project.getEdit().getUndoManager().beginNewTransaction ("Track Manager");
        if (selected.count (t->itemID) > 0 && selected.size() > 1)
        {
            Array<te::Track::Ptr> targets;       // (2026-12-24) a copy: freezing runs the message loop and the list is made again meanwhile
            for (auto& o : listed) if (selected.count (o->itemID) > 0) targets.add (o);
            v = ! get (deciding (targets, *t, col), col);
            setAll (targets, col, v);
        }
        else { te::Track::Ptr keep (t); set (*keep, col, v); }
        refresh();
    }

    // a column head clicked: the selected rows (or all listed) to the opposite of the first one's value
    void clickHead (int col)
    {
        if (listedStale()) { refresh(); return; }
        if (col < cArrange || col > cFreeze || listed.isEmpty()) return;
        Array<te::Track::Ptr> targets;
        for (auto& t : listed) if (selected.empty() || selected.count (t->itemID) > 0) targets.add (t);
        if (targets.isEmpty()) return;
        const bool v = ! get (deciding (targets, *targets.getFirst(), col), col);
        project.getEdit().getUndoManager().beginNewTransaction ("Track Manager");
        lastError = {};
        setAll (targets, col, v);
        refresh();
    }

    void clickName (int row, const ModifierKeys& mods)
    {
        if (listedStale()) { refresh(); return; }
        if (! isPositiveAndBelow (row, listed.size())) return;
        auto id = listed[row]->itemID;
        if (mods.isCommandDown()) { if (selected.count (id)) selected.erase (id); else selected.insert (id); anchor = row; }
        else if (mods.isShiftDown() && anchor >= 0)
        {
            for (int i = jmin (anchor, row); i <= jmax (anchor, row) && i < listed.size(); ++i) selected.insert (listed[i]->itemID);
        }
        else { selected.clear(); selected.insert (id); anchor = row; project.selectTrack (listed[row].get()); }
        rows.repaint(); repaint();
    }

    void startRename (int row)
    {
        if (listedStale()) { refresh(); return; }
        if (! isPositiveAndBelow (row, listed.size())) return;
        renaming = listed[row];
        rename.setText (renaming->getName(), false);
        rename.setBounds (colX[cName] + 30, row * rowH + 2, colX[cArrange] - colX[cName] - 36, rowH - 6);
        rename.setVisible (true);
        rename.grabKeyboardFocus();
        rename.selectAll();
    }

    String lastError;

    //==============================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1.darker (0.15f));
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (String (listed.size()) + (listed.size() == 1 ? " track  ·  " : " tracks  ·  ")      // (2026-12-26, design-31: the rows in the list)
                    + String ((int) selected.size()) + " selected",
                    getWidth() - 316, 18, 300, 16, Justification::centredRight);
        auto head = headArea();
        g.setColour (c.bg2); g.fillRoundedRectangle (head.toFloat(), 6.0f);
        const char* names[] = { "TRACK", "ARRANGE", "MIXER", "ON", "M", "S", "R", "FREEZE", "INPUT", "OUTPUT", "PLUG-INS", "LATENCY" };
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        for (int i = 0; i < numCols; ++i) g.drawText (names[i], colX[i] + 10, head.getY() + 6, colX[i + 1] - colX[i] - 10, 14, Justification::centredLeft);
        g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText (lastError.isNotEmpty() ? lastError
                                           : String ("Arrange / Mixer: show or hide the track there.  A click changes the cell; on a selected row, every selected row.  "
                                                     "Click a column head to set the selected rows.  Double-click a name to rename."),
                    16, getHeight() - 26, getWidth() - 32, 16, Justification::centredLeft, true);
    }

    void resized() override
    {
        filter.setBounds (16, 50, 260, 28);
        int x = 290;
        for (auto* b : tabs) { const int w = 22 + b->getButtonText().length() * 8; b->setBounds (x, 50, w, 28); x += w + 6; }
        auto head = headArea();
        vp.setBounds (16, head.getBottom() + 6, getWidth() - 32, getHeight() - head.getBottom() - 6 - 36);
        refresh();
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (! headArea().contains (e.getPosition()) || e.mods.isPopupMenu()) return;       // (2026-12-26, c4-15)
        for (int i = cArrange; i <= cFreeze; ++i) if (e.x >= colX[i] && e.x < colX[i + 1]) clickHead (i);
    }

private:
    Project& project;
    // (2026-12-26, app-8-3) opens ready to type: a typed word ran as shortcuts on the song
    void parentHierarchyChanged() override { if (isShowing()) MessageManager::callAsync ([sp = SafePointer<TrackManager> (this)] { if (sp != nullptr && sp->isShowing()) sp->filter.grabKeyboardFocus(); }); }
    TextEditor filter, rename;
    OwnedArray<TextButton> tabs;
    Viewport vp;
    int kind = 0, anchor = -1;
    te::Track::Ptr renaming;

    Rectangle<int> headArea() const { return { 16, 92, getWidth() - 32, 26 }; }

    void finishRename (bool keep)
    {
        if (! rename.isVisible()) return;
        rename.setVisible (false);
        if (keep && renaming != nullptr && rename.getText().trim().isNotEmpty()) { project.getEdit().getUndoManager().beginNewTransaction ("Rename Track"); renaming->setName (rename.getText().trim()); }
        renaming = nullptr;
        refresh();
    }

    void timerCallback() override { if (! rename.isVisible()) refresh(); }

    static bool armed (te::AudioTrack& at)
    {
        for (auto in : at.edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, at, 0) && in->isRecordingEnabled (at.itemID)) return true;
        return false;
    }
    static void setArmed (te::AudioTrack& at, bool on)
    {
        auto& edit = at.edit;
        if (on && ! TrackHelpers::giveInputForArm (at)) return;       // (2026-12-26, midi-1)
        for (auto in : edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, at, 0)) in->setRecordingEnabled (at.itemID, on);
    }
    static String inputOf (te::Track& t)
    {
        StringArray s;
        for (auto in : t.edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, t, 0)) s.add (in->getInputDevice().getName());
        return s.isEmpty() ? String ("-") : s.joinIntoString (", ");
    }
    static String outputOf (te::Track& t)
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (&t))
            return outputTargetName (*at);          // (2026-12-26, code-24)
        if (auto* p = t.getParentFolderTrack()) return p->getName();
        return "Master";
    }

    // (2026-12-26, mixer-35) the devices are looked up again by name when one is picked: a restarted device makes new ones
    void showInputMenu (const Array<te::AudioTrack::Ptr>& targets)
    {
        PopupMenu m;
        auto pick = [this, targets] (const String& name, bool midi)
        {
            if (project.getEditPtr() == nullptr || targets.getFirst()->state.getParent().isValid() == false) return;
            auto& edit = project.getEdit();
            te::InputDeviceInstance* wanted = nullptr;
            for (auto in : Inputs::choices (edit))
                if (in->getInputDevice().getName() == name && (in->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice) == midi) wanted = in;
            // (2026-12-26, c4-20) gone since the menu opened: nothing is changed (it took every input off)
            if (wanted == nullptr && name.isNotEmpty()) { lastError = name + " is not there any more"; refresh(); return; }
            edit.getUndoManager().beginNewTransaction ("Track input");
            for (auto& k : targets) if (auto why = Inputs::set (*k, wanted); why.isNotEmpty()) lastError = why;
            edit.restartPlayback();
            refresh();
        };
        bool any = false, midiHead = false;
        PopupMenu list;
        for (auto in : Inputs::choices (project.getEdit()))
        {
            const bool midi = in->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice, on = te::isOnTargetTrack (*in, *targets.getFirst(), 0);
            if (midi && ! midiHead) { midiHead = true; list.addSectionHeader ("MIDI"); }
            const auto name = in->getInputDevice().getName();
            list.addItem (name, true, on, [pick, name, midi] { pick (name, midi); });
            any = any || on;
        }
        m.addItem ("No input", true, ! any, [pick] { pick ({}, false); });
        m.addSeparator();
        for (PopupMenu::MenuItemIterator it (list); it.next();) m.addItem (it.getItem());
        m.showMenuAsync ({});
    }

    void showOutputMenu (const Array<te::AudioTrack::Ptr>& targets)     // (the first one is the row that was clicked)
    {
        PopupMenu m;
        auto& t = *targets.getFirst();
        auto* cur = t.getOutput().getDestinationTrack();
        m.addItem (defaultTargetName (t), true, goesToMaster (t), [this, targets]
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Track output");
            for (auto& k : targets) k->getOutput().setOutputToDefaultDevice (false);
            refresh();
        });
        m.addSeparator();
        for (auto* o : te::getAudioTracks (project.getEdit()))
            if (o != &t && ! o->getOutput().feedsInto (&t))
            {
                te::AudioTrack::Ptr dst (o);
                m.addItem (String (CharPointer_UTF8 ("\xe2\x86\x92 ")) + o->getName(), true, cur == o, [this, targets, dst]
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Track output");
                    for (auto& k : targets) if (k != dst && ! dst->getOutput().feedsInto (k.get())) k->getOutput().setOutputToTrack (dst.get());      // (no circles)
                    refresh();
                });
            }
        m.showMenuAsync ({});
    }

    //==============================================================================
    struct Rows : public Component
    {
        TrackManager* owner = nullptr;

        int rowAt (int y) const { return y / rowH; }
        static int colAt (int x) { for (int i = 0; i < numCols; ++i) if (x + 16 >= colX[i] && x + 16 < colX[i + 1]) return i; return -1; }

        void paint (Graphics& g) override
        {
            auto& o = *owner;
            auto& c = P();
            const auto txt = Colour (0xffe4e4e4), dim = c.text3;
            const auto green = UI::vivid (Colour (0xff00c853)), red = P().rec, cyan = UI::vivid (Colour (0xff1fc8f0));
            const auto mute = P().mute, solo = P().solo;           // (2026-12-26, design-18: the colours of every other M S R)
            for (int i = 0; i < o.listed.size(); ++i)
            {
                auto* t = o.listed[i].get();
                const float y = (float) (i * rowH + 3);
                const int X = -16;                                          // the rows sit 16 px in
                const bool sel = o.selected.count (t->itemID) > 0;
                if (sel)            { g.setColour (UI::vivid (Colour (0xff1f3c78))); g.fillRoundedRectangle (0.0f, y, (float) getWidth(), rowH - 1.0f, 5.0f); }
                else if (i % 2 == 0) { g.setColour (c.bg1); g.fillRoundedRectangle (0.0f, y, (float) getWidth(), rowH - 1.0f, 5.0f); }
                auto col = TrackHelpers::colourOf (*t);
                g.setColour (UI::vivid (col)); g.fillRoundedRectangle (10.0f, y + 6, 4.0f, 18.0f, 2.0f);
                const bool on = o.get (*t, cOn);
                g.setColour (on ? txt : dim); g.setFont (FontOptions (UI::fs (12.0f)));
                const int indent = t->getParentFolderTrack() != nullptr ? 12 : 0;
                g.drawText (t->getName(), 22 + indent, (int) y + 7, colX[cArrange] - colX[cName] - 28 - indent, 16, Justification::centredLeft, true);

                auto eye = [&] (int colIdx, bool v)
                {
                    auto r = Rectangle<float> ((float) (colX[colIdx] + X + 20), y + 9, 18, 11);
                    g.setColour (v ? txt : Colour (0xff555555));
                    g.drawEllipse (r, 1.5f);
                    g.fillEllipse (r.withSizeKeepingCentre (5.0f, 5.0f));
                    if (! v) g.drawLine (r.getX(), r.getBottom() + 2, r.getRight(), r.getY() - 2, 1.5f);
                };
                eye (cArrange, o.get (*t, cArrange));
                eye (cMixer, o.get (*t, cMixer));
                g.setColour (on ? green : Colour (0xff3a3a3a)); g.fillEllipse ((float) (colX[cOn] + X + 12), y + 7, 16, 16);
                auto pill = [&] (int colIdx, const char* lab, bool v, Colour onCol, bool enabled)
                {
                    auto r = Rectangle<float> ((float) (colX[colIdx] + X + 6), y + 7, 22, 16);
                    g.setColour (! enabled ? Colour (0xff2c2c2c) : v ? onCol : Colour (0xff3a3a3a)); g.fillRoundedRectangle (r, 4.0f);
                    g.setColour (v ? Colours::white : Colour (0xff969696)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                    g.drawText (lab, r, Justification::centred);
                };
                const bool audio = dynamic_cast<te::AudioTrack*> (t) != nullptr;
                pill (cMute, "M", o.get (*t, cMute), mute, true);
                pill (cSolo, "S", o.get (*t, cSolo), solo, true);
                pill (cRec, "R", o.get (*t, cRec), red, audio);
                pill (cFreeze, "F", o.get (*t, cFreeze), cyan, audio);
                g.setFont (FontOptions (UI::fs (11.5f)));
                const auto in = audio ? inputOf (*t) : String ("-");
                g.setColour (in == "-" ? dim : Colour (0xffd4d4d4));
                g.drawText (in, colX[cInput] + X + 10, (int) y + 7, colX[cOutput] - colX[cInput] - 14, 16, Justification::centredLeft, true);
                g.setColour (Colour (0xffd4d4d4));
                const auto out = outputOf (*t);
                g.drawText (out, colX[cOutput] + X + 10, (int) y + 7, colX[cPlugins] - colX[cOutput] - 30, 16, Justification::centredLeft, true);
                if (audio)
                {
                    const float tx = (float) (colX[cOutput] + X + 14) + jmin ((float) (colX[cPlugins] - colX[cOutput] - 34),
                                                                              (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), out));
                    Path tri; tri.addTriangle (tx, y + 12, tx + 8, y + 12, tx + 4, y + 17);
                    g.setColour (Colour (0xff969696)); g.fillPath (tri);
                }
                int plugins = 0; double lat = 0;
                if (auto* list = TrackHelpers::pluginListFor (t->edit, t))
                    for (auto* p : *list)
                    {
                        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) || dynamic_cast<te::LevelMeterPlugin*> (p)) continue;
                        if (! p->isEnabled()) continue;
                        ++plugins; lat += p->getLatencySeconds();
                    }
                g.setColour (txt); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText (String (plugins), colX[cPlugins] + X + 10, (int) y + 7, 50, 16, Justification::centredLeft);
                g.setColour (lat >= 0.00005 && on ? txt : dim);
                g.drawText (! on ? String ("-") : lat < 0.00005 ? String ("0") : String (lat * 1000.0, 1) + " ms", colX[cLatency] + X + 10, (int) y + 7, 90, 16, Justification::centredLeft);
            }
        }

        void mouseDown (const MouseEvent& e) override
        {
            const int r = rowAt (e.y), col = colAt (e.x);
            if (e.mods.isPopupMenu() && col != cInput && col != cOutput) return;       // (2026-12-26, c4-15: a right-click switched the cell)
            if (col == cName) owner->clickName (r, e.mods);
            else if (col >= 0) owner->clickCell (r, col);
        }
        void mouseDoubleClick (const MouseEvent& e) override { if (colAt (e.x) == cName) owner->startRename (rowAt (e.y)); }
    };
    Rows rows;
};
