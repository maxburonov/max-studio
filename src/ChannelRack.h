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

        stepsBox.onChange = [this]
        {
            auto pat = pm().getSelected();
            if (! pat.isValid() || stepsBox.getSelectedId() <= 0) return;
            // (2026-12-26, app3-9) its clips in the arrangement get longer / shorter with it
            const int held = pm().setLength (pat, stepsBox.getSelectedId(), pm().undoStep ("Pattern length"));
            if (held > 0) say (String (held) + (held == 1 ? " clip" : " clips") + " of " + pat[IDs::name].toString() + " could not get longer: another clip begins there");
            resized(); repaint();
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
            pm().addPattern (freeName(), pm().newLength (project.getEdit().getTransport().getPosition()), pm().undoStep ("New pattern"));      // (2026-12-26, mixer-36: undo; app3-7: two bars)
            refresh();
        };
        clonePattern.onClick = [this] { if (auto pat = pm().getSelected(); pat.isValid()) { pm().clonePattern (pat, pm().undoStep ("Clone pattern")); refresh(); } };
        sendToPlaylist.onClick = [this]
        {
            auto pat = pm().getSelected();
            if (! pat.isValid()) { say ("No pattern yet: + New pattern, or + Sample"); return; }
            auto& e = project.getEdit();
            auto pos = e.getTransport().getPosition();
            const auto b = ArrangeView::barOf (e.tempoSequence, e.tempoSequence.toBeats (pos).inBeats()).start;      // (2026-12-26, code-11: a bar of the time signature)
            pm().undoStep ("Pattern to Arrange");
            const auto done = pm().placePattern (pat, e.tempoSequence.toTime (te::BeatPosition::fromBeats (b)));
            // (2026-12-26, app3-16) a second one was laid on top of the first (everything twice, 9.5 dB louder)
            const auto where = pat[IDs::name].toString() + ", bar " + String (e.tempoSequence.toBarsAndBeats (e.tempoSequence.toTime (te::BeatPosition::fromBeats (b + 1.0e-6))).bars + 1);
            if (done.made + done.there == 0) say ("No channels yet: + Sample");
            else if (done.made == 0) say (where + ": it is there already");
            else say (where + ": sent to the arrangement" + (done.over > 0 ? " - over other clips there, both play (Cmd+Z takes it back)" : ""));
        };
        addChannel.onClick = [this]
        {
            auto fc = std::make_shared<FileChooser> ("Choose a sample", Settings::samplesDir(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
            fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc] (const FileChooser& c)
            {
                if (c.getResult().existsAsFile()) addSamples ({ c.getResult().getFullPathName() });
            });
        };
        // (2026-12-26, app3-15) each one a step of its own in Undo
        prevSample.onClick = [this] { if (auto t = (checkSelection(), selectedChannel)) { pm().undoStep ("Previous sample"); project.stepRackSample (*t, -1); preview (*t); repaint(); } };
        nextSample.onClick = [this] { if (auto t = (checkSelection(), selectedChannel)) { pm().undoStep ("Next sample"); project.stepRackSample (*t, +1); preview (*t); repaint(); } };
        loadSample.onClick = [this]
        {
            if (auto t = (checkSelection(), selectedChannel))
            {
                File cur (t->state[IDs::sample].toString());
                auto fc = std::make_shared<FileChooser> ("Replace sample", cur.getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
                fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc, tp = te::Track::Ptr (t), id = t->itemID] (const FileChooser& c)
                {
                    auto* t = project.getEditPtr() != nullptr ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (project.getEdit(), id)) : nullptr;
                    if (t != nullptr && t == tp.get() && c.getResult().existsAsFile()) { pm().undoStep ("Replace sample"); project.setRackSample (*t, c.getResult()); t->setName (c.getResult().getFileNameWithoutExtension()); repaint(); }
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
        letGo();
        setSelected (nullptr);
    }

    void refresh()
    {
        if (patternsTree.isValid()) patternsTree.removeListener (this);
        if (project.getEditPtr() == nullptr) return;
        patternsTree = pm().getPatternsTree();
        patternsTree.addListener (this);

        auto pat = pm().getSelected();
        fillStepsBox();
        for (auto* c : std::initializer_list<Component*> { &stepsBox, &clonePattern, &sendToPlaylist, &swing }) c->setEnabled (pat.isValid());       // (2026-12-26, app-8-8)
        if (pat.isValid())
        {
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
        for (auto& f : files)
            if (isSample (f) && File (f).existsAsFile())
                if (auto* t = project.addRackChannel (File (f))) { pm().joinPlaces (*t); last = t; }          // (2026-12-26, app3-8)
        if (last == nullptr) return;
        // (2026-12-26, app3-6) the first sample of an empty project: a pattern too, or the rack shows no row and no steps
        if (pm().numPatterns() == 0) pm().addPattern ("Pattern 1", pm().newLength (project.getEdit().getTransport().getPosition()), &project.getEdit().getUndoManager());
        setSelected (last);
        scroll = 1 << 20;                  // (the new one is the last row; resized() holds it to the end)
        refresh();
    }

    // (2026-12-26, mixer-22) many channels: the wheel scrolls the rows (over the patterns: sideways)
    Wheel::Pixels wheelX, wheelY;   // (2026-12-26, control-3)
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        if (chipArea.contains (e.getPosition())) { chipScroll -= wheelX.take (d * 300.0); resized(); repaint(); return; }
        if (! rowsArea().contains (e.getPosition()) || dragRow >= 0) return;
        const int was = scroll;
        scroll = jlimit (0, maxScroll(), scroll - wheelY.take (w.deltaY * 300.0));
        if (scroll != was) repaint (rackArea);
    }

    // the selected channel's track may have been deleted (the rack keeps a plain pointer): forget it then
    bool checkSelection()
    {
        if (selectedChannel == nullptr || project.getEditPtr() == nullptr) return true;
        if (pm().getChannelTracks().contains (selectedChannel)) return true;     // (safe: selectedHold keeps it alive)
        setSelected (nullptr);
        letGo();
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
            g.setColour (sel ? c.neutralOn : c.bg3);          // (2026-12-26, design-16)
            g.fillRoundedRectangle (chip.area.toFloat(), 6.0f);
            g.setColour (sel ? c.onNeutral() : c.text2);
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
        g.setColour (c.text);
        g.drawText (String (roundToInt (swing.getValue() * 100)) + "%", head.withTrimmedLeft (214).withWidth (40), Justification::centredLeft);

        auto pat = pm().getSelected();
        if (! pat.isValid())
        {
            // (2026-12-26, app-8-8) it was an empty box without a word
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText ("No pattern: \"+ New pattern\" starts one", rackArea.withTrimmedTop (40).withTrimmedBottom (44), Justification::centred);
            return;
        }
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
        loadSample.setBounds (row.removeFromLeft (128).withHeight (26));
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
                if (e.mods.isPopupMenu()) { patternMenu (chip.id); return; }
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
            if (ledR.contains (e.getPosition())) { project.toggleMute (*t); repaint(); return; }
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
                    dragRow = row; dragX = e.x;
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
        // (2026-12-26, app3-22) every step between the last place of the mouse and this one: a quick drag left holes
        const int from = jmin (dragX, e.x), to = jmax (dragX, e.x);
        dragX = e.x;
        bool any = false;
        for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s)
            if (const auto r = stepRect (dragRow, s); r.getX() <= to && r.getRight() > from)
                if (PatternModel::getStep (pat, chans[dragRow]->itemID, s) != paintVelocity)
                { pm().setStepNoRegen (pat, chans[dragRow]->itemID, s, paintVelocity, &pm().edit.getUndoManager()); any = true; }
        if (any) { pm().regenerate (pat); repaint(); }
    }

    void mouseUp (const MouseEvent&) override { dragRow = -1; }

    std::function<void (const String&)> onStatus;      // a line for the status bar

    // (2026-12-26, ideas-B 5) made by the main window (it needs the library and the song's key), put in here: one undo step
    std::function<void (te::AudioTrack&)> onLayeredKick;
    static inline const Identifier kickLayers { "maxKickLayers" };       // the library files used so far on this channel, one a line
    void putKick (te::AudioTrack& t, const File& f, const StringArray& layers)
    {
        auto* um = pm().undoStep ("Layered kick");
        // the name goes with it while it is the old sample's name; one he wrote himself stays
        auto plain = [] (const String& s) { return s.toLowerCase().removeCharacters (" _-"); };
        const bool named = plain (t.getName()) == plain (File (t.state[IDs::sample].toString()).getFileNameWithoutExtension());
        project.setRackSample (t, f);
        if (named) t.setName ("Kick");
        t.state.setProperty (kickLayers, layers.joinIntoString ("\n"), um);
        preview (t); repaint();
    }

