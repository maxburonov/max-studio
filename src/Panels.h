#pragma once
#include "ChannelStrip.h"

//==============================================================================
// A folder bus in the mixer: the folder's own fader, pan, mute and solo (its tracks are summed into it)
class FolderStrip : public Component, private Timer
{
public:
    FolderStrip (Project& p, te::FolderTrack& f) : project (p), folder (&f)
    {
        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 60, 18);
        fader.setRange (-60.0, 6.0, 0.1); fader.setSkewFactorFromMidPoint (-12.0);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.setTextValueSuffix (" dB");
        fader.setTooltip ("The folder bus level (everything in the folder goes through it)");
        fader.onDragStart = [this] { project.getEdit().getUndoManager().beginNewTransaction ("Folder bus level"); };
        fader.onValueChange = [this] { if (auto f = ft()) if (std::abs (TrackHelpers::folderLevelDb (*f) - (float) fader.getValue()) > 0.05f) TrackHelpers::setFolderLevelDb (*f, (float) fader.getValue()); };
        pan.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0, 0.01); pan.setDoubleClickReturnValue (true, 0.0);
        pan.setTooltip ("The folder bus pan");
        pan.onDragStart = [this] { project.getEdit().getUndoManager().beginNewTransaction ("Folder bus pan"); };
        pan.onValueChange = [this] { if (auto v = vol()) if (std::abs (v->getPan() - (float) pan.getValue()) > 0.005f) v->setPan ((float) pan.getValue()); };
        for (auto* b : { &muteB, &soloB }) { b->setClickingTogglesState (false); addAndMakeVisible (*b); }
        muteB.onColour = P().mute; soloB.onColour = P().solo; soloB.blinkWhenOn = true;
        muteB.setTooltip ("Mute the folder bus"); soloB.setTooltip ("Solo the folder bus");
        muteB.onClick = [this] { if (folder != nullptr) { project.getEdit().getUndoManager().beginNewTransaction ("Mute"); folder->setMute (! folder->isMuted (false)); } };
        soloB.onClick = [this] { if (folder != nullptr) { project.getEdit().getUndoManager().beginNewTransaction ("Solo"); folder->setSolo (! folder->isSolo (false)); } };
        addAndMakeVisible (fader); addAndMakeVisible (pan);
        fader.mousePlace = "fader"; pan.mousePlace = "pan";
        sync(); startTimerHz (10);
    }
    te::Track* getTrack() const { return folder.get(); }
    // (user, 21:26: "how do I put a common compressor / reverb on the AUTO FX bus?") the bus's own inserts: click one
    // to open it, right-click to bypass or remove it, the empty slot to add one
    std::function<void (te::Track*, int, Component*)> onEmptySlot;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (P().bg1); g.fillRoundedRectangle (r, 4.0f);
        auto col = folder != nullptr ? folder->getColour() : P().accent;
        g.setColour (col.isTransparent() ? P().accent : col); g.fillRect (r.removeFromTop (4.0f));
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
        g.drawText ("FOLDER BUS", getLocalBounds().removeFromTop (22).withTrimmedTop (4), Justification::centred);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawFittedText (folder != nullptr ? folder->getName() : String(), getLocalBounds().removeFromBottom (26).reduced (4, 0), Justification::centred, 1);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 0);
        r.removeFromTop (24);
        pan.setBounds (r.removeFromTop (44).withSizeKeepingCentre (40, 40));
        auto ms = r.removeFromTop (24);
        muteB.setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (2)); soloB.setBounds (ms.reduced (2));
        // inserts (up to 6 shown, then the empty one)
        slotRects.clear();
        auto ins = r.removeFromTop (jmin (6, (int) inserts().size()) * 19 + 22);
        for (int i = 0; i < jmin (6, (int) inserts().size()) + 1; ++i) slotRects.add (ins.removeFromTop (19).reduced (0, 1));
        r.removeFromBottom (26);
        fader.setBounds (r.reduced (8, 6));
    }
    void paintOverChildren (Graphics& g) override
    {
        auto list = inserts();
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        for (int i = 0; i < slotRects.size(); ++i)
        {
            auto r = slotRects[i].toFloat();
            const bool empty = i >= (int) list.size();
            g.setColour (empty ? P().bg0 : (list[(size_t) i]->isEnabled() ? Colour (0xff3b2a63) : P().bg2)); g.fillRoundedRectangle (r, 3.0f);
            g.setColour (empty ? P().text3 : (list[(size_t) i]->isEnabled() ? Colour (0xffe9ddff) : P().text3));
            g.drawText (empty ? String ("+  insert") : list[(size_t) i]->getName(), r.reduced (5, 0), Justification::centredLeft, true);
        }
    }
    void mouseDown (const MouseEvent& e) override
    {
        auto list = inserts();
        for (int i = 0; i < slotRects.size(); ++i)
        {
            if (! slotRects[i].contains (e.getPosition())) continue;
            if (i >= (int) list.size()) { if (onEmptySlot) onEmptySlot (folder.get(), TrackHelpers::nextSlot (project.getEdit(), folder.get()), this); return; }
            te::Plugin::Ptr pl = list[(size_t) i];
            if (! e.mods.isPopupMenu()) { pl->showWindowExplicitly(); return; }
            PopupMenu m;
            m.addItem (pl->isEnabled() ? "Bypass" : "Turn on", [this, pl] { project.getEdit().getUndoManager().beginNewTransaction ("Bypass"); pl->setEnabled (! pl->isEnabled()); repaint(); });
            m.addItem ("Remove", [this, pl] { project.getEdit().getUndoManager().beginNewTransaction ("Remove plugin"); pl->deleteFromParent(); resized(); repaint(); });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
            return;
        }
    }

