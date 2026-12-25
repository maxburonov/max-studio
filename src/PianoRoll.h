#pragma once
#include "Project.h"
#include "MouseActions.h"
using tracktion::core::BeatPosition;
using tracktion::core::BeatDuration;

//==============================================================================
// step-style piano roll (works fully with the mouse — no MIDI keyboard needed).
//  click empty      = add note (last length, optional chord stamp)
//  drag note        = move (snapped)   ⌥-drag = copy   drag right edge = resize
//  right-click/drag = delete           ⌘-drag on empty = rubber-band select
//  Q quantize · ↑↓ transpose (⇧ = octave) · ←→ nudge · ⌘D duplicate · ⌫ delete
class PianoRoll : public Component, private Timer, private juce::ValueTree::Listener
{
public:
    // Settings changed the ghost notes / scale lock
    void syncOptions()
    {
        ghostBtn.setToggleState (Prefs::flag ("prGhost"), dontSendNotification);
        lockBtn.setToggleState (Prefs::flag ("prScaleLock"), dontSendNotification);
        repaint();
    }

    PianoRoll (Project& p) : project (p)
    {
        setWantsKeyboardFocus (true);
        for (auto* c : std::initializer_list<Component*> { &title, &gridBox, &snapBtn, &quantBtn, &chordBox, &scaleBtn, &velBtn, &closeBtn, &ghostBtn, &lockBtn, &arpBtn,
                                                                 &scaleQBtn, &strength, &swing, &velSlider })
            addAndMakeVisible (c);
        // the side panel (user 2026-12-22: "the MIDI editor as in Logic too"): quantize with strength and swing, scale, velocity
        for (auto* s : { &strength, &swing, &velSlider })
        {
            s->setSliderStyle (Slider::LinearHorizontal); s->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            s->onValueChange = [this] { repaint (side); };
        }
        strength.setRange (0, 100, 1); strength.setValue (100, dontSendNotification); strength.setDoubleClickReturnValue (true, 100);
        strength.setTooltip ("How far Q moves the notes to the grid (100 %: all the way)");
        swing.setRange (50, 75, 1); swing.setValue (50, dontSendNotification); swing.setDoubleClickReturnValue (true, 50);
        swing.setTooltip ("Swing: every second grid step comes later (50 %: straight, 66 %: triplet feel)");
        velSlider.setRange (1, 127, 1); velSlider.setValue (lastVelocity, dontSendNotification);
        velSlider.setTooltip ("The selected notes' velocity (they keep their differences); nothing selected: of the next note");
        velSlider.onDragStart = [this]
        {
            velFrom.clear(); velStart = velSlider.getValue(); velHeld = true;
            if (clip == nullptr || selected.isEmpty()) return;
            edit().getUndoManager().beginNewTransaction ("Velocity");
            for (auto& v : selected) if (auto* n = noteFor (v)) velFrom.push_back ({ v, n->getVelocity() });
        };
        velSlider.onDragEnd = [this] { velHeld = false; };
        velSlider.onValueChange = [this]
        {
            const int v = (int) velSlider.getValue();
            if (velHeld && clip != nullptr)
                for (auto& [state, from] : velFrom)
                    if (auto* n = noteFor (state)) n->setVelocity (jlimit (1, 127, from + v - (int) velStart), &edit().getUndoManager());
            lastVelocity = v;
            repaint();
        };
        scaleQBtn.setTooltip ("Moves the selected notes (or all) onto the project key's scale");
        scaleQBtn.onClick = [this] { quantizeToScale(); };
        quantBtn.setTooltip ("Quantizes the selected notes (or all) to the grid");
        arpBtn.setTooltip ("Arpeggiator: turn chords into runs (up, down, up/down, random)");
        arpBtn.onClick = [this] { showArpMenu(); };
        ghostBtn.setClickingTogglesState (true); ghostBtn.setToggleState (Settings::get().getBoolValue ("prGhost", true), dontSendNotification);
        ghostBtn.setTooltip ("Ghost notes: the notes of the other MIDI clips, greyed, to play along with");
        ghostBtn.onClick = [this] { Prefs::S().set ("prGhost", ghostBtn.getToggleState()); repaint(); };
        lockBtn.setClickingTogglesState (true); lockBtn.setToggleState (Settings::get().getBoolValue ("prScaleLock", false), dontSendNotification);
        lockBtn.setTooltip ("Scale lock: new and moved notes always land on the project key's scale");
        lockBtn.onClick = [this] { Prefs::S().set ("prScaleLock", lockBtn.getToggleState()); };

        title.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        title.setColour (Label::textColourId, P().text);

        gridBox.addItemList ({ "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T", "Bar" }, 1);
        gridBox.setSelectedId (3, dontSendNotification);
        gridBox.onChange = [this] { repaint(); };

        // several of these are on nearly always: lit in light grey, not four blue boxes in a row
        for (auto* b : { &snapBtn, &scaleBtn, &ghostBtn, &arpBtn, &velBtn }) b->onColour = Colour (0xff5a5a5a);
        snapBtn.setClickingTogglesState (true); snapBtn.setToggleState (true, dontSendNotification);
        scaleBtn.setClickingTogglesState (true); scaleBtn.setToggleState (true, dontSendNotification);
        scaleBtn.onClick = [this] { repaint(); };
        velBtn.setClickingTogglesState (true); velBtn.setToggleState (true, dontSendNotification);
        velBtn.onClick = [this] { resized(); repaint(); };
        quantBtn.onClick = [this] { quantize(); };
        closeBtn.onClick = [this] { if (onClose) onClose(); };

        chordBox.addItemList (chordNames(), 1);
        chordBox.setSelectedId (1, dontSendNotification);
        chordBox.setTooltip ("Chord stamp: every click adds a whole chord");
        startTimerHz (30);
    }

    ~PianoRoll() override { setClip (nullptr); }

    std::function<void()> onClose;

    int numSelectedNotes() const { return selected.size(); }        // (tests)
    void setClip (te::MidiClip* c)
    {
        // (2026-11-13 crash report 01:41:15: Piano Roll on a selected MIDI clip that was no longer on a track -
        // getTrack() was null) a clip without a track is not opened
        if (c != nullptr && c->getTrack() == nullptr) c = nullptr;
        if (clipState.isValid()) clipState.removeListener (this);
        clip = c;
        selected.clear();
        if (clip != nullptr)
        {
            clipState = clip->state;
            clipState.addListener (this);
            title.setText (clip->getName() + String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + clip->getTrack()->getName(), dontSendNotification);
            // centre view on the notes (or C4)
            int lo = 127, hi = 0;
            for (auto n : clip->getSequence().getNotes()) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
            int centreNote = hi >= lo ? (lo + hi) / 2 : 60;
            scrollY = jmax (0, (127 - centreNote) * noteH - 120);
            startBeat = jmax (0.0, clipStartBeat() - 1.0);
        }
        else clipState = {};
        repaint();
    }

    te::MidiClip* getClip() const { return clip.get(); }

