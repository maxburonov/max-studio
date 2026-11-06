#pragma once
#include "ChannelStrip.h"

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
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (String (juce::CharPointer_UTF8 ("F3 to close \xc2\xb7 click empty slot to insert \xc2\xb7 right-click plugin for side-chain")), top.reduced (14, 0), Justification::centredRight);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (36);
        r.reduce (10, 10);
        // (no master here: the main window's master stays visible next to the mixer - one master, half the work)
        viewport.setBounds (r);
        int x = 0;
        for (auto* s : strips) { s->setBounds (x, 0, stripW, r.getHeight() - (viewport.isHorizontalScrollBarShown() ? 10 : 0)); x += stripW + 2; }
        content.setSize (jmax (x, r.getWidth()), r.getHeight());
    }

private:
    static constexpr int stripW = 96;
    Project& project;
    Viewport viewport;
    Component content;
    OwnedArray<ChannelStrip> strips;
    ValueTree watched;

    void attach()
    {
        if (watched.isValid()) watched.removeListener (this);
        if (project.getEditPtr() == nullptr) return;
        watched = project.getEdit().state;
        watched.addListener (this);
        strips.clear();      // a new edit: nothing to keep
        rebuild();
    }

public:
    void releaseEdit()
    {
        if (watched.isValid()) watched.removeListener (this);
        watched = {};
        strips.clear();
    }
private:

    // a track added / removed / moved: strips of tracks that are still there are kept (no plugin UI or meter is
    // rebuilt), only new tracks get a new strip
    void rebuild()
    {
        auto tracks = te::getAudioTracks (project.getEdit());
        OwnedArray<ChannelStrip> old;
        old.swapWith (strips);
        for (auto t : tracks)
        {
            ChannelStrip* s = nullptr;
            for (int i = 0; i < old.size(); ++i)
                if (old[i]->getTrack() == t) { s = old.removeAndReturn (i); break; }
            if (s == nullptr)
            {
                s = new ChannelStrip (project, ChannelStrip::Style::mixer);
                s->setTrack (t, false);
                s->onSelect = [this] (te::Track* tr) { project.selectTrack (tr); };
                s->onEmptySlotClicked = [this] (te::Track* tr, int sl, Component* c) { if (onEmptySlot) onEmptySlot (tr, sl, c); };
                content.addAndMakeVisible (s);
            }
            s->setSelected (project.selectedTrack.get() == t);
            strips.add (s);
        }
        old.clear();   // strips of deleted tracks
        resized();
    }

    void changeListenerCallback (ChangeBroadcaster* b) override
    {
        if (b == &project) { attach(); return; }
        for (auto* s : strips) s->setSelected (s->getTrack() == project.selectedTrack.get());
    }

    void handleAsyncUpdate() override { rebuild(); }
    void valueTreeChanged() override {}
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