private:
    Project& project;
    te::Track::Ptr folder;             // (the strip is rebuilt when the folder is deleted)
    MouseActions::TableSlider<Slider> fader, pan;          // (307) clicks read through the mouse table
    UI::FlatButton muteB { "M" }, soloB { "S" };

    te::FolderTrack* ft() const { return dynamic_cast<te::FolderTrack*> (folder.get()); }
    te::VolumeAndPanPlugin* vol() const { auto f = dynamic_cast<te::FolderTrack*> (folder.get()); return f != nullptr ? f->getVolumePlugin() : nullptr; }
    Array<Rectangle<int>> slotRects;
    int lastInserts = -1;
    // the bus's plugins but its own fader and meter
    std::vector<te::Plugin*> inserts() const
    {
        std::vector<te::Plugin*> v;
        if (folder != nullptr)
            for (auto p : folder->pluginList)
                if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr) v.push_back (p);
        return v;
    }
    void sync()
    {
        if (auto f = ft(); f != nullptr && ! fader.isMouseButtonDown()) fader.setValue (TrackHelpers::folderLevelDb (*f), dontSendNotification);
        if (auto v = vol(); v != nullptr && ! pan.isMouseButtonDown()) pan.setValue (v->getPan(), dontSendNotification);
        pan.setEnabled (vol() != nullptr);      // a plain (VCA) folder has no pan of its own
        if (folder != nullptr)
        {
            muteB.setToggleState (folder->isMuted (false), dontSendNotification);
            soloB.setToggleState (folder->isSolo (false), dontSendNotification);
        }
    }
    void timerCallback() override
    {
        sync();
        if (const int n = (int) inserts().size(); n != lastInserts) { lastInserts = n; resized(); repaint(); }
    }
};

//==============================================================================
// Full-screen mixer (F3)
class MixerView : public Component, private te::ValueTreeAllEventListener, private AsyncUpdater, private ChangeListener
{
public:
    MixerView (Project& p) : project (p)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (false, true);
        project.addChangeListener (this);
        project.selectionChanged.addChangeListener (this);
        attach();
    }

    ~MixerView() override
    {
        project.removeChangeListener (this);
        project.selectionChanged.removeChangeListener (this);
        if (watched.isValid()) watched.removeListener (this);
    }

    std::function<void (te::Track*, int, Component*)> onEmptySlot;

    void paint (Graphics& g) override
    {
        g.fillAll (ThemeManager::get().isLogicTheme() ? Colour (0xff535353) : Colour (0xff171717));   // (Logic's mixer)
        auto top = getLocalBounds().removeFromTop (36);
        g.setColour (P().bg1); g.fillRect (top);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText ("Mixer", top.reduced (14, 0), Justification::centredLeft);
        // the names of the rows, once, on the left (they stood on every strip)
        if (labelW > 0 && ! strips.isEmpty())
        {
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (10.5f)));
            for (auto& [text, y] : strips[jmin (1, strips.size() - 1)]->rowNames())
                g.drawText (text, 4, viewport.getY() + y - 8, labelW - 10, 16, Justification::centredRight, true);
        }
        // (2026-11-14, review DS10) the shortcuts went into the tooltips (F3: View menu; slots: their own tooltips)
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (36);
        r.reduce (0, 10);
        labelW = r.getWidth() > 620 ? 98 : 10;
        r.removeFromLeft (labelW); r.removeFromRight (10);
        if (labelW < 40) labelW = 0;
        // (no master here: the main window's master stays visible next to the mixer - one master, half the work)
        viewport.setBounds (r);
        int x = 0;
        for (auto* s : order) { s->setBounds (x, 0, stripW, r.getHeight() - (viewport.isHorizontalScrollBarShown() ? 10 : 0)); x += stripW + 2; }
        content.setSize (jmax (x, r.getWidth()), r.getHeight());
    }