    //==============================================================================
    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (toolbarH).reduced (8, 5);
        closeBtn.setBounds (bar.removeFromRight (26)); bar.removeFromRight (6);
        title.setBounds (bar.removeFromLeft (220));
        for (auto* c : std::initializer_list<Component*> { &gridBox, &snapBtn, &quantBtn, &chordBox, &scaleBtn, &lockBtn, &ghostBtn, &arpBtn, &velBtn })
        {
            if (getWidth() > 760 && getHeight() > 250 && (c == &gridBox || c == &quantBtn || c == &lockBtn)) continue;      // (in the side panel)
            auto w = c == &chordBox ? 120 : c == &gridBox ? 76 : 70;
            c->setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (6);
        }
        // the side panel, when there is room for it
        side = getWidth() > 760 && getHeight() > 250 ? r.removeFromLeft (sideW) : Rectangle<int>();
        for (auto* c : std::initializer_list<Component*> { &scaleQBtn, &strength, &swing, &velSlider }) c->setVisible (! side.isEmpty());
        quantBtn.setButtonText (side.isEmpty() ? "Quantize" : "Q");
        lockBtn.setButtonText (side.isEmpty() ? "Lock" : "Snap to scale");
        if (! side.isEmpty())
        {
            auto s = side.reduced (12, 0); s.removeFromTop (30);
            auto row = s.removeFromTop (24); quantBtn.setBounds (row.removeFromRight (34)); row.removeFromRight (6); gridBox.setBounds (row);
            s.removeFromTop (22); strength.setBounds (s.removeFromTop (18));
            s.removeFromTop (18); swing.setBounds (s.removeFromTop (18));
            s.removeFromTop (34);
            row = s.removeFromTop (24); scaleQBtn.setBounds (row.removeFromRight (34)); row.removeFromRight (6); lockBtn.setBounds (row);
            s.removeFromTop (34); velSlider.setBounds (s.removeFromTop (18));
            for (auto* c : std::initializer_list<Component*> { &strength, &swing, &velSlider }) c->setVisible (c->getBottom() < side.getBottom());
        }
        rulerArea = r.removeFromTop (rulerH);
        keys = r.removeFromLeft (keyW); rulerArea.removeFromLeft (keyW);
        if (velBtn.getToggleState()) { velArea = r.removeFromBottom (velH); keys.removeFromBottom (velH); }
        else velArea = {};
        grid = r;
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (0, toolbarH - 1, getWidth(), 1);
        g.fillRect (0, 0, getWidth(), 1);

