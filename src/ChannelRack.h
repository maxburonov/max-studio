#pragma once
#include "ChannelStrip.h"

//==============================================================================
// Step-sequencer Step Rack: patterns, step grid, per-channel sample,
// volume, transient shaper, next/previous sample and live playback animation.
class ChannelRack : public Component,
                    public FileDragAndDropTarget,
                    public DragAndDropTarget,
                    private Timer,
                    private ValueTree::Listener
{
public:
    ChannelRack (Project& p) : project (p)
    {
        addAndMakeVisible (newPattern);
        addAndMakeVisible (clonePattern);
        addAndMakeVisible (sendToPlaylist);
        addAndMakeVisible (stepsBox);
        addAndMakeVisible (swing);
        addAndMakeVisible (addChannel);
        addAndMakeVisible (attackK);
        addAndMakeVisible (sustainK);
        addAndMakeVisible (speedK); addAndMakeVisible (mixK);
        addAndMakeVisible (guardB); addAndMakeVisible (modeB);
        guardB.setClickingTogglesState (true); modeB.setClickingTogglesState (true);
        guardB.setTooltip ("Clip guard: the louder hits never clip");
        modeB.setTooltip ("Per hit: the gain follows every hit. Smooth: the gain glides");
        guardB.onClick = [this] { if (auto tp = currentTransient()) tp->guardValue = guardB.getToggleState() ? 1.0f : 0.0f; };
        modeB.onClick = [this]
        {
            if (auto tp = currentTransient()) tp->smoothValue = modeB.getToggleState() ? 1.0f : 0.0f;
            modeB.setButtonText (modeB.getToggleState() ? "Smooth" : "Per hit");
        };
        addAndMakeVisible (prevSample);
        addAndMakeVisible (nextSample);
        addAndMakeVisible (loadSample);

        for (auto s : { 16, 32, 64 }) stepsBox.addItem (String (s) + " steps", s);
        stepsBox.onChange = [this]
        {
            auto pat = pm().getSelected();
            if (pat.isValid()) { pat.setProperty (IDs::lengthSteps, stepsBox.getSelectedId(), pm().undoStep ("Pattern length")); pm().regenerate (pat); resized(); }
        };

        swing.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        swing.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        swing.setRange (0.0, 1.0, 0.01);
        swing.onDragStart = [this] { pm().undoStep ("Pattern swing"); };
        swing.onValueChange = [this]
        {
            auto pat = pm().getSelected();
            if (pat.isValid()) { pat.setProperty (IDs::swing, swing.getValue(), &pm().edit.getUndoManager()); pm().regenerate (pat); }
            repaint();
        };

        newPattern.onClick = [this]
        {
            pm().addPattern ("Pattern " + String (pm().numPatterns() + 1), 32, pm().undoStep ("New pattern"));      // (2026-12-26, mixer-36: undo)
            refresh();
        };
        clonePattern.onClick = [this] { if (auto pat = pm().getSelected(); pat.isValid()) { pm().clonePattern (pat, pm().undoStep ("Clone pattern")); refresh(); } };
        sendToPlaylist.onClick = [this]
        {
            auto pat = pm().getSelected();
            if (! pat.isValid()) return;
            auto& e = project.getEdit();
            auto pos = e.getTransport().getPosition();
            const auto b = ArrangeView::barOf (e.tempoSequence, e.tempoSequence.toBeats (pos).inBeats()).start;      // (2026-12-26, code-11: a bar of the time signature)
            pm().undoStep ("Pattern to Arrange");
            pm().placePattern (pat, e.tempoSequence.toTime (te::BeatPosition::fromBeats (b)));
        };
        addChannel.onClick = [this]
        {
            auto fc = std::make_shared<FileChooser> ("Choose a sample", Settings::samplesDir(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
            fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc] (const FileChooser& c)
            {
                if (c.getResult().existsAsFile()) addSamples ({ c.getResult().getFullPathName() });
            });
        };
        prevSample.onClick = [this] { if (auto t = (checkSelection(), selectedChannel)) { project.stepRackSample (*t, -1); preview (*t); repaint(); } };
        nextSample.onClick = [this] { if (auto t = (checkSelection(), selectedChannel)) { project.stepRackSample (*t, +1); preview (*t); repaint(); } };
        loadSample.onClick = [this]
        {
            if (auto t = (checkSelection(), selectedChannel))
            {
                File cur (t->state[IDs::sample].toString());
                auto fc = std::make_shared<FileChooser> ("Replace sample", cur.getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
                fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc, tp = te::Track::Ptr (t), id = t->itemID] (const FileChooser& c)
                {
                    auto* t = project.getEditPtr() != nullptr ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (project.getEdit(), id)) : nullptr;
                    if (t != nullptr && t == tp.get() && c.getResult().existsAsFile()) { project.setRackSample (*t, c.getResult()); t->setName (c.getResult().getFileNameWithoutExtension()); repaint(); }
                });
            }
        };

        for (auto* k : { &attackK, &sustainK, &speedK, &mixK })
        {
            k->setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            k->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        }

        startTimerHz (60);
        refresh();
    }

    ~ChannelRack() override { if (patternsTree.isValid()) patternsTree.removeListener (this); }

    void releaseEdit()
    {
        if (patternsTree.isValid()) patternsTree.removeListener (this);
        patternsTree = {};
        attackK.bind (nullptr); sustainK.bind (nullptr); speedK.bind (nullptr); mixK.bind (nullptr);
        setSelected (nullptr);
    }

    void refresh()
    {
        if (patternsTree.isValid()) patternsTree.removeListener (this);
        if (project.getEditPtr() == nullptr) return;
        patternsTree = pm().getPatternsTree();
        patternsTree.addListener (this);

        auto pat = pm().getSelected();
        if (pat.isValid())
        {
            stepsBox.setSelectedId ((int) pat[IDs::lengthSteps], dontSendNotification);
            swing.setValue ((double) pat[IDs::swing], dontSendNotification);
        }
        auto chans = pm().getChannelTracks();
        if (selectedChannel == nullptr || ! chans.contains (selectedChannel))
            setSelected (chans.isEmpty() ? nullptr : chans.getFirst());
        bindTransient();
        resized();
        // the selected pattern's chip and the selected channel's row come into view
        if (const auto id = pat.isValid() ? pat[IDs::patternId].toString() : String(); id != shownPattern)
        {
            shownPattern = id;
            for (auto& chip : patternChips)
                if (chip.id == id) { chipScroll += jmax (0, chip.area.getRight() - chipArea.getRight()) - jmax (0, chipArea.getX() - chip.area.getX()); resized(); break; }
        }
        repaint();
    }

    // (2026-12-26, mixer-36) samples dropped from the Finder or the Browser: a channel each
    static bool isSample (const String& path) { return File (path).hasFileExtension ("wav;aif;aiff;flac;mp3"); }
    bool isInterestedInFileDrag (const StringArray& files) override { for (auto& f : files) if (isSample (f)) return true; return false; }
    void fileDragEnter (const StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const StringArray&) override            { dropHover = false; repaint(); }
    void filesDropped (const StringArray& files, int, int) override { dropHover = false; addSamples (files); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mediafile:"); }
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        addSamples (StringArray::fromLines (d.description.toString().fromFirstOccurrenceOf ("mediafile:", false, false)));
    }
    void addSamples (const StringArray& files)
    {
        repaint();
        if (project.getEditPtr() == nullptr) return;
        project.getEdit().getUndoManager().beginNewTransaction ("Add channels to the Step Rack");
        te::AudioTrack* last = nullptr;
        for (auto& f : files) if (isSample (f) && File (f).existsAsFile()) last = project.addRackChannel (File (f));
        if (last == nullptr) return;
        setSelected (last);
        scroll = 1 << 20;                  // (the new one is the last row; resized() holds it to the end)
        refresh();
    }

    // (2026-12-26, mixer-22) many channels: the wheel scrolls the rows (over the patterns: sideways)
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        if (chipArea.contains (e.getPosition())) { chipScroll -= roundToInt (d * 300.0f); resized(); repaint(); return; }
        if (! rowsArea().contains (e.getPosition()) || dragRow >= 0) return;
        const int was = scroll;
        scroll = jlimit (0, maxScroll(), scroll - roundToInt (w.deltaY * 200.0f));
        if (scroll != was) repaint (rackArea);
    }

    // the selected channel's track may have been deleted (the rack keeps a plain pointer): forget it then
    bool checkSelection()
    {
        if (selectedChannel == nullptr || project.getEditPtr() == nullptr) return true;
        if (pm().getChannelTracks().contains (selectedChannel)) return true;     // (safe: selectedHold keeps it alive)
        setSelected (nullptr);
        attackK.bind (nullptr); sustainK.bind (nullptr); speedK.bind (nullptr); mixK.bind (nullptr);
        MessageManager::callAsync ([sp = Component::SafePointer<ChannelRack> (this)] { if (sp != nullptr) sp->refresh(); });
        return false;
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg0);
        if (project.getEditPtr() == nullptr) return;
        checkSelection();

        // pattern chips
        for (auto& chip : patternChips)
        {
            Graphics::ScopedSaveState keep (g);
            if (! g.reduceClipRegion (chipArea)) break;
            auto pat = pm().getPatternById (chip.id);
            bool sel = pm().getSelected() == pat;
            g.setColour (sel ? c.accent.withAlpha (0.18f) : c.bg3);
            g.fillRoundedRectangle (chip.area.toFloat(), 6.0f);
            if (sel) { g.setColour (c.accent); g.drawRoundedRectangle (chip.area.toFloat().reduced (0.5f), 6.0f, 1.0f); }
            g.setColour (sel ? c.accent2 : c.text2);
            g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (pat[IDs::name].toString(), chip.area.reduced (10, 0), Justification::centredLeft);
        }

        // rack panel
        auto panel = rackArea.toFloat();
        g.setColour (c.bg1); g.fillRoundedRectangle (panel, 12.0f);
        g.setColour (c.line2); g.drawRoundedRectangle (panel.reduced (0.5f), 12.0f, 1.0f);
        auto head = rackArea.withHeight (40);
        g.setColour (c.bg2);
        g.fillRect (head.withTrimmedTop (12)); g.fillRoundedRectangle (head.toFloat(), 12.0f);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText ("Step Rack", head.reduced (14, 0), Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText ("Swing", head.withTrimmedLeft (140).withWidth (40), Justification::centredLeft);
        g.setColour (c.accent2);
        g.drawText (String (roundToInt (swing.getValue() * 100)) + "%", head.withTrimmedLeft (214).withWidth (40), Justification::centredLeft);

        auto pat = pm().getSelected();
        if (! pat.isValid()) return;
        int len = (int) pat[IDs::lengthSteps];
        auto playStep = currentStep();

        // step number header
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
        for (int s = 0; s < len; ++s)
        {
            auto cell = stepRect (0, s).withY (gridTop - 22).withHeight (18);
            if (s % 4 == 0) { g.setColour (c.text2); g.drawText (String (s / 4 + 1), cell, Justification::centred); }
            else { g.setColour (c.text3); g.drawText (String (juce::CharPointer_UTF8 ("\xc2\xb7")), cell, Justification::centred); }
        }

        auto chans = pm().getChannelTracks();
        for (int row = 0; row < chans.size(); ++row)
        {
            auto* t = chans[row];
            auto col = TrackHelpers::colourOf (*t);
            auto y = rowY (row);
            Graphics::ScopedSaveState keep (g);
            if (! g.reduceClipRegion (rowsArea()) || y + rowH < rowsArea().getY() || y > rowsArea().getBottom()) continue;
            bool hitNow = false;
            if (playStep >= 0) hitNow = PatternModel::getStep (pat, t->itemID, playStep) > 0;

            // number + LED
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (String (row + 1), rackArea.getX() + 8, y, 18, rowH, Justification::centred);
            g.setColour (t->isMuted (false) ? c.bg4 : c.green);
            g.fillEllipse ((float) rackArea.getX() + 34, (float) y + rowH * 0.5f - 5, 10, 10);

            // name button
            auto nameR = Rectangle<int> (rackArea.getX() + 56, y + 6, 160, rowH - 12);
            g.setColour (hitNow ? col.interpolatedWith (c.bg3, 0.55f) : (t == selectedChannel ? c.bg4 : c.bg3));
            g.fillRoundedRectangle (nameR.toFloat(), 6.0f);
            g.setColour (col); g.fillRect (nameR.removeFromLeft (3));
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText (t->getName(), nameR.reduced (8, 0), Justification::centredLeft, true);

            // steps
            for (int s = 0; s < len; ++s)
            {
                auto r = stepRect (row, s).toFloat();
                int vel = PatternModel::getStep (pat, t->itemID, s);
                bool beatGroup = (s / 4) % 2 == 1;
                if (vel > 0)
                {
                    auto on = col.withAlpha (0.45f + 0.55f * vel / 127.0f);
                    if (s == playStep) { g.setColour (col.withAlpha (0.5f)); g.fillRoundedRectangle (r.expanded (3), 6.0f); on = col.brighter (0.35f); }
                    g.setColour (on);
                    g.fillRoundedRectangle (r, 4.0f);
                    g.setColour (Colours::black.withAlpha (0.2f));
                    g.fillRect (r.removeFromBottom (3));
                }
                else
                {
                    g.setColour (s == playStep ? c.bg4.brighter (0.25f) : (beatGroup ? c.bg3.brighter (0.06f) : c.bg3));
                    g.fillRoundedRectangle (r, 4.0f);
                }
            }
        }

        // where the rows are when they do not all fit
        if (const int most = maxScroll(); most > 0)
        {
            const auto ra = rowsArea().toFloat();
            const float h = jmax (20.0f, ra.getHeight() * ra.getHeight() / (ra.getHeight() + (float) most));
            g.setColour (c.text3.withAlpha (0.5f));
            g.fillRoundedRectangle (ra.getRight() - 9.0f, ra.getY() + (ra.getHeight() - h) * (float) scroll / (float) most, 4.0f, h, 2.0f);
        }
        if (dropHover) { g.setColour (c.accent); g.drawRoundedRectangle (panel.reduced (1.0f), 12.0f, 2.0f); }

        // add-channel row hint
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText ("Drag a sample here or click +", addChannel.getBounds().translated (180, 0).withWidth (260), Justification::centredLeft);

        // channel detail panel
        auto det = detailArea.toFloat();
        g.setColour (c.bg1); g.fillRoundedRectangle (det, 10.0f);
        g.setColour (c.line); g.drawRoundedRectangle (det.reduced (0.5f), 10.0f, 1.0f);
        if (selectedChannel != nullptr)
        {
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText (String (juce::CharPointer_UTF8 ("Selected channel \xc2\xb7 ")) + selectedChannel->getName(), detailArea.reduced (14, 10).removeFromTop (18), Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            File sf (selectedChannel->state[IDs::sample].toString());
            g.drawText (sf.getFileName() + String (juce::CharPointer_UTF8 ("   \xc2\xb7   ")) + sf.getParentDirectory().getFileName(), detailArea.reduced (14, 10).withTrimmedTop (20).removeFromTop (14), Justification::centredLeft);
            g.drawText ("Transient", attackK.getBounds().translated (0, -16).withWidth (140).withHeight (14), Justification::centredLeft);
            g.drawText ("Attack", attackK.getBounds().translated (0, attackK.getHeight()).withHeight (14), Justification::centred);
            g.drawText ("Sustain", sustainK.getBounds().translated (0, sustainK.getHeight()).withHeight (14), Justification::centred);
            g.drawText ("Speed", speedK.getBounds().translated (0, speedK.getHeight()).withHeight (14), Justification::centred);
            g.drawText ("Mix", mixK.getBounds().translated (0, mixK.getHeight()).withHeight (14), Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (24, 18);
        auto top = r.removeFromTop (30);
        patternChips.clear();
        if (project.getEditPtr() == nullptr) return;
        // (2026-12-26, mixer-36) the buttons keep their place; more patterns than fit scroll in what is left (wheel)
        sendToPlaylist.setBounds (top.removeFromRight (150)); top.removeFromRight (8);
        stepsBox.setBounds (top.removeFromRight (100)); top.removeFromRight (8);
        std::vector<int> widths; int total = 0;
        for (int i = 0; i < pm().numPatterns(); ++i)
        {
            widths.push_back (30 + (int) GlyphArrangement::getStringWidth (FontOptions (UI::fs (11.5f)), pm().getPattern (i)[IDs::name].toString()));
            total += widths.back() + 6;
        }
        chipArea = top.removeFromLeft (jmin (total, jmax (0, top.getWidth() - 176)));
        chipScroll = jlimit (0, jmax (0, total - 6 - chipArea.getWidth()), chipScroll);
        for (int i = 0, x = chipArea.getX() - chipScroll; i < pm().numPatterns(); ++i)
        {
            patternChips.add ({ { x, chipArea.getY(), widths[(size_t) i], chipArea.getHeight() }, pm().getPattern (i)[IDs::patternId].toString() });
            x += widths[(size_t) i] + 6;
        }
        newPattern.setBounds (top.removeFromLeft (110)); top.removeFromLeft (6);
        clonePattern.setBounds (top.removeFromLeft (60));

        r.removeFromTop (16);
        detailArea = r.removeFromBottom (120);
        r.removeFromBottom (14);
        auto chans = pm().getChannelTracks();
        rackArea = r.withHeight (jmin (r.getHeight(), 40 + 30 + chans.size() * rowH + 44));
        gridTop = rackArea.getY() + 40 + 26;
        swing.setBounds (rackArea.getX() + 180, rackArea.getY() + 6, 30, 30);
        scroll = jlimit (0, maxScroll(), scroll);
        addChannel.setBounds (rackArea.getX() + 56, rackArea.getBottom() - 40, 160, 26);        // (2026-12-26, mixer-22: always at the foot of the rack)

        auto d = detailArea.reduced (14, 10);
        d.removeFromTop (40);
        auto row = d.removeFromLeft (360);
        prevSample.setBounds (row.removeFromLeft (34).withHeight (26)); row.removeFromLeft (4);
        nextSample.setBounds (row.removeFromLeft (34).withHeight (26)); row.removeFromLeft (8);
        loadSample.setBounds (row.removeFromLeft (110).withHeight (26));
        d.removeFromLeft (20);
        attackK.setBounds (d.removeFromLeft (52).withHeight (44).translated (0, 4)); d.removeFromLeft (10);
        sustainK.setBounds (d.removeFromLeft (52).withHeight (44).translated (0, 4)); d.removeFromLeft (10);
        speedK.setBounds (d.removeFromLeft (52).withHeight (44).translated (0, 4)); d.removeFromLeft (10);
        mixK.setBounds (d.removeFromLeft (52).withHeight (44).translated (0, 4)); d.removeFromLeft (14);
        auto bc = d.removeFromLeft (84);
        modeB.setBounds (bc.removeFromTop (22).translated (0, 4)); bc.removeFromTop (6);
        guardB.setBounds (bc.removeFromTop (22).translated (0, 4));
    }

    void mouseDown (const MouseEvent& e) override
    {
        for (auto& chip : patternChips)
            if (chipArea.contains (e.getPosition()) && chip.area.contains (e.getPosition()))
            {
                if (e.mods.isPopupMenu()) { renamePattern (chip.id); return; }
                pm().select (chip.id); refresh(); return;
            }

        auto pat = pm().getSelected();
        if (! pat.isValid() || ! rowsArea().contains (e.getPosition())) return;
        auto chans = pm().getChannelTracks();
        for (int row = 0; row < chans.size(); ++row)
        {
            auto* t = chans[row];
            auto nameR = Rectangle<int> (rackArea.getX() + 56, rowY (row) + 6, 160, rowH - 12);
            auto ledR = Rectangle<int> (rackArea.getX() + 30, rowY (row), 18, rowH);
            if (ledR.contains (e.getPosition())) { t->edit.getUndoManager().beginNewTransaction ("Mute"); t->setMute (! t->isMuted (false)); repaint(); return; }
            if (nameR.contains (e.getPosition()))
            {
                setSelected (t);
                project.selectTrack (t);
                bindTransient();
                preview (*t);
                if (e.mods.isPopupMenu()) channelMenu (*t);
                repaint();
                return;
            }
            for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s)
                if (stepRect (row, s).contains (e.getPosition()))
                {
                    paintVelocity = PatternModel::getStep (pat, t->itemID, s) > 0 ? 0 : 110;
                    if (e.mods.isShiftDown()) paintVelocity = 70;     // ghost note
                    dragRow = row;
                    pm().undoStep (paintVelocity > 0 ? "Add steps" : "Remove steps");
                    pm().setStep (pat, t->itemID, s, paintVelocity, &pm().edit.getUndoManager());
                    if (paintVelocity > 0) preview (*t);
                    repaint();
                    return;
                }
        }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragRow < 0) return;
        auto pat = pm().getSelected();
        auto chans = pm().getChannelTracks();
        if (! pat.isValid() || dragRow >= chans.size()) return;
        for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s)
            if (stepRect (dragRow, s).contains (Point<int> (e.x, rowY (dragRow) + rowH / 2)))
                if (PatternModel::getStep (pat, chans[dragRow]->itemID, s) != paintVelocity)
                { pm().setStep (pat, chans[dragRow]->itemID, s, paintVelocity, &pm().edit.getUndoManager()); repaint(); }
    }

    void mouseUp (const MouseEvent&) override { dragRow = -1; }

