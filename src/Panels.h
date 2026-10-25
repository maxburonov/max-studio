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
        g.fillAll (P().bg0);
        auto top = getLocalBounds().removeFromTop (36);
        g.setColour (P().bg1); g.fillRect (top);
        g.setColour (P().text); g.setFont (FontOptions (13.0f, Font::bold));
        g.drawText ("Mixer", top.reduced (14, 0), Justification::centredLeft);
        g.setColour (P().text3); g.setFont (FontOptions (11.0f));
        g.drawText (String (juce::CharPointer_UTF8 ("F3 to close \xc2\xb7 click empty slot to insert \xc2\xb7 right-click plugin for side-chain")), top.reduced (14, 0), Justification::centredRight);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (36);
        r.reduce (10, 10);
        // the master keeps the width it has in the main window (dragged there with its splitter)
        masterStrip.setBounds (r.removeFromRight (jlimit (170, 440, Settings::get().getIntValue ("masterW", 250))));
        r.removeFromRight (12);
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
    ChannelStrip masterStrip { project, ChannelStrip::Style::master };
    ValueTree watched;

    void attach()
    {
        if (watched.isValid()) watched.removeListener (this);
        if (project.getEditPtr() == nullptr) return;
        watched = project.getEdit().state;
        watched.addListener (this);
        addAndMakeVisible (masterStrip);
        masterStrip.setTrack (nullptr, true);
        masterStrip.onEmptySlotClicked = [this] (te::Track* t, int s, Component* c) { if (onEmptySlot) onEmptySlot (t, s, c); };
        rebuild();
    }

public:
    void releaseEdit()
    {
        if (watched.isValid()) watched.removeListener (this);
        watched = {};
        strips.clear();
        masterStrip.setTrack (nullptr, false);
    }
private:

    void rebuild()
    {
        strips.clear();
        for (auto t : te::getAudioTracks (project.getEdit()))
        {
            auto* s = strips.add (new ChannelStrip (project, ChannelStrip::Style::mixer));
            s->setTrack (t, false);
            s->setSelected (project.selectedTrack.get() == t);
            s->onSelect = [this] (te::Track* tr) { project.selectTrack (tr); };
            s->onEmptySlotClicked = [this] (te::Track* tr, int sl, Component* c) { if (onEmptySlot) onEmptySlot (tr, sl, c); };
            content.addAndMakeVisible (s);
        }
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
};

#include "MediaBrowser.h"