private:
    void say (const String& s) { if (onStatus) onStatus (s); }
    String freeName() { for (int n = pm().numPatterns() + 1;; ++n) if (const auto s = "Pattern " + String (n); ! pm().getPatternsTree().getChildWithProperty (IDs::name, s).isValid()) return s; }

    // (2026-12-26, app3-7) the lengths: 16 / 32 / 64, and where a bar is not 16 steps also 1, 2 and 4 bars of this time signature; a length a
    // pattern has already stays in the list
    int barSteps = 0;
    void fillStepsBox()
    {
        auto& e = project.getEdit();
        auto& sig = e.tempoSequence.getTimeSigAt (e.getTransport().getPosition());
        barSteps = pm().stepsInBar (e.getTransport().getPosition());
        const auto pat = pm().getSelected();
        std::set<int> bars, plain { 16, 32, 64 };
        if (barSteps != 16) for (int n : { 1, 2, 4 }) bars.insert (barSteps * n);
        for (int i = 0; i < pm().numPatterns(); ++i) plain.insert (jmax (1, (int) pm().getPattern (i)[IDs::lengthSteps]));
        stepsBox.clear (dontSendNotification);
        if (! bars.empty()) stepsBox.addSectionHeading ("1, 2, 4 bars of " + String (sig.numerator.get()) + "/" + String (sig.denominator.get()));
        for (int s : bars) stepsBox.addItem (String (s) + " steps", s);
        if (! bars.empty()) stepsBox.addSectionHeading ("Other lengths");
        for (int s : plain) if (bars.count (s) == 0) stepsBox.addItem (String (s) + " steps", s);
        if (pat.isValid()) stepsBox.setSelectedId ((int) pat[IDs::lengthSteps], dontSendNotification);
    }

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
    // (2026-12-26, app3) the plug-in whose parameters the knobs show lives as long as they show it
    te::Plugin::Ptr bound;
    void letGo() { attackK.bind (nullptr); sustainK.bind (nullptr); speedK.bind (nullptr); mixK.bind (nullptr); bound = nullptr; }
    te::AudioTrack* selectedChannel = nullptr;
    te::Track::Ptr selectedHold;        // keeps the selected track object alive, so the pointer above never dangles
    void setSelected (te::AudioTrack* t) { selectedChannel = t; selectedHold = t; }
    ValueTree patternsTree;

    struct Chip { Rectangle<int> area; String id; };
    Array<Chip> patternChips;
    Rectangle<int> rackArea, detailArea;
    int gridTop = 0;
    static constexpr int rowH = 44;
    int dragRow = -1, dragX = 0, paintVelocity = 110;
    int lastStep = -2, hiddenTicks = 0;
    String shownSample;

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
        // (2026-12-26, app3-18) the first channel that has a clip of it here; the place in the clip's content (a trimmed or looped clip stayed on the last step)
        for (auto t : chans)
            for (auto c : t->getClips())
                if (c->state[IDs::patternId].toString() == id && c->getPosition().time.contains (pos))
                {
                    double beats = e.tempoSequence.toBeats (pos).inBeats() - c->getStartBeat().inBeats() + c->getOffsetInBeats().inBeats();
                    if (const double loop = c->isLooping() ? c->getLoopLengthBeats().inBeats() : 0.0; loop > 1.0e-6)
                        beats = c->getLoopStartBeats().inBeats() + std::fmod (jmax (0.0, beats) + 1.0e-6, loop);
                    const int s = (int) std::floor (beats / PatternModel::stepBeats (c->state) + 1.0e-6);
                    return isPositiveAndBelow (s, (int) pat[IDs::lengthSteps]) ? s : -1;
                }
        return -1;
    }

    void bindTransient()
    {
        letGo();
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
            bound = tp;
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
            s->flushPendingUpdates();           // (2026-12-26, app3-15: a sample chosen just now is the one that is heard)
            const bool whole = Project::playsWhole (t);
            // (2026-12-26, app3-17) while the song plays nothing is stopped: the song's own sounds of this channel ended with the preview. A channel that
            // plays only the step has no sound of its own to add there
            if (project.getEdit().getTransport().isPlaying())
            {
                if (whole) { s->playNotes (BigInteger().setBit (PatternModel::note)); s->playNotes ({}); }
                return;
            }
            // (app3-1) stopped: the whole hit is heard, at most 3 s of a long sound
            s->allNotesOff();
            s->playNotes (BigInteger().setBit (PatternModel::note));
            previewed = t.itemID;
            Timer::callAfterDelay (whole ? 3000 : 300, [mine = ++previewCount, id = t.itemID, edit = project.getEditPtr(), rack = Component::SafePointer<ChannelRack> (this)]
            {
                // (looked up again: the project may be closed by then; a newer preview of the same channel ends itself)
                if (rack == nullptr || rack->project.getEditPtr() == nullptr || rack->project.getEditPtr() != edit) return;
                if ((rack->previewCount != mine && rack->previewed == id) || edit->getTransport().isPlaying()) return;
                if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit, id)))
                    if (auto* smp = track->pluginList.findFirstPluginOfType<te::SamplerPlugin>()) smp->allNotesOff();
            });
        }
    }
    int previewCount = 0;
    te::EditItemID previewed;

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
        m.addItem (String (juce::CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto* aw = new AlertWindow ("Rename channel", {}, MessageBoxIconType::NoIcon);
            aw->addTextEditor ("n", t.getName());
            aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
            aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([aw, live] (int r) { if (r == 1) if (auto* t2 = live()) { t2->edit.getUndoManager().beginNewTransaction ("Rename Track"); t2->setName (aw->getTextEditorContents ("n")); } }), true);
        });
        // (2026-12-26, ideas-B 5) sub + punch + click out of the library in place of this channel's sample
        if (onLayeredKick) m.addItem (track.state.hasProperty (kickLayers) ? "Make Another Layered Kick" : "Make a Layered Kick", Project::rackSampler (track) != nullptr, false, [this, live] { if (auto* t = live()) onLayeredKick (*t); });
        m.addItem ("Clear Steps", [this, live]
        {
            auto* tPtr = live(); if (tPtr == nullptr) return;
            auto& t = *tPtr;
            auto pat = pm().getSelected();
            auto* um = pm().undoStep ("Clear steps");
            for (int s = 0; s < (int) pat[IDs::lengthSteps]; ++s) pm().setStepNoRegen (pat, t.itemID, s, 0, um);
            pm().regenerate (pat); repaint();
        });
        m.addItem ("Fill Every 4 Steps", [this, live]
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
        // (2026-12-26, app3-1) how long a hit sounds: this channel, or all of them
        if (Project::rackSampler (track) != nullptr)
        {
            auto set = [this, live] (bool whole, bool all)
            {
                auto* t = live(); if (t == nullptr) return;
                pm().undoStep (whole ? "Play the whole sample" : "Play only the step");
                int n = 0;
                for (auto* c : pm().getChannelTracks()) if (all || c == t) if (Project::rackSampler (*c) != nullptr) { Project::setPlaysWhole (*c, whole); ++n; }
                say ((all ? String (n) + " channels" : t->getName()) + (whole ? ": every hit plays the whole sample" : ": the sample stops at the end of the step"));
            };
            int whole = 0, of = 0;
            for (auto* c : pm().getChannelTracks()) if (Project::rackSampler (*c) != nullptr) { ++of; whole += Project::playsWhole (*c) ? 1 : 0; }
            const bool mine = Project::playsWhole (track);
            PopupMenu len;
            len.addItem ("Whole Sample", true, mine, [set] { set (true, false); });
            len.addItem ("Only the Step", true, ! mine, [set] { set (false, false); });
            len.addSeparator();
            len.addItem ("All Channels: Whole Sample", true, whole == of, [set] { set (true, true); });
            len.addItem ("All Channels: Only the Step", true, whole == 0, [set] { set (false, true); });
            m.addSeparator();
            m.addSubMenu ("How Long a Hit Plays", len);
        }
        m.addSeparator();
        m.addItem ("Delete Channel", [this, live]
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

    // (2026-12-26, app3-27) a right-click on a pattern
    void patternMenu (const String& id)
    {
        PopupMenu m;
        m.addItem (String (juce::CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this, id] { renamePattern (id); });
        m.addItem ("Delete Pattern", [this, id]
        {
            if (project.getEditPtr() == nullptr) return;
            auto pat = pm().getPatternById (id);
            if (! pat.isValid()) return;
            const auto name = pat[IDs::name].toString();
            const int kept = pm().deletePattern (pat, pm().undoStep ("Delete pattern"));
            say (name + " deleted" + (kept > 0 ? "; its " + String (kept) + (kept == 1 ? " clip keeps its" : " clips keep their") + " notes as ordinary MIDI" : String()));
            refresh();
        });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    void renamePattern (const String& id)
    {
        if (project.getEditPtr() == nullptr) return;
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
        // a deleted channel: the knobs let go of its plugin at once. (2026-12-26, app3) with the rack closed too: + Sample, F6, Cmd+Z crashed, the engine
        // deletes the plug-in within a second and the knobs still held its parameters
        if (isShowing() || ++hiddenTicks % 6 == 0) checkSelection();
        if (isShowing() && project.getEditPtr() != nullptr)
        {
            if (! stepsBox.isPopupActive() && pm().stepsInBar (project.getEdit().getTransport().getPosition()) != barSteps) fillStepsBox();       // (2026-12-26, app3-7)
            // (app3-15) the sample's name after Undo
            if (const auto now = selectedChannel != nullptr ? selectedChannel->state[IDs::sample].toString() + selectedChannel->getName() : String(); now != shownSample) { shownSample = now; repaint(); }
        }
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