private:
    Project& project;
    UI::FlatButton newPattern { "+ New pattern" }, clonePattern { "Clone" }, sendToPlaylist { juce::CharPointer_UTF8 ("Send to Arrange \xe2\x86\xb5") },
                   addChannel { "+ Sample" }, prevSample { juce::CharPointer_UTF8 ("\xe2\x97\x80") }, nextSample { juce::CharPointer_UTF8 ("\xe2\x96\xb6") },
                   loadSample { String (juce::CharPointer_UTF8 ("Replace sample\xe2\x80\xa6")) };
    ComboBox stepsBox;
    Slider swing;
    ParamKnob attackK, sustainK, speedK, mixK;
    UI::FlatButton guardB { "Clip guard" }, modeB { "Per hit" };

    TransientPlugin* currentTransient() const
    {
        return const_cast<ChannelRack*> (this)->checkSelection() && selectedChannel != nullptr ? selectedChannel->pluginList.findFirstPluginOfType<TransientPlugin>() : nullptr;
    }
    te::AudioTrack* selectedChannel = nullptr;
    te::Track::Ptr selectedHold;        // keeps the selected track object alive, so the pointer above never dangles
    void setSelected (te::AudioTrack* t) { selectedChannel = t; selectedHold = t; }
    ValueTree patternsTree;

    struct Chip { Rectangle<int> area; String id; };
    Array<Chip> patternChips;
    Rectangle<int> rackArea, detailArea;
    int gridTop = 0;
    static constexpr int rowH = 44;
    int dragRow = -1, paintVelocity = 110;
    int lastStep = -2;

    PatternModel& pm() { return project.getPatterns(); }

    Rectangle<int> chipArea;            // where the pattern chips show
    int chipScroll = 0, scroll = 0;     // px
    String shownPattern;
    bool dropHover = false;
    int rowY (int row) const { return gridTop + row * rowH - scroll; }
    // the part of the rack the rows show in (between the step numbers and the "+ Sample" row)
    Rectangle<int> rowsArea() const { return { rackArea.getX(), gridTop, rackArea.getWidth(), jmax (0, rackArea.getBottom() - 44 - gridTop) }; }
    int maxScroll() { return jmax (0, pm().getChannelTracks().size() * rowH - rowsArea().getHeight()); }

    Rectangle<int> stepRect (int row, int step) const
    {
        auto pat = const_cast<ChannelRack*> (this)->pm().getSelected();
        int len = jmax (1, (int) pat[IDs::lengthSteps]);
        auto left = rackArea.getX() + 232, right = rackArea.getRight() - 16;
        auto w = (right - left) / (float) len;
        return Rectangle<int> ((int) (left + step * w) + 1, rowY (row) + 7, jmax (4, (int) w - 3), rowH - 14);
    }

    // Which step is sounding right now (for the playback animation)
    int currentStep()
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        if (! tr.isPlaying()) return -1;
        auto pat = pm().getSelected();
        auto id = pat[IDs::patternId].toString();
        auto pos = tr.getPosition();
        auto chans = pm().getChannelTracks();
        if (chans.isEmpty()) return -1;
        for (auto c : chans.getFirst()->getClips())
            if (c->state[IDs::patternId].toString() == id && c->getPosition().time.contains (pos))
            {
                auto beats = e.tempoSequence.toBeats (pos).inBeats() - c->getStartBeat().inBeats();
                return jlimit (0, (int) pat[IDs::lengthSteps] - 1, (int) std::floor (beats / PatternModel::stepBeats()));
            }
        return -1;
    }

    void bindTransient()
    {
        attackK.bind (nullptr); sustainK.bind (nullptr); speedK.bind (nullptr); mixK.bind (nullptr);
        if (! checkSelection() || selectedChannel == nullptr) return;
        auto tp = selectedChannel->pluginList.findFirstPluginOfType<TransientPlugin>();
        if (tp == nullptr)
            if (auto p = project.getEdit().getPluginCache().createNewPlugin (TransientPlugin::xmlTypeName, {}))
            {
                auto idx = selectedChannel->pluginList.indexOf (TrackHelpers::findInstrument (selectedChannel));
                selectedChannel->pluginList.insertPlugin (p, idx + 1, nullptr);
                tp = dynamic_cast<TransientPlugin*> (p.get());
            }
        if (tp != nullptr)
        {
            attackK.bind (tp->attackParam.get()); sustainK.bind (tp->sustainParam.get());
            speedK.bind (tp->speedParam.get()); mixK.bind (tp->mixParam.get());
            guardB.setToggleState (tp->guardValue.get() > 0.5f, dontSendNotification);
            modeB.setToggleState (tp->smoothValue.get() > 0.5f, dontSendNotification);
            modeB.setButtonText (modeB.getToggleState() ? "Smooth" : "Per hit");
        }
    }

    void preview (te::AudioTrack& t)
    {
        // audition the channel's sample through its own track
        if (auto s = t.pluginList.findFirstPluginOfType<te::SamplerPlugin>())
        {
            s->playNotes (BigInteger().setBit (PatternModel::note));
            Timer::callAfterDelay (300, [sp = te::Plugin::Ptr (s)] { if (auto smp = dynamic_cast<te::SamplerPlugin*> (sp.get())) smp->allNotesOff(); });
        }
    }

    void channelMenu (te::AudioTrack& track)
    {
        // (the menu is async: the track is looked up again when an item is picked - it may be gone by then)
        auto hold = te::Track::Ptr (&track);
        auto live = [this, hold]() -> te::AudioTrack*
        {
            if (project.getEditPtr() == nullptr) return nullptr;
            return te::findTrackForID (project.getEdit(), hold->itemID) == hold.get() ? dynamic_cast<te::AudioTrack*> (hold.get()) : nullptr;
        };
        PopupMenu m;
        m.addItem ("Rename", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto* aw = new AlertWindow ("Rename channel", {}, MessageBoxIconType::NoIcon);
            aw->addTextEditor ("n", t.getName());
            aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
            aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([aw, live] (int r) { if (r == 1) if (auto* t2 = live()) { t2->edit.getUndoManager().beginNewTransaction ("Rename Track"); t2->setName (aw->getTextEditorContents ("n")); } }), true);
        });
        m.addItem ("Clear steps", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto pat = pm().getSelected();
            auto* um = pm().undoStep ("Clear steps");
            for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s) pm().setStepNoRegen (pat, t.itemID, s, 0, um);
            pm().regenerate (pat); repaint();
        });
        m.addItem ("Fill every 4 steps", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto pat = pm().getSelected();
            auto* um = pm().undoStep ("Fill steps");
            for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s) pm().setStepNoRegen (pat, t.itemID, s, s % 4 == 0 ? 110 : 0, um);
            pm().regenerate (pat); repaint();
        });
        m.addItem ("Randomize (humanize)", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto pat = pm().getSelected();
            Random r;
            auto* um = pm().undoStep ("Randomize steps");
            for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s)
            {
                auto v = PatternModel::getStep (pat, t.itemID, s);
                if (v > 0) pm().setStepNoRegen (pat, t.itemID, s, jlimit (40, 127, v + r.nextInt (31) - 15), um);
            }
            pm().regenerate (pat); repaint();
        });
        m.addSeparator();
        m.addItem ("Delete channel", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto tp = te::Track::Ptr (&t);
            setSelected (nullptr);
            // (the rack may be gone, or another project open, by the time this runs)
            MessageManager::callAsync ([safe = Component::SafePointer<ChannelRack> (this), tp]
            {
                if (safe == nullptr || safe->project.getEditPtr() == nullptr) return;
                auto& e = safe->project.getEdit();
                if (te::findTrackForID (e, tp->itemID) != tp.get()) return;
                if (e.getTransport().isRecording()) return;                        // (2026-12-26, session-6)
                e.getUndoManager().beginNewTransaction ("Delete Track");
                e.deleteTrack (tp.get());
                safe->refresh();
            });
        });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    void renamePattern (const String& id)
    {
        auto pat = pm().getPatternById (id);
        auto* aw = new AlertWindow ("Rename pattern", {}, MessageBoxIconType::NoIcon);
        aw->addTextEditor ("n", pat[IDs::name].toString());
        aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, pat] (int r) mutable
        {
            if (r != 1) return;
            if (project.getEditPtr() == nullptr || pat.getParent() != pm().getPatternsTree()) return;      // (deleted, or another project meanwhile)
            pat.setProperty (IDs::name, aw->getTextEditorContents ("n"), pm().undoStep ("Rename pattern")); resized(); repaint();
        }), true);
    }

    void timerCallback() override
    {
        if (isShowing()) checkSelection();          // a deleted channel: the knobs let go of its plugin at once
        auto s = currentStep();
        if (s != lastStep) { lastStep = s; repaint (rackArea); }
    }

    void valueTreePropertyChanged (ValueTree&, const Identifier& i) override { if (i == IDs::name || i == IDs::lengthSteps || i == IDs::swing) refreshSoon(); repaint(); }
    void valueTreeChildAdded (ValueTree&, ValueTree&) override { resized(); repaint(); refreshSoon(); }
    void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { resized(); repaint(); refreshSoon(); }
    // (2026-12-26, mixer-36) after Undo / Redo of a pattern the chips, the length box and Swing follow
    void refreshSoon()
    {
        if (project.getEditPtr() == nullptr || ! project.getEdit().getUndoManager().isPerformingUndoRedo()) return;
        MessageManager::callAsync ([sp = Component::SafePointer<ChannelRack> (this)] { if (sp != nullptr) sp->refresh(); });
    }
};