        if (clip == nullptr)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (String (juce::CharPointer_UTF8 ("Double-click a MIDI clip (or press F7 with one selected) to edit it here")), grid, Justification::centred);
            return;
        }

        if (! side.isEmpty()) paintSide (g);
        paintRuler (g);
        paintGrid (g);
        paintGhosts (g);
        paintNotes (g);
        paintKeys (g);
        if (! velArea.isEmpty()) paintVelocity (g);

        if (lasso)
        {
            g.setColour (c.accent.withAlpha (0.15f)); g.fillRect (*lasso);
            g.setColour (c.accent); g.drawRect (*lasso);
        }
    }

    //==============================================================================
    // (307) the user's mouse actions: the keys are read through the table (note / empty grid), then the standard code
    void mouseDown (const MouseEvent& e0) override
    {
        maSpecial = 0;
        if (clip != nullptr && rulerArea.contains (e0.getPosition()))         // a click on the bar numbers: the playhead goes there
        {
            grabKeyboardFocus(); drag = {}; dragStart = e0.getPosition();
            edit().getTransport().setPosition (edit().tempoSequence.toTime (BeatPosition::fromBeats (jmax (0.0, snap (xToBeat (e0.x), false)))));
            repaint();
            return;
        }
        if (clip != nullptr && grid.contains (e0.getPosition()) && ! keys.contains (e0.getPosition()) && ! velArea.contains (e0.getPosition()))
        {
            maPlace = noteAt (e0.position) != nullptr ? "note" : "grid";
            auto r = MouseActions::resolve (maPlace, e0.mods);
            maSpecial = r.special;
            if (maSpecial == MouseActions::nothing) { drag = {}; return; }
            mouseDownStd (MouseActions::withMods (e0, r.mods));
            holdDrag();
            return;
        }
        maPlace = {};
        mouseDownStd (e0);
        holdDrag();
    }
    // (2026-12-26, control-11) Esc during a drag: the notes as they were at the press
    void holdDrag()
    {
        if (drag.mode == DragMode::none) return;
        HeldDrag::begin (*this, [this]
        {
            if (drag.mode != DragMode::lasso) edit().getUndoManager().undoCurrentTransactionOnly();
            lasso.reset(); selected.removeIf ([this] (const juce::ValueTree& s) { return noteFor (s) == nullptr; });
            drag = {}; repaint();
        });
    }

    void mouseDownStd (const MouseEvent& e)
    {
        if (clip == nullptr) return;
        grabKeyboardFocus();
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Piano roll edit");
        dragStart = e.getPosition();
        drag = {};

        if (keys.contains (e.getPosition()))
        {
            auto n = yToNote (e.y);
            if (auto t = audioTrack()) t->playGuideNote (n, te::MidiChannel (1), 100, true, true, false);
            heldKey = n;
            return;
        }

        if (velArea.contains (e.getPosition())) { velocityDrag (e); return; }
        if (! grid.contains (e.getPosition())) return;

        auto* hit = noteAt (e.position);
        bool copied = false;

        if (e.mods.isPopupMenu())
        {
            if (hit) deleteNote (*hit);
            drag.mode = DragMode::erase;
            return;
        }

        if (e.mods.isCommandDown() && hit == nullptr)
        {
            drag.mode = DragMode::lasso;
            if (! e.mods.isShiftDown()) selected.clear();
            return;
        }

        if (hit == nullptr)
        {
            // add note (or chord)
            auto beat = snap (xToBeat (e.x), true);
            auto pitch = yToNote (e.y);
            selected.clear();
            for (auto iv : chordIntervals())
            {
                auto p = iv == 0 ? lockToScale (pitch + iv) : lockToScale (lockToScale (pitch) + iv);
                if (! isPositiveAndBelow (p, 128)) continue;
                if (auto* n = clip->getSequence().addNote (p, toContent (beat), BeatDuration::fromBeats (lastLength), lastVelocity, 0, &um))
                    selected.add (n->state);
            }
            preview (pitch);
            hit = noteFor (selected.isEmpty() ? juce::ValueTree() : selected.getFirst());
            if (hit == nullptr) return;
        }
        else
        {
            // as in the Finder (290): Shift = the anchor .. this note (in time order), Cmd = this one in / out
            if (e.mods.isShiftDown() && noteFor (noteAnchor) != nullptr)
            {
                noteCursor = hit->state;
                applyNoteRange();
                repaint(); return;
            }
            if (e.mods.isCommandDown() || e.mods.isShiftDown())
            {
                if (selected.contains (hit->state)) selected.removeFirstMatchingValue (hit->state);
                else selected.add (hit->state);
                setNoteAnchor (hit->state, true);
                repaint(); return;
            }
            if (! selected.contains (hit->state)) { selected.clear(); selected.add (hit->state); }
            setNoteAnchor (hit->state, true);
            preview (hit->getNoteNumber());
            lastLength = hit->getLengthBeats().inBeats();
            lastVelocity = hit->getVelocity();

            if (e.mods.isAltDown())
            {
                // copy: originals stay, copies get dragged (always moved, never stretched)
                Array<juce::ValueTree> copies;
                juce::ValueTree mine;                    // the copy of the clicked note (2026-12-24: the first copy was taken, so a later note was stretched)
                for (auto& s : selected)
                    if (auto* n = noteFor (s))
                        if (auto* nn = clip->getSequence().addNote (n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(), n->getVelocity(), n->getColour(), &um))
                        { copies.add (nn->state); if (s == hit->state) mine = nn->state; }
                selected = copies;
                hit = noteFor (mine.isValid() ? mine : copies.getFirst());
                if (hit == nullptr) return;
                copied = true;
            }
        }

        // remember originals
        drag.anchor = hit->state;
        drag.orig.clear();
        for (auto& s : selected)
            if (auto* n = noteFor (s))
                drag.orig.add ({ s, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber() });

        auto noteR = noteRect (*hit);
        drag.mode = (! copied && e.x > noteR.getRight() - jmin (8.0f, noteR.getWidth() * 0.35f)) ? DragMode::resize : DragMode::move;
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();

        if (heldKey >= 0)
        {
            auto n = yToNote (e.y);
            if (n != heldKey) { heldKey = n; preview (n); }
            return;
        }

        // (2026-12-26, control-13) a click with a shaking hand put a note played off the grid onto it, or on the next pitch
        if ((drag.mode == DragMode::move || drag.mode == DragMode::resize) && ! reallyDragged (e)) return;
        if (drag.mode == DragMode::move || drag.mode == DragMode::resize || drag.mode == DragMode::lasso) edgeScroll (e);

        switch (drag.mode)
        {
            case DragMode::velocity: velocityDrag (e); break;
            case DragMode::erase:
                if (auto* n = noteAt (e.position)) deleteNote (*n);
                break;
            case DragMode::lasso:
            {
                lasso = Rectangle<int> (dragStart, e.getPosition()).getIntersection (grid);
                Array<juce::ValueTree> sel;
                for (auto n : clip->getSequence().getNotes())
                    if (noteRect (*n).toNearestInt().intersects (*lasso)) sel.add (n->state);
                selected = sel;
                repaint();
                break;
            }
            case DragMode::move:
            {
                auto* anchor = noteFor (drag.anchor);
                if (anchor == nullptr) break;
                double anchorOrig = 0; int anchorPitch = 0;
                for (auto& o : drag.orig) if (o.state == drag.anchor) { anchorOrig = o.start; anchorPitch = o.pitch; }
                auto rawDelta = (e.x - dragStart.x) / pxPerBeat;
                auto newAnchorEdit = snap (fromContent (anchorOrig) + rawDelta, false);
                auto delta = toContentDelta (newAnchorEdit) - anchorOrig;
                auto dp = yToNote (e.y) - yToNote (dragStart.y);
                if (maSpecial == MouseActions::timeOnly)  dp = 0;
                if (maSpecial == MouseActions::pitchOnly) delta = 0;
                {
                    // (2026-11-14, review Q9) the group moves by one amount that keeps every note in range (dragging past
                    // beat 0 or note 127 stacked the notes on top of each other)
                    double earliest = 1.0e12; int lo = 127, hi = 0;
                    for (auto& o : drag.orig) { earliest = jmin (earliest, o.start); lo = jmin (lo, o.pitch); hi = jmax (hi, o.pitch); }
                    if (! drag.orig.isEmpty()) { delta = jmax (delta, -earliest); dp = jlimit (-lo, 127 - hi, dp); }
                }
                for (auto& o : drag.orig)
                    if (auto* n = noteFor (o.state))
                    {
                        n->setStartAndLength (BeatPosition::fromBeats (jmax (0.0, o.start + delta)), BeatDuration::fromBeats (o.length), &um);
                        n->setNoteNumber (lockToScale (jlimit (0, 127, o.pitch + dp), dp), &um);
                    }
                if (dp != lastPreviewDelta) { lastPreviewDelta = dp; preview (anchorPitch + dp); }
                repaint();
                break;
            }
            case DragMode::resize:
            {
                auto dx = (e.x - dragStart.x) / pxPerBeat;
                for (auto& o : drag.orig)
                    if (auto* n = noteFor (o.state))
                    {
                        auto endEdit = snap (fromContent (o.start + o.length) + dx, true);
                        auto len = jmax (gridBeats() * (snapBtn.getToggleState() ? 1.0 : 0.25), toContentDelta (endEdit) - o.start);
                        n->setStartAndLength (BeatPosition::fromBeats (o.start), BeatDuration::fromBeats (len), &um);
                        if (o.state == drag.anchor) lastLength = len;
                    }
                repaint();
                break;
            }
            default: break;
        }
    }

    // (2026-12-26, control-20) notes or the lasso held at the edge of the grid: it scrolls, as the arrange does; the place of the press goes with it
    void edgeScroll (const MouseEvent& e)
    {
        auto past = [] (int p, int from, int lo, int hi) { return p > hi - 16 && p - from > 8 ? p - (hi - 16) : p < lo + 16 && from - p > 8 ? p - (lo + 16) : 0; };
        const auto down = e.getMouseDownPosition();
        const int px = past (e.x, down.x, grid.getX(), grid.getRight()), py = drag.mode == DragMode::resize ? 0 : past (e.y, down.y, grid.getY(), grid.getBottom());
        if (px == 0 && py == 0) return;
        const auto ms = Time::getMillisecondCounter();
        const double dt = ms - lastEdgeMs > 100 ? 0.016 : (double) (ms - lastEdgeMs) * 0.001;
        lastEdgeMs = ms;
        auto speed = [] (int p) { return (p > 0 ? 1.0 : -1.0) * jmin (1600.0, 100.0 + 15.0 * std::abs (p)); };        // px a second
        const double was = startBeat; const int wasY = scrollY;
        if (px != 0) startBeat = jmax (0.0, startBeat + speed (px) * dt / pxPerBeat);
        if (py != 0) scrollY = jlimit (0, jmax (0, 128 * noteH - grid.getHeight()), scrollY + edgeRest.take (speed (py) * dt));
        dragStart.x -= roundToInt ((startBeat - was) * pxPerBeat); dragStart.y -= scrollY - wasY;
        beginDragAutoRepeat (33);
    }
    uint32 lastEdgeMs = 0;
    Wheel::Pixels edgeRest;

    void mouseUp (const MouseEvent&) override
    {
        HeldDrag::end();
        maSpecial = 0; maPlace = {};
        if (heldKey >= 0) { if (auto t = audioTrack()) t->turnOffGuideNotes(); heldKey = -1; }
        lasso.reset();
        drag = {};
        lastPreviewDelta = 0;
        Timer::callAfterDelay (180, [sp = SafePointer<PianoRoll> (this)] { if (sp) if (auto t = sp->audioTrack()) t->turnOffGuideNotes(); });
        repaint();
    }

    void mouseMove (const MouseEvent& e) override
    {
        if (clip == nullptr || ! grid.contains (e.getPosition())) { setMouseCursor (MouseCursor::NormalCursor); return; }
        if (auto* n = noteAt (e.position))
        {
            auto r = noteRect (*n);
            setMouseCursor (e.x > r.getRight() - jmin (8.0f, r.getWidth() * 0.35f) ? MouseCursor::LeftRightResizeCursor : MouseCursor::DraggingHandCursor);
        }
        else setMouseCursor (MouseCursor::NormalCursor);
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        // (2026-12-26, control-3 / 5) as in the arrange: by how far the fingers went (every tiny move of a trackpad was a whole 15 % step), the zoom at
        // the mouse, one swipe one thing to its end, and the setting "Mouse wheel: Zoom"
        swipe.next (e, w);
        const bool alt = swipe.mods.isAltDown(), cmd = swipe.mods.isCommandDown(), shift = swipe.mods.isShiftDown();
        const bool wheelZooms = Settings::get().getIntValue ("view.wheel", 0) == 1;
        const float way = swipe.along (w);
        if (alt || cmd || shift || wheelZooms || ! swipe.vertical) followHeld = lastPlayBeat >= 0;       // (control-7: he looks elsewhere while it plays; let go as soon as the playhead is in view)
        if (alt && swipe.vertical)
        {
            const int by = wheelH.take (w.deltaY * 30.0);
            if (by == 0) return;
            const int my = jlimit (0, jmax (0, grid.getHeight()), e.y - grid.getY());
            const double row = (scrollY + my) / (double) noteH;
            noteH = jlimit (6, 30, noteH + by);
            scrollY = jlimit (0, jmax (0, 128 * noteH - grid.getHeight()), roundToInt (row * noteH) - my);
        }
        else if (alt || cmd != (wheelZooms && ! shift && swipe.vertical)) zoomAtMouse (e.x, std::exp ((double) way * ArrangeView::zoomSpeed()));
        else if (shift || ! swipe.vertical)
            startBeat = jmax (0.0, startBeat - (std::abs (way) > 0.0f ? way : Wheel::amount (w)) * 400.0 / pxPerBeat);
        else
        {
            const int by = wheelY.take (w.deltaY * 300.0);
            if (by == 0) return;
            scrollY = jlimit (0, jmax (0, 128 * noteH - grid.getHeight()), scrollY - by);
        }
        repaint();
    }
    Wheel::Swipe swipe;
    bool followHeld = false;
    Wheel::Pixels wheelY, wheelH;
    void zoomAtMouse (int x, double factor)
    {
        const auto beatAtMouse = xToBeat (x);
        pxPerBeat = jlimit (12.0, 600.0, pxPerBeat * factor);
        startBeat = jmax (0.0, beatAtMouse - (x - grid.getX()) / pxPerBeat);
    }
    void mouseMagnify (const MouseEvent& e, float scale) override { if (scale > 0.0f) { followHeld = lastPlayBeat >= 0; zoomAtMouse (e.x, scale); repaint(); } }      // (control-6)

    // zoom around the playhead (time) and the middle of the view (notes)
    void zoomBy (double timeFactor, double heightFactor)
    {
        if (timeFactor != 1.0)
        {
            auto play = clip != nullptr ? edit().tempoSequence.toBeats (edit().getTransport().getPosition()).inBeats() : startBeat;
            auto x = beatToX (play) - grid.getX();
            if (x < 0 || x > grid.getWidth()) { x = grid.getWidth() * 0.5f; play = xToBeat (grid.getX() + (int) x); }
            pxPerBeat = jlimit (12.0, 600.0, pxPerBeat * timeFactor);
            startBeat = jmax (0.0, play - x / pxPerBeat);
        }
        if (heightFactor != 1.0)
        {
            auto midNote = yToNote (grid.getCentreY());
            auto h = (int) std::round (noteH * heightFactor);
            if (h == noteH) h += heightFactor > 1.0 ? 1 : -1;
            noteH = jlimit (6, 30, h);
            scrollY = jlimit (0, jmax (0, 128 * noteH - grid.getHeight()), (127 - midNote) * noteH - grid.getHeight() / 2);
        }
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (clip == nullptr) return false;
        if (k == KeyPress::escapeKey && HeldDrag::escape()) return true;            // (2026-12-26, control-11)
        if (HeldDrag::active() && k != KeyPress::spaceKey) return true;             // (the notes under the mouse are not deleted or quantized in the middle of a drag)
        auto& um = edit().getUndoManager();
        auto mods = k.getModifiers();
        auto code = k.getKeyCode();

        if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey)
        {
            um.beginNewTransaction ("Delete notes");
            for (auto& s : selected) if (auto* n = noteFor (s)) clip->getSequence().removeNote (*n, &um);
            selected.clear(); repaint(); return true;
        }
        if (code == 'A' && mods.isCommandDown())
        {
            selected.clear();
            for (auto n : clip->getSequence().getNotes()) selected.add (n->state);
            repaint(); return true;
        }
        if (code == 'Q' && ! mods.isAnyModifierKeyDown()) { quantize(); return true; }
        // zoom like the arrange: Cmd + Left / Right (or G / H) = time, Cmd + Up / Down = note height
        if (mods.isCommandDown() && ! mods.isAltDown() && (code == KeyPress::leftKey || code == KeyPress::rightKey))
            { zoomBy (code == KeyPress::rightKey ? 1.25 : 1.0 / 1.25, 1.0); return true; }
        if (mods.isCommandDown() && ! mods.isAltDown() && (code == KeyPress::upKey || code == KeyPress::downKey))
            { zoomBy (1.0, code == KeyPress::downKey ? 1.2 : 1.0 / 1.2); return true; }
        if (! mods.isAnyModifierKeyDown() && (code == 'H' || code == 'G')) { zoomBy (code == 'H' ? 1.25 : 1.0 / 1.25, 1.0); return true; }
        if (code == KeyPress::upKey || code == KeyPress::downKey)
        {
            // (2026-11-14, review Q9) only the selection (Up after Escape transposed the whole clip), and the group moves by
            // one amount that keeps every note in 0..127 (each note was clamped alone: a chord got squashed into one pitch)
            if (selected.isEmpty()) return true;
            um.beginNewTransaction ("Transpose");
            int d = (code == KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1);
            int lo = 127, hi = 0;
            for (auto& s : selected) if (auto* n = noteFor (s)) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
            d = jlimit (-lo, 127 - hi, d);
            if (d != 0) for (auto& s : selected) if (auto* n = noteFor (s)) n->setNoteNumber (n->getNoteNumber() + d, &um);
            repaint(); return true;
        }
        // Shift + Left / Right: the selection grows / shrinks note by note, as in the Finder (290)
        if ((code == KeyPress::leftKey || code == KeyPress::rightKey) && mods.isShiftDown() && ! mods.isCommandDown() && ! mods.isAltDown())
        {
            extendNotes (code == KeyPress::rightKey ? 1 : -1);
            repaint(); return true;
        }
        if (code == KeyPress::leftKey || code == KeyPress::rightKey)
        {
            if (selected.isEmpty()) return true;            // (review Q9: only the selection, by one amount)
            um.beginNewTransaction ("Nudge");
            double d = (code == KeyPress::rightKey ? 1 : -1) * gridBeats();
            double earliest = 1.0e12;
            for (auto& s : selected) if (auto* n = noteFor (s)) earliest = jmin (earliest, n->getStartBeat().inBeats());
            d = jmax (d, -earliest);
            if (d != 0.0)
                for (auto& s : selected)
                    if (auto* n = noteFor (s))
                        n->setStartAndLength (BeatPosition::fromBeats (n->getStartBeat().inBeats() + d), n->getLengthBeats(), &um);
            repaint(); return true;
        }
        if (code == 'D' && mods.isCommandDown())
        {
            um.beginNewTransaction ("Duplicate notes");
            double lo = 1e9, hi = -1e9;
            for (auto& s : selected) if (auto* n = noteFor (s)) { lo = jmin (lo, n->getStartBeat().inBeats()); hi = jmax (hi, n->getEndBeat().inBeats()); }
            if (hi < lo) return true;
            auto span = std::ceil ((hi - lo) / gridBeats() - 1e-6) * gridBeats();
            Array<juce::ValueTree> copies;
            for (auto& s : selected)
                if (auto* n = noteFor (s))
                    if (auto* nn = clip->getSequence().addNote (n->getNoteNumber(), n->getStartBeat() + BeatDuration::fromBeats (span), n->getLengthBeats(), n->getVelocity(), n->getColour(), &um))
                        copies.add (nn->state);
            selected = copies; repaint(); return true;
        }
        if (code == KeyPress::escapeKey) { selected.clear(); repaint(); return true; }
        return false;
    }