private:
    static constexpr int stripW = 96;
    int labelW = 0;
    Project& project;
    Viewport viewport;
    Component content;
    OwnedArray<ChannelStrip> strips;
    OwnedArray<FolderStrip> folders;      // folder buses (summing folders), in track order with the strips
    Array<Component*> order;
    ValueTree watched;

    void attach()
    {
        if (watched.isValid()) watched.removeListener (this);
        if (project.getEditPtr() == nullptr) return;
        watched = project.getEdit().state;
        watched.addListener (this);
        order.clear(); folders.clear(); strips.clear();      // a new edit: nothing to keep
        rebuild();
    }

public:
    void releaseEdit()
    {
        if (watched.isValid()) watched.removeListener (this);
        watched = {};
        order.clear(); folders.clear(); strips.clear();
    }
private:

    // a track added / removed / moved: strips of tracks that are still there are kept (no plugin UI or meter is
    // rebuilt), only new tracks get a new strip
    void rebuild()
    {
        order.clear();
        folders.clear();
        OwnedArray<ChannelStrip> old;
        old.swapWith (strips);
        for (auto any : te::getAllTracks (project.getEdit()))
        {
            // (293, user: "the folder bus in the mixer should have a volume meter like the other tracks and work fully
            // like a track") a folder bus is a full console strip: inserts, sends, pan, fader, meter, M / S, group,
            // automation mode, comments; its output is the folder it is in, or the master
            te::Track* t = nullptr;
            if (auto f = dynamic_cast<te::FolderTrack*> (any)) { if (! f->isSubmixFolder()) continue; t = f; }
            else t = dynamic_cast<te::AudioTrack*> (any);
            if (t == nullptr) continue;
            if (! TrackVis::inMixer (*t)) continue;              // (302) hidden in the Track Manager
            ChannelStrip* s = nullptr;
            for (int i = 0; i < old.size(); ++i)
                if (old[i]->getTrack() == t) { s = old.removeAndReturn (i); break; }
            if (s == nullptr)
            {
                s = new ChannelStrip (project, ChannelStrip::Style::mixer);
                s->setTrack (t, false);
                // (2026-12-26, commands-2) the strip is what is selected now, not the clips in the arrange behind the mixer
                s->onSelect = [this] (te::Track* tr)
                {
                    if (auto& sel = project.getSelection(); tr != nullptr && ! sel.isSelected (tr)) sel.selectOnly (tr);
                    project.selectTrack (tr);
                };
                s->onEmptySlotClicked = [this] (te::Track* tr, int sl, Component* c) { if (onEmptySlot) onEmptySlot (tr, sl, c); };
                content.addAndMakeVisible (s);
            }
            s->setSelected (project.selectedTrack.get() == t);
            strips.add (s);
            order.add (s);
        }
        old.clear();   // strips of deleted tracks
        resized();
    }

    void changeListenerCallback (ChangeBroadcaster* b) override
    {
        if (b == &project) { attach(); return; }
        for (auto* s : strips) s->setSelected (s->getTrack() == project.selectedTrack.get());
    }

    void handleAsyncUpdate() override { PerfLog::Activity act ("rebuilding the mixer"); rebuild(); }
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    {
        if (i == TrackVis::hideMixer && te::TrackList::isTrack (v)) triggerAsyncUpdate();       // (302) shown / hidden
    }
    void valueTreeChildAdded (ValueTree&, ValueTree& c) override         { if (te::TrackList::isTrack (c)) triggerAsyncUpdate(); }
    void valueTreeChildRemoved (ValueTree&, ValueTree& c, int) override  { if (te::TrackList::isTrack (c)) triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (ValueTree& parent, int a, int b) override
    {
        auto ca = parent.getChild (a), cb = parent.getChild (b);
        if (te::TrackList::isTrack (ca) || te::TrackList::isTrack (cb)) triggerAsyncUpdate();   // tracks moved
    }
};

#include "BrowserIndex.h"
#include "MediaBrowser.h"