private:
    Project& project;
    te::MidiClip::Ptr clip;
    juce::ValueTree clipState;

    Label title;
    ComboBox gridBox, chordBox;
    UI::FlatButton ghostBtn { "Ghost" }, lockBtn { "Lock" }, arpBtn { "Arp" };
    UI::FlatButton scaleQBtn { "Q" };
    Slider strength, swing, velSlider;
    std::vector<std::pair<juce::ValueTree, int>> velFrom; double velStart = 0; bool velHeld = false;
    UI::FlatButton snapBtn { "Snap" }, quantBtn { "Quantize" }, scaleBtn { "Scale" }, velBtn { "Velocity" }, closeBtn { String (juce::CharPointer_UTF8 ("\xc3\x97")) };

    static constexpr int toolbarH = 36, keyW = 64, velH = 80, sideW = 196, rulerH = 22;
    int noteH = 14, scrollY = 60 * 14;
    double pxPerBeat = 80.0, startBeat = 0.0;
    double lastLength = 0.25;
    int lastVelocity = jlimit (1, 127, (int) Prefs::number ("pr.velocity"));
    Rectangle<int> keys, grid, velArea, side, rulerArea;
    Array<juce::ValueTree> selected;
    std::optional<Rectangle<int>> lasso;
    Point<int> dragStart;
    int heldKey = -1, lastPreviewDelta = 0;
    int maSpecial = 0;          // (307) a new mouse action for this click / drag (MouseActions::Special)
    String maPlace;
    double lastPlayBeat = -1;

    enum class DragMode { none, move, resize, erase, lasso, velocity };
    struct Orig { juce::ValueTree state; double start, length; int pitch; };
    struct Drag { DragMode mode = DragMode::none; juce::ValueTree anchor; Array<Orig> orig; } drag;

    te::Edit& edit() { return project.getEdit(); }
    te::AudioTrack* audioTrack() { return clip ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr; }

    // ---- coordinates (x axis = edit beats, notes stored in clip content beats)
    double clipStartBeat() const { return clip->edit.tempoSequence.toBeats (clip->getPosition().getStart()).inBeats(); }
    double clipEndBeat() const   { return clip->edit.tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats(); }
    double contentToEditOffset() const
    {
        // edit beat = content beat + offset (constant within a clip)
        auto t0 = clip->getTimeOfContentBeat (BeatPosition());
        return clip->edit.tempoSequence.toBeats (t0).inBeats();
    }
    BeatPosition toContent (double editBeat) const { return BeatPosition::fromBeats (jmax (0.0, editBeat - contentToEditOffset())); }
    double toContentDelta (double editBeat) const  { return editBeat - contentToEditOffset(); }
    double fromContent (double contentBeat) const  { return contentBeat + contentToEditOffset(); }

    float beatToX (double b) const  { return (float) (grid.getX() + (b - startBeat) * pxPerBeat); }
    double xToBeat (int x) const    { return startBeat + (x - grid.getX()) / pxPerBeat; }
    int noteToY (int n) const       { return grid.getY() + (127 - n) * noteH - scrollY; }
    int yToNote (int y) const       { return jlimit (0, 127, 127 - (y - grid.getY() + scrollY) / noteH); }

    double gridBeats() const
    {
        switch (gridBox.getSelectedId())
        {
            case 1: return 1.0;  case 2: return 0.5; case 3: return 0.25; case 4: return 0.125;
            case 5: return 1.0 / 3.0; case 6: return 1.0 / 6.0; case 7: return 4.0;
        }
        return 0.25;
    }

    double snap (double editBeat, bool floorIt) const
    {
        if (! snapBtn.getToggleState()) return editBeat;
        auto gb = gridBeats();
        return floorIt ? std::floor (editBeat / gb + 1e-6) * gb : std::round (editBeat / gb) * gb;
    }

    te::MidiNote* noteFor (const juce::ValueTree& v) const
    {
        if (clip == nullptr || ! v.isValid()) return nullptr;
        for (auto n : clip->getSequence().getNotes()) if (n->state == v) return n;
        return nullptr;
    }

    Rectangle<float> noteRect (const te::MidiNote& n) const
    {
        auto s = fromContent (n.getStartBeat().inBeats());
        auto x = beatToX (s);
        auto w = (float) (n.getLengthBeats().inBeats() * pxPerBeat);
        return { x, (float) noteToY (n.getNoteNumber()), jmax (3.0f, w), (float) noteH };
    }

    te::MidiNote* noteAt (Point<float> p) const
    {
        if (clip == nullptr) return nullptr;
        auto& notes = clip->getSequence().getNotes();
        for (int i = notes.size(); --i >= 0;)
            if (noteRect (*notes[i]).contains (p)) return notes[i];
        return nullptr;
    }

    // Finder-style selecting of notes (290): the notes in time order (then pitch); the anchor (last plain / Cmd click),
    // the cursor (where Shift + click / Shift + Left / Right got to), and what else was selected when the anchor was set
    juce::ValueTree noteAnchor, noteCursor;
    Array<juce::ValueTree> noteBase;
    Array<te::MidiNote*> notesInOrder() const
    {
        Array<te::MidiNote*> v;
        for (auto n : clip->getSequence().getNotes()) v.add (n);
        std::stable_sort (v.begin(), v.end(), [] (te::MidiNote* a, te::MidiNote* b)
                          { return a->getStartBeat() != b->getStartBeat() ? a->getStartBeat() < b->getStartBeat() : a->getNoteNumber() < b->getNoteNumber(); });
        return v;
    }
    void setNoteAnchor (const juce::ValueTree& n, bool keepOthers)
    {
        noteAnchor = noteCursor = n;
        noteBase.clear();
        if (keepOthers) for (auto& s : selected) if (s != n) noteBase.add (s);
    }
    void applyNoteRange()
    {
        auto order = notesInOrder();
        int ia = -1, ic = -1;
        for (int i = 0; i < order.size(); ++i) { if (order[i]->state == noteAnchor) ia = i; if (order[i]->state == noteCursor) ic = i; }
        selected.clear();
        for (auto& b : noteBase) if (noteFor (b) != nullptr) selected.addIfNotAlreadyThere (b);
        if (ia >= 0 && ic >= 0) for (int i = jmin (ia, ic); i <= jmax (ia, ic); ++i) selected.addIfNotAlreadyThere (order[i]->state);
        else if (ia >= 0) selected.addIfNotAlreadyThere (noteAnchor);
    }
    // Shift + Left / Right: the cursor to the note before / after, the selection the anchor .. the cursor
    void extendNotes (int dir)
    {
        auto order = notesInOrder();
        if (order.isEmpty()) return;
        int ic = -1;
        for (int i = 0; i < order.size(); ++i) if (order[i]->state == noteCursor && selected.contains (noteCursor)) ic = i;
        if (ic < 0)
        {
            // no cursor: the edge of the selection in that direction, or (nothing selected) the first / last note
            for (int i = 0; i < order.size(); ++i) if (selected.contains (order[i]->state)) { if (ic < 0 || dir > 0) ic = i; if (dir < 0) break; }
            if (ic < 0) { auto& n = order[dir > 0 ? 0 : order.size() - 1]->state; selected.clear(); selected.add (n); setNoteAnchor (n, false); return; }
            if (noteFor (noteAnchor) == nullptr || ! selected.contains (noteAnchor)) setNoteAnchor (order[ic]->state, false);
            noteCursor = order[ic]->state;
        }
        const int next = ic + dir;
        if (! isPositiveAndBelow (next, order.size())) return;
        noteCursor = order[next]->state;
        applyNoteRange();
    }

    Array<juce::ValueTree> selectionOrAll() const
    {
        if (! selected.isEmpty()) return selected;
        Array<juce::ValueTree> all;
        for (auto n : clip->getSequence().getNotes()) all.add (n->state);
        return all;
    }

    void deleteNote (te::MidiNote& n)
    {
        selected.removeFirstMatchingValue (n.state);
        clip->getSequence().removeNote (n, &edit().getUndoManager());
        repaint();
    }

    void preview (int note)
    {
        if (! Prefs::flag ("pr.hear")) return;
        if (auto t = audioTrack())
            t->playGuideNote (note, te::MidiChannel (1), lastVelocity, true, true, true);
    }

    void quantize()
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Quantize");
        auto gb = gridBeats();
        auto off = contentToEditOffset();
        for (auto& s : selectionOrAll())
            if (auto* n = noteFor (s))
            {
                const double at = n->getStartBeat().inBeats() + off;
                double to;
                if (swing.getValue() <= 50.0) to = std::round (at / gb) * gb;
                else
                {
                    // pairs of steps: the second one comes at the swing's share of the pair
                    const double pair = 2.0 * gb, base = std::floor (at / pair) * pair;
                    to = base;
                    for (double c : { base + pair * swing.getValue() / 100.0, base + pair }) if (std::abs (c - at) < std::abs (to - at)) to = c;
                }
                auto start = at + (to - at) * strength.getValue() / 100.0 - off;
                n->setStartAndLength (BeatPosition::fromBeats (jmax (0.0, start)), n->getLengthBeats(), &um);
            }
        repaint();
    }

    // every note onto the nearest one of the project key's scale
    void quantizeToScale()
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Scale quantize");
        for (auto& s : selectionOrAll())
            if (auto* n = noteFor (s); n != nullptr && ! inScale (n->getNoteNumber()))
                for (int d = 1; d < 7; ++d)
                {
                    if (n->getNoteNumber() - d >= 0 && inScale (n->getNoteNumber() - d)) { n->setNoteNumber (n->getNoteNumber() - d, &um); break; }
                    if (n->getNoteNumber() + d < 128 && inScale (n->getNoteNumber() + d)) { n->setNoteNumber (n->getNoteNumber() + d, &um); break; }
                }
        repaint();
    }

    // Arpeggiator: every chord (notes starting together) becomes a run of single notes
    void arpeggiate (int pattern, double rate, int octaves)
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Arpeggiate");
        auto& seq = clip->getSequence();
        // group by start
        std::map<int64, Array<te::MidiNote*>> chords;
        for (auto& v : selectionOrAll())
            if (auto* n = noteFor (v)) chords[(int64) std::llround (n->getStartBeat().inBeats() * 960.0)].add (n);
        Random rnd (1234);
        int made = 0;
        for (auto& [key, notes] : chords)
        {
            if (notes.size() < 2) continue;
            double start = notes[0]->getStartBeat().inBeats(), len = 0;
            int vel = 0;
            Array<int> pitches;
            for (auto* n : notes) { len = jmax (len, n->getLengthBeats().inBeats()); vel = jmax (vel, n->getVelocity()); pitches.addIfNotAlreadyThere (n->getNoteNumber()); }
            pitches.sort();
            Array<int> up;
            for (int o = 0; o < octaves; ++o) for (auto p : pitches) if (p + 12 * o < 128) up.add (p + 12 * o);
            Array<int> seqP;
            if (pattern == 0) seqP = up;
            else if (pattern == 1) { for (int i = up.size(); --i >= 0;) seqP.add (up[i]); }
            else { seqP = up; for (int i = up.size() - 2; i > 0; --i) seqP.add (up[i]); }      // up-down
            for (auto* n : notes) seq.removeNote (*n, &um);
            int i = 0;
            for (double b = 0; b < len - 1.0e-6; b += rate, ++i)
            {
                auto p = pattern == 3 ? up[rnd.nextInt (up.size())] : seqP[i % seqP.size()];
                seq.addNote (p, BeatPosition::fromBeats (start + b), BeatDuration::fromBeats (jmin (rate * 0.9, len - b)), vel, 0, &um);
                ++made;
            }
        }
        selected.clear();
        repaint();
    }

    void showArpMenu()
    {
        PopupMenu m;
        const char* pats[] = { "Up", "Down", "Up / Down", "Random" };
        const std::pair<const char*, double> rates[] = { { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/16 triplet", 1.0 / 6.0 }, { "1/32", 0.125 } };
        for (int p = 0; p < 4; ++p)
        {
            PopupMenu sub;
            for (auto& [rn, rv] : rates)
                for (int oct : { 1, 2 })
                    sub.addItem (String (rn) + (oct > 1 ? "  (2 octaves)" : ""), [this, p, rv = rv, oct] { arpeggiate (p, rv, oct); });
            m.addSubMenu (pats[p], sub);
        }
        m.addSeparator();
        m.addItem ("Works on the selected chords (or all of them)", false, false, [] {});
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&arpBtn));
    }

    void velocityDrag (const MouseEvent& e)
    {
        drag.mode = DragMode::velocity;
        auto& um = edit().getUndoManager();
        auto v = jlimit (1, 127, roundToInt (127.0 * (velArea.getBottom() - 4 - e.y) / (velArea.getHeight() - 10)));
        lastVelocity = v;
        auto useSel = ! selected.isEmpty();
        for (auto n : clip->getSequence().getNotes())
        {
            auto r = noteRect (*n);
            if (std::abs (r.getX() - (float) e.x) <= 5.0f && (! useSel || selected.contains (n->state)))
                n->setVelocity (v, &um);
        }
        repaint();
    }

    // ---- chords
    static StringArray chordNames() { return { "No chord", "Major", "Minor", "7", "maj7", "m7", "sus2", "sus4", "dim", "aug", "Power (5)", "Octave" }; }
    Array<int> chordIntervals() const
    {
        switch (chordBox.getSelectedId())
        {
            case 2: return { 0, 4, 7 };      case 3: return { 0, 3, 7 };      case 4: return { 0, 4, 7, 10 };
            case 5: return { 0, 4, 7, 11 };  case 6: return { 0, 3, 7, 10 };  case 7: return { 0, 2, 7 };
            case 8: return { 0, 5, 7 };      case 9: return { 0, 3, 6 };      case 10: return { 0, 4, 8 };
            case 11: return { 0, 7, 12 };    case 12: return { 0, 12 };
        }
        return { 0 };
    }

    // ---- scale (from the project key in the LCD, e.g. "Cm")
    bool inScale (int note) const
    {
        auto key = project.getEdit().state.getProperty ("maxKey", "Cm").toString();
        // (both spellings: "Eb" was not found before, and every flat key was read as C)
        const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const char* flats[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        int root = 0;
        auto minor = key.endsWith ("m");
        auto base = minor ? key.dropLastCharacters (1) : key;
        for (int i = 0; i < 12; ++i) if (base == names[i] || base == flats[i]) root = i;
        static const int maj[] = { 0, 2, 4, 5, 7, 9, 11 }, minr[] = { 0, 2, 3, 5, 7, 8, 10 };
        auto d = ((note - root) % 12 + 12) % 12;
        for (int i = 0; i < 7; ++i) if ((minor ? minr[i] : maj[i]) == d) return true;
        return false;
    }

    // a note's name spelled the way the project key spells it (Cm, F, Bb ...: flats; G, D, Em ...: sharps)
    String noteLabel (int n) const
    {
        auto key = project.getEdit().state.getProperty ("maxKey", "Cm").toString();
        static const StringArray flatKeys { "F", "Bb", "Eb", "Ab", "Db", "Gb", "Dm", "Gm", "Cm", "Fm", "Bbm", "Ebm", "Abm" };
        const char* sharps[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const char* flats[]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        return String ((flatKeys.contains (key) ? flats : sharps)[n % 12]) + String (n / 12 - 5 + Prefs::middleC());
    }

    static bool isBlack (int n) { auto k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }

    // scale lock: the nearest note of the scale (prefers the one in the drag direction)
    int lockToScale (int note, int dir = 0) const
    {
        if (! lockBtn.getToggleState() || inScale (note)) return jlimit (0, 127, note);
        for (int d = 1; d < 7; ++d)
        {
            auto a = note + (dir < 0 ? -d : d), b = note + (dir < 0 ? d : -d);
            if (isPositiveAndBelow (a, 128) && inScale (a)) return a;
            if (isPositiveAndBelow (b, 128) && inScale (b)) return b;
        }
        return jlimit (0, 127, note);
    }

    // ---- painting
    void paintGrid (Graphics& g)
    {
        auto& c = P();
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (grid);
        auto light = ThemeManager::get().isLogicTheme();
        for (int n = 0; n < 128; ++n)
        {
            auto y = noteToY (n);
            if (y > grid.getBottom() || y + noteH < grid.getY()) continue;
            auto row = light ? (isBlack (n) ? Colour (0xff1d1d1d) : Colour (0xff262626)) : (isBlack (n) ? Colour (0xff0f0f0f) : Colour (0xff202020));
            if (scaleBtn.getToggleState() && ! inScale (n)) row = row.darker (light ? 0.12f : 0.25f);
            g.setColour (row); g.fillRect (grid.getX(), y, grid.getWidth(), noteH);
            g.setColour (Colours::white.withAlpha (n % 12 == 0 ? 0.13f : 0.02f));
            g.fillRect (grid.getX(), y + noteH - 1, grid.getWidth(), 1);
        }

        // outside-clip shading
        auto cs = beatToX (clipStartBeat()), ce = beatToX (clipEndBeat());
        g.setColour (Colours::black.withAlpha (0.28f));
        g.fillRect (Rectangle<float> ((float) grid.getX(), (float) grid.getY(), jmax (0.0f, cs - grid.getX()), (float) grid.getHeight()));
        g.fillRect (Rectangle<float> (ce, (float) grid.getY(), jmax (0.0f, (float) grid.getRight() - ce), (float) grid.getHeight()));

        auto gb = gridBeats();
        auto b0 = std::floor (startBeat / gb) * gb;
        for (double b = b0; beatToX (b) < grid.getRight(); b += gb)
        {
            auto x = PlayheadLook::snap (g, beatToX (b));
            auto isBar = std::fmod (b + 1e-6, 4.0) < 1e-4;
            auto isBeat = std::fmod (b + 1e-6, 1.0) < 1e-4;
            g.setColour (Colours::white.withAlpha (isBar ? 0.18f : isBeat ? 0.12f : 0.07f));
            g.fillRect (x, (float) grid.getY(), 1.0f, (float) grid.getHeight());
        }

        // chord track guide: chord tones tinted under each chord, its name along the top
        if (auto cl = Chords::list (edit(), false); cl.isValid())
            for (auto ch : cl)
            {
                auto b = (double) ch[Chords::beatID], len = (double) ch[Chords::lenID];
                auto x1 = beatToX (b), x2 = beatToX (b + len);
                if (x2 < grid.getX() || x1 > grid.getRight()) continue;
                auto name = ch[Chords::nameID].toString();
                auto notes = Chords::notesOf (name);
                auto col = name.endsWith ("m") ? Colour (0xff7a8cff) : Colour (0xff6fd3a8);
                for (int n = 0; n < 128; ++n)
                {
                    auto pc = n % 12;
                    bool tone = false, root = false;
                    for (int i = 0; i < notes.size(); ++i)
                        if ((notes[i] % 12 + 12) % 12 == pc) { tone = true; root = root || i == 0; }
                    if (! tone) continue;
                    auto y = noteToY (n);
                    if (y > grid.getBottom() || y + noteH < grid.getY()) continue;
                    g.setColour (col.withAlpha (root ? 0.16f : 0.09f));
                    g.fillRect (Rectangle<float> (x1, (float) y, x2 - x1, (float) noteH - 1.0f));
                }
                auto label = Rectangle<float> (x1 + 2.0f, (float) grid.getY() + 2.0f, jmin (x2 - x1 - 4.0f, 70.0f), 15.0f);
                if (label.getWidth() > 14.0f)
                {
                    g.setColour (col.withAlpha (0.85f)); g.fillRoundedRectangle (label, 3.0f);
                    g.setColour (Colour (0xff141414)); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                    g.drawText (name, label.reduced (4.0f, 0.0f), Justification::centredLeft, true);
                }
            }

        // playhead
        auto& tc = edit().getTransport();
        auto pb = edit().tempoSequence.toBeats (tc.getPosition()).inBeats();
        auto px = beatToX (pb);
        PlayheadLook::line (g, px, (float) grid.getY(), (float) grid.getHeight());
    }

    // the bars and beats above the grid
    void paintRuler (Graphics& g)
    {
        auto& c = P();
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (rulerArea);
        g.setColour (c.bg2); g.fillRect (rulerArea);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (rulerArea.getX(), rulerArea.getBottom() - 1, rulerArea.getWidth(), 1);
        const bool beats = pxPerBeat > 46;
        g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        const float playX = beatToX (edit().tempoSequence.toBeats (edit().getTransport().getPosition()).inBeats());
        for (int b = (int) std::floor (startBeat); beatToX (b) < rulerArea.getRight(); ++b)
        {
            const bool bar = b % 4 == 0;
            const float x = PlayheadLook::snap (g, beatToX (b));
            g.setColour (Colours::white.withAlpha (bar ? 0.35f : 0.15f));
            g.fillRect (x, (float) (bar ? rulerArea.getY() : rulerArea.getBottom() - 7), 1.0f, (float) rulerArea.getHeight());
            if (! bar && ! beats) continue;
            g.setColour (bar ? c.text : c.text3);
            g.drawText (bar ? String (b / 4 + 1) : String (b / 4 + 1) + "." + String (b % 4 + 1), (int) x + (playX > x - 5.0f && playX < x + 9.0f ? jmax (5, (int) (playX - x) + 11) : 5), rulerArea.getY(), 44, rulerArea.getHeight() - 2, Justification::centredLeft);
        }
        PlayheadLook::handle (g, playX + 0.5f, (float) rulerArea.getBottom());
    }

    void paintSide (Graphics& g)
    {
        auto& c = P();
        g.setColour (c.sidePanel); g.fillRect (side);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (side.getRight() - 1, side.getY(), 1, side.getHeight());
        auto label = [&] (const String& t, const String& v, int y, bool head)
        {
            if (y + 16 > side.getBottom()) return;
            auto r = Rectangle<int> (side.getX() + 14, y, side.getWidth() - 28, 16);
            g.setColour (head ? c.text : c.text2); g.setFont (FontOptions (UI::fs (head ? 12.0f : 11.0f), head ? Font::bold : Font::plain));
            g.drawText (t, r, Justification::centredLeft);
            g.setColour (c.text); g.drawText (v, r, Justification::centredRight);
        };
        auto rule = [&] (int y) { if (y < side.getBottom()) { g.setColour (Colours::white.withAlpha (0.07f)); g.fillRect (side.getX() + 12, y, side.getWidth() - 24, 1); } };
        label ("Time quantize", {}, side.getY() + 9, true);
        label ("Strength", String ((int) strength.getValue()) + " %", strength.getY() - 17, false);
        label ("Swing", String ((int) swing.getValue()) + " %", swing.getY() - 17, false);
        rule (lockBtn.getY() - 27);
        label ("Scale", project.getEdit().state.getProperty ("maxKey", "Cm").toString(), lockBtn.getY() - 20, true);
        rule (velSlider.getY() - 28);
        label ("Velocity", String ((int) velSlider.getValue()), velSlider.getY() - 20, true);
        if (const int y = velSlider.getBottom() + 8; Prefs::flag ("prVelColours") && y + 24 < side.getBottom())
        {
            // what the colours mean
            const float x0 = (float) side.getX() + 14.0f, w = (float) side.getWidth() - 28.0f;
            for (int i = 0; i < (int) w; ++i) { g.setColour (velocityColour (1 + (int) (126.0f * (float) i / w))); g.fillRect (x0 + (float) i, (float) y, 1.0f, 5.0f); }
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText ("quiet", (int) x0, y + 8, 60, 12, Justification::centredLeft); g.drawText ("loud", (int) (x0 + w) - 60, y + 8, 60, 12, Justification::centredRight);
        }
    }

    // a note's colour by how hard it is played: quiet = blue, then teal, green, olive, brown, the loudest red
    // (user 2026-12-22 08:04 / 13:11 "as in Logic": measured there from notes of velocity 16, 32 ... 112, 127)
    static Colour velocityColour (int v)
    {
        static const std::pair<int, uint32> stops[] = { { 16, 0xff3a57a6 }, { 32, 0xff3c57a9 }, { 48, 0xff3c95ad }, { 64, 0xff43b290 }, { 80, 0xff67b242 }, { 96, 0xffa89226 }, { 112, 0xffab5832 }, { 127, 0xffff2e24 } };
        for (int i = 1; i < 8; ++i)
            if (v <= stops[i].first)
                return Colour (stops[i - 1].second).interpolatedWith (Colour (stops[i].second), jlimit (0.0f, 1.0f, (float) (v - stops[i - 1].first) / (float) (stops[i].first - stops[i - 1].first)));
        return Colour (stops[7].second);
    }

    // the other MIDI clips' notes in the visible range, greyed (FL-style ghost notes)
    void paintGhosts (Graphics& g)
    {
        if (! ghostBtn.getToggleState()) return;
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (grid);
        auto& ts = edit().tempoSequence;
        auto visEnd = xToBeat (grid.getRight());
        for (auto t : te::getAudioTracks (edit()))
            for (auto c : t->getClips())
            {
                auto mc = dynamic_cast<te::MidiClip*> (c);
                if (mc == nullptr || mc == clip.get()) continue;
                auto cs = ts.toBeats (mc->getPosition().getStart()).inBeats(), ce = ts.toBeats (mc->getPosition().getEnd()).inBeats();
                if (ce < startBeat || cs > visEnd) continue;
                auto off = cs - mc->getOffsetInBeats().inBeats();
                auto col = mc->getTrack() != nullptr ? mc->getTrack()->getColour() : P().text3;
                for (auto n : mc->getSequence().getNotes())
                {
                    auto s = n->getStartBeat().inBeats() + off, e = s + n->getLengthBeats().inBeats();
                    if (e < cs || s > ce) continue;
                    s = jmax (s, cs); e = jmin (e, ce);
                    auto y = (float) noteToY (n->getNoteNumber());
                    auto r = Rectangle<float> (beatToX (s), y + 2.0f, jmax (2.0f, beatToX (e) - beatToX (s)), (float) noteH - 4.0f);
                    g.setColour (col.withSaturation (0.15f).withAlpha (0.28f));
                    g.fillRoundedRectangle (r, 2.0f);
                    g.setColour (col.withAlpha (0.35f));
                    g.drawRoundedRectangle (UI::crisp (r, 0.8f), 2.0f, 0.8f);
                }
            }
    }

    void paintNotes (Graphics& g)
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (grid);
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : P().accent;
        if (col.isTransparent()) col = P().accent;
        auto& tc = edit().getTransport();
        auto playBeat = edit().tempoSequence.toBeats (tc.getPosition()).inBeats();
        const bool velColours = Prefs::flag ("prVelColours");
        for (auto n : clip->getSequence().getNotes())
        {
            auto r = noteRect (*n).reduced (0.0f, 1.0f);
            if (! r.intersects (grid.toFloat())) continue;
            auto sel = selected.contains (n->state);
            auto vel = n->getVelocity() / 127.0f;
            auto s = fromContent (n->getStartBeat().inBeats()), e = s + n->getLengthBeats().inBeats();
            auto playing = tc.isPlaying() && playBeat >= s && playBeat < e;
            auto body = velColours ? velocityColour (n->getVelocity()) : col.withMultipliedSaturation (0.55f + 0.45f * vel).withMultipliedBrightness (0.7f + 0.3f * vel);
            if (sel) body = body.brighter (0.35f);
            if (playing) body = body.brighter (0.5f);
            g.setColour (body);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (sel ? Colours::white : body.darker (0.5f));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, sel ? 1.6f : 1.0f);
            // a line inside as long as the velocity
            if (r.getWidth() > 14 && noteH >= 9)
            {
                // (after the note's name, in the middle: it ran through the letters)
                const float from = r.getWidth() > 26 && noteH >= 11 ? 28.0f : 3.0f, room = r.getWidth() - from - 4.0f;
                g.setColour (Colours::black.withAlpha (0.38f));
                if (room > 2.0f) g.fillRect (r.getX() + from, PlayheadLook::snap (g, r.getCentreY() - 0.5f), room * vel, 1.0f);
            }
            if (r.getWidth() > 26 && noteH >= 11)
            {
                g.setColour (body.getPerceivedBrightness() > 0.55f ? Colour (0xcc000000) : Colour (0xddffffff));
                g.setFont (FontOptions ((float) jmin (11, noteH - 3)));
                g.drawText (noteLabel (n->getNoteNumber()), r.reduced (4.0f, 0.0f), Justification::centredLeft, false);
            }
        }
    }

    void paintKeys (Graphics& g)
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (keys);
        g.fillAll (Colour (0xffd4d4d4));
        for (int n = 0; n < 128; ++n)
        {
            auto y = noteToY (n);
            if (y > keys.getBottom() || y + noteH < keys.getY()) continue;
            auto r = Rectangle<int> (keys.getX(), y, keys.getWidth(), noteH);
            bool held = n == heldKey;
            if (isBlack (n))
            {
                g.setColour (held ? P().accent : Colour (0xff1d1d1d));
                g.fillRect (r.withWidth (keys.getWidth() * 62 / 100));
            }
            else
            {
                g.setColour (held ? P().accent.withAlpha (0.6f) : Colour (0xffd8d8d8));
                g.fillRect (r.withTrimmedRight (1));
                g.setColour (Colour (0xff9c9c9c)); g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);
            }
            if (n % 12 == 0)
            {
                g.setColour (Colour (0xff555555)); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                if (r.getY() >= keys.getY() - 2) g.drawText ("C" + String (n / 12 - 5 + Prefs::middleC()), r.withTrimmedRight (4), Justification::centredRight);
            }
        }
        g.setColour (P().line); g.fillRect (keys.getRight() - 1, keys.getY(), 1, keys.getHeight());
    }

    void paintVelocity (Graphics& g)
    {
        auto& c = P();
        g.setColour (c.bg0); g.fillRect (velArea);
        g.setColour (c.line); g.fillRect (velArea.getX(), velArea.getY(), velArea.getWidth(), 1);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        g.drawText ("Velocity", velArea.withX (keys.getX() + 6).withWidth (keyW - 8).withHeight (16), Justification::centredLeft);
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (velArea.withLeft (grid.getX()));
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : c.accent;
        const bool velColours = Prefs::flag ("prVelColours");
        for (auto n : clip->getSequence().getNotes())
        {
            auto x = noteRect (*n).getX();
            auto h = (velArea.getHeight() - 10) * n->getVelocity() / 127.0f;
            auto sel = selected.contains (n->state);
            g.setColour (sel ? Colours::white : velColours ? velocityColour (n->getVelocity()) : col);
            g.fillRect (x, velArea.getBottom() - 4 - h, 2.0f, h);
            g.fillEllipse (x - 3.0f, velArea.getBottom() - 4 - h - 3.0f, 7.0f, 7.0f);
        }
    }

    //==============================================================================
    void timerCallback() override
    {
        if (clip == nullptr || ! isShowing()) return;
        if (! velHeld)
        {
            // the slider shows the selection's velocity (its mean)
            int sum = 0, n = 0; for (auto& v : selected) { sum += (int) v[te::IDs::v]; ++n; }
            const int shown = n > 0 ? roundToInt ((double) sum / n) : lastVelocity;
            if (shown != (int) velSlider.getValue()) { velSlider.setValue (jlimit (1, 127, shown), dontSendNotification); repaint (side); }
        }
        auto& tc = edit().getTransport();
        if (tc.isPlaying())
        {
            auto pb = edit().tempoSequence.toBeats (tc.getPosition()).inBeats();
            // follow playhead page-wise
            // (2026-12-26, control-7) as in the arrange: only with Follow on, not while the mouse holds something, and not when the user has scrolled away
            const bool out = beatToX (pb) > grid.getRight() - 20 || beatToX (pb) < grid.getX();
            if (! out) followHeld = false;
            if (out && ! followHeld && Prefs::flag ("view.follow") && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
                startBeat = jmax (0.0, pb - 0.5);
            repaint (grid.withTrimmedLeft (-1)); repaint (rulerArea);
            lastPlayBeat = pb;
        }
        else if (lastPlayBeat >= 0) { lastPlayBeat = -1; followHeld = false; repaint(); }
    }

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override        { repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
};
