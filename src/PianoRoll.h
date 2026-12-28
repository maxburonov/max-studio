#pragma once
#include "Project.h"
#include "MouseActions.h"
#include <unordered_set>
#include <set>
using tracktion::core::BeatPosition;
using tracktion::core::BeatDuration;

//==============================================================================
// The piano roll (user 2026-12-27, design/piano_roll_v3.png): two tools, the other one while Cmd is held.
//  arrow : drag on empty = select (Shift: added) · double-click = a note
//  pencil: click = a note of the chosen length, drag = its length drawn · Option + drag = a note on every grid step
//  a note: drag = move, either edge = length, Option = copy, double-click = delete; Shift during a drag = off the grid
//  the chosen notes carry a bar (-12 -1 +1 +12, length, velocity) and a grip at their right: dragged, it repeats them
//  above the grid: the whole clip small (drag = scroll, its edges = zoom), bars, the chords (double-click = the chord's notes)
//  the lane below: velocity, or pedal / mod wheel / pitch bend / pressure (click its name to choose)
//  keys: Up / Down (Shift = octave; Option = a semitone whatever the scale, Option + Shift = octave) · Left / Right nudge · 1 - 6 length
//        Z fit · Q quantize · Cmd+D duplicate · Backspace delete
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
        for (auto* c : std::initializer_list<Component*> { &title, &toolSeg, &lengthSeg, &chordBox, &quantMenuB, &scaleMenuB, &rowsSeg, &fitB, &moreB, &closeBtn }) addAndMakeVisible (c);
        addChildComponent (noteBar);
        noteBar.addAndMakeVisible (velSlider);
        for (int i = 0; i < 128; ++i) { rows.push_back (127 - i); rowOf[(size_t) (127 - i)] = i; }
        toolSeg.icons = true; toolSeg.labels = { "Arrow", "Pencil" };
        toolSeg.isOn = [this] (int i) { return i == (pencilNow ? 1 : 0); };
        toolSeg.onClick = [this] (int i) { tool = i; Settings::get().setValue ("pr.tool", tool); refreshHover(); repaint(); };
        toolSeg.setTooltip ("Arrow: select and move. Pencil: draw. Hold Cmd for the other one");
        lengthSeg.labels = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", String (juce::CharPointer_UTF8 ("\xe2\x80\xa2")), "3" };
        lengthSeg.isOn = [this] (int i) { const auto l = lengthShown(); return i < 6 ? i == l.step : i == 6 ? l.dot : l.triplet; };
        lengthSeg.onClick = [this] (int i) { chooseLength (i); };
        lengthSeg.setTooltip ("The length of the next note, and of the chosen notes (keys 1 - 6); the dot: half as long again; 3: a triplet");
        rowsSeg.labels = { "All", "Scale", "Used" };
        rowsSeg.isOn = [this] (int i) { return i == rowsMode; };
        rowsSeg.onClick = [this] (int i) { setRowsMode (i); };
        rowsSeg.setTooltip ("Which rows are shown: all, those of the project key's scale, or only those with notes");
        for (auto* b : { &quantMenuB, &scaleMenuB, &fitB, &moreB }) { b->setWantsKeyboardFocus (false); b->setMouseClickGrabsKeyboardFocus (false); }
        quantMenuB.onClick = [this] { showQuantizeMenu(); }; quantMenuB.setTooltip ("The grid, Quantize (Q) with its strength and swing");
        scaleMenuB.onClick = [this] { showScaleMenu(); };    scaleMenuB.setTooltip ("The project key and what it does here");
        fitB.onClick = [this] { fitView (! selected.isEmpty()); }; fitB.setTooltip ("Z: the chosen notes, or the whole clip, fill the window");
        moreB.onClick = [this] { showMoreMenu(); };
        noteBar.make (*this);
        // (strength and swing are chosen in the Quantize menu since 2026-12-27; the velocity is in the bar over the notes)
        for (auto* s : { &strength, &swing, &velSlider })
        {
            s->setSliderStyle (Slider::LinearHorizontal); s->setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            s->onValueChange = [this] { repaint(); };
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
            edit().getUndoManager().beginNewTransaction ("Velocity"); touched();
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
        ghostBtn.setClickingTogglesState (true); ghostBtn.setToggleState (Settings::get().getBoolValue ("prGhost", true), dontSendNotification);
        ghostBtn.setTooltip ("Ghost notes: the notes of the other MIDI clips, greyed, to play along with");
        ghostBtn.onClick = [this] { Prefs::S().set ("prGhost", ghostBtn.getToggleState()); repaint(); };
        lockBtn.setClickingTogglesState (true); lockBtn.setToggleState (Settings::get().getBoolValue ("prScaleLock", false), dontSendNotification);
        lockBtn.setTooltip ("Scale lock: new and moved notes always land on the project key's scale");
        lockBtn.onClick = [this] { Prefs::S().set ("prScaleLock", lockBtn.getToggleState()); };

        title.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        title.setColour (Label::textColourId, P().text);

        gridBox.addItemList ({ "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T", "Bar" }, 1);
        // (2026-12-26, midi-45) grid, snap, strength and swing are kept for the next start
        gridBox.setSelectedId (jlimit (1, 7, Settings::get().getIntValue ("pr.grid", 3)), dontSendNotification);
        gridBox.onChange = [this] { Settings::get().setValue ("pr.grid", gridBox.getSelectedId()); repaint(); };
        strength.setValue (Settings::get().getDoubleValue ("pr.strength", 100.0), dontSendNotification);
        swing.setValue (Settings::get().getDoubleValue ("pr.swing", 50.0), dontSendNotification);
        strength.onValueChange = [this] { Settings::get().setValue ("pr.strength", strength.getValue()); };
        swing.onValueChange = [this] { Settings::get().setValue ("pr.swing", swing.getValue()); };
        // (midi-31) a list that keeps the keyboard ate the arrow keys: the grid changed instead of the notes
        gridBox.setWantsKeyboardFocus (false); chordBox.setWantsKeyboardFocus (false);

        // (2026-12-26, design-4) lit in the theme's grey for "on" (FlatButton's own), which follows a theme change
        snapBtn.setClickingTogglesState (true); snapBtn.setToggleState (Settings::get().getBoolValue ("pr.snap", true), dontSendNotification);
        snapBtn.onClick = [this] { Settings::get().setValue ("pr.snap", snapBtn.getToggleState()); };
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
    std::function<void (const String&)> onStatus;      // a line for the status bar
    std::function<void()> onKeyMenu;                   // the project key is chosen

    int numSelectedNotes() const { return selected.size(); }        // (tests)
    void setClip (te::MidiClip* c)
    {
        // (2026-11-13 crash report 01:41:15: Piano Roll on a selected MIDI clip that was no longer on a track -
        // getTrack() was null) a clip without a track is not opened
        if (c != nullptr && c->getTrack() == nullptr) c = nullptr;
        if (clipState.isValid()) clipState.removeListener (this);
        clip = c;
        selected.clear();
        drag = {}; lasso.reset(); followHeld = false;
        if (clip != nullptr)
        {
            clipState = clip->state;
            clipState.addListener (this);
            updateTitle();
            buildRows (true);
            fitPending = true; fitNow();             // (2026-12-27) opened with its notes in the window
        }
        else { clipState = {}; title.setText ({}, dontSendNotification); }
        updateBar();
        repaint();
    }
    void updateTitle()
    {
        if (clip != nullptr && clip->getTrack() != nullptr)
            title.setText (clip->getName() + String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + clip->getTrack()->getName(), dontSendNotification);
    }

    te::MidiClip* getClip() const { return clip.get(); }

    //==============================================================================
    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (toolbarH).reduced (8, 4);
        closeBtn.setBounds (bar.removeFromRight (26)); bar.removeFromRight (6);
        moreB.setBounds (bar.removeFromRight (30)); bar.removeFromRight (6);
        // what does not fit gives way, the least needed first (all of it is in the last menu too)
        int need = 60 + 6 + 68 + 6 + 262;
        auto fits = [&] (Component& c, int w) { const bool ok = need + w + 6 <= bar.getWidth(); c.setVisible (ok); if (ok) need += w + 6; return ok; };
        const bool q = fits (quantMenuB, 118), sc = fits (scaleMenuB, 104), ch = fits (chordBox, 104), fi = fits (fitB, 46), ro = fits (rowsSeg, 150);
        if (fi) { fitB.setBounds (bar.removeFromRight (46)); bar.removeFromRight (6); }
        if (ro) { rowsSeg.setBounds (bar.removeFromRight (150)); bar.removeFromRight (6); }
        title.setBounds (bar.removeFromLeft (jlimit (40, 200, 60 + bar.getWidth() - (need - (fi ? 52 : 0) - (ro ? 156 : 0))))); bar.removeFromLeft (6);
        auto put = [&] (Component& c, int w) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (6); };
        put (toolSeg, 68); put (lengthSeg, 262);
        if (ch) put (chordBox, 104);
        if (q) put (quantMenuB, 118);
        if (sc) put (scaleMenuB, 104);
        const int h = r.getHeight();
        chordsShown = hasChords();
        hintArea = h > 250 ? r.removeFromBottom (22) : Rectangle<int>();
        overview = h > 300 ? r.removeFromTop (28).withTrimmedLeft (keyW) : Rectangle<int>();
        rulerArea = r.removeFromTop (rulerH).withTrimmedLeft (keyW);
        chordLane = chordsShown && h > 200 ? r.removeFromTop (22).withTrimmedLeft (keyW) : Rectangle<int>();
        keys = r.removeFromLeft (keyW);
        if (velBtn.getToggleState() && h > 150) { const int vh = jlimit (44, 100, h / 5); velArea = r.removeFromBottom (vh); keys.removeFromBottom (vh); }
        else velArea = {};
        grid = r;
        scrollY = jlimit (0, maxScroll(), scrollY);
        fitNow();
        updateBar();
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

        buildRows();
        if (! overview.isEmpty()) paintOverview (g);
        paintRuler (g);
        if (! chordLane.isEmpty()) paintChordLane (g);
        paintGrid (g);
        paintGhosts (g);
        paintNotes (g);
        paintHover (g);
        paintKeys (g);
        if (! hintArea.isEmpty()) paintHint (g);
        if (! velArea.isEmpty())
        {
            if (lane < 0) paintVelocity (g); else paintLane (g);
            // the lane's name: a click chooses what is shown (midi-43)
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText (laneText (lane) + String (juce::CharPointer_UTF8 (" \xe2\x96\xbe")), laneName().reduced (4, 0).withHeight (16), Justification::centredLeft);
        }

        if (lasso)
        {
            g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (*lasso);
            g.setColour (Colours::white.withAlpha (0.75f)); g.drawRect (*lasso);
        }
    }

    //==============================================================================
    // (307) the user's mouse actions: the keys are read through the table (note / empty grid), then the standard code
    void mouseDown (const MouseEvent& e0) override
    {
        maSpecial = 0;
        hover = {}; justDrawn = false;
        if (clip != nullptr && overview.contains (e0.getPosition())) { grabKeyboardFocus(); overviewDown (e0); return; }
        if (clip != nullptr && chordLane.contains (e0.getPosition()))
        {
            grabKeyboardFocus(); drag = {}; dragStart = e0.getPosition();
            if (e0.getNumberOfClicks() >= 2) putChord (xToBeat (e0.x)); else { drag.mode = DragMode::ruler; rulerTo (e0); }
            repaint();
            return;
        }
        if (clip != nullptr && rulerArea.contains (e0.getPosition()))         // a click on the bar numbers: the playhead goes there
        {
            grabKeyboardFocus(); drag = {}; dragStart = e0.getPosition();
            drag.mode = DragMode::ruler;                                      // (2026-12-26, midi-45: and follows the drag)
            rulerTo (e0);
            repaint();
            return;
        }
        if (clip != nullptr && grid.contains (e0.getPosition()) && ! keys.contains (e0.getPosition()) && ! velArea.contains (e0.getPosition()))
        {
            maPlace = noteAt (e0.position) != nullptr ? "note" : "grid";
            if (e0.getNumberOfClicks() < 2) doubleOnNote = maPlace == "note";      // (the first click of two may have drawn the note: no numbers then)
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
    // (2026-12-26, user) the ruler: on the grid with Snap on, Cmd (or Shift) = exactly under the mouse, as in the arrange
    void rulerTo (const MouseEvent& e)
    {
        const double b = xToBeat (e.x);
        edit().getTransport().setPosition (edit().tempoSequence.toTime (BeatPosition::fromBeats (jmax (0.0, e.mods.isCommandDown() || e.mods.isShiftDown() ? b : snap (b, false)))));
    }
    // (2026-12-26, control-11) Esc during a drag: the notes as they were at the press
    void holdDrag()
    {
        if (drag.mode == DragMode::none) return;
        HeldDrag::begin (*this, [this]
        {
            if (drag.mode != DragMode::lasso && drag.mode != DragMode::repeat) edit().getUndoManager().undoCurrentTransactionOnly();
            if (drag.mode == DragMode::lasso) selected = lassoBase;
            lasso.reset(); selected.removeIf ([this] (const juce::ValueTree& s) { return noteFor (s) == nullptr; });
            drag = {}; repeatCount = 0; offGrid = oneOfMany = false; repaint();
        });
    }

    void mouseDownStd (const MouseEvent& e)
    {
        if (clip == nullptr) return;
        grabKeyboardFocus();
        if (laneName().contains (e.getPosition())) { showLaneMenu(); return; }
        // (2026-12-26, midi-45) Cmd / Shift + click on a key: every note of that pitch is selected (Shift: added)
        if (keys.contains (e.getPosition()) && (e.mods.isCommandDown() || e.mods.isShiftDown()))
        {
            if (! e.mods.isShiftDown()) selected.clear();
            for (auto n : clip->getSequence().getNotes()) if (n->getNoteNumber() == yToNote (e.y)) selected.addIfNotAlreadyThere (n->state);
            drag = {}; repaint(); return;
        }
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

        if (velArea.contains (e.getPosition())) { if (lane < 0) velocityDrag (e); else laneDown (e); return; }
        if (! grid.contains (e.getPosition())) return;

        double pass = 0;                         // (midi-4) how many beats later the clicked pass of a loop plays
        auto* hit = noteAt (e.position, &pass);
        bool copied = false, drew = false;

        if (e.mods.isPopupMenu())
        {
            // (2026-12-26, midi-45) a right-click opens the menu (mouseUp), a right-drag deletes as before
            if (hit != nullptr && ! selected.contains (hit->state)) { selected.clear(); selected.add (hit->state); setNoteAnchor (hit->state, false); }
            if (hit != nullptr) drag.anchor = hit->state;
            drag.mode = DragMode::erase;
            if (! e.mods.isRightButtonDown())    // (Ctrl + click is "Delete the note" in the Mouse Actions: at once, no menu)
            {
                drag.started = true;
                if (hit != nullptr) deleteNote (*hit);
            }
            repaint();
            return;
        }

        const bool pencil = pencilWith (e.mods);
        if (hit == nullptr && ! pencil && ! e.mods.isAnyModifierKeyDown() && repeatGrip().contains (e.position))      // the grip beside the chosen notes: repeat
        {
            drag.mode = DragMode::repeat; repeatCount = 0;
            repaint(); return;
        }
        if (hit == nullptr && ! pencil)
        {
            drag.mode = DragMode::lasso;
            if (! e.mods.isShiftDown()) selected.clear();
            lassoBase = selected;                // (2026-12-26, midi-16) Shift: what the lasso finds is added to these
            return;
        }

        if (hit == nullptr)
        {
            if (! drawAt (e, e.mods.isAltDown())) return;
            drew = true;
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
            oneOfMany = selected.size() > 1 && selected.contains (hit->state) && ! e.mods.isAnyModifierKeyDown();
            if (! selected.contains (hit->state)) { selected.clear(); selected.add (hit->state); }
            setNoteAnchor (hit->state, true);
            preview (hit->getNoteNumber());
            lastLength = hit->getLengthBeats().inBeats() / perAt (fromContent (hit->getStartBeat().inBeats()));
            lastVelocity = hit->getVelocity();

            // copy: originals stay, copies get dragged (always moved, never stretched). (2026-12-26, app3-23) made when the drag begins: a click alone
            // left a second note exactly on the first
            copied = e.mods.isAltDown();
        }

        // remember originals
        drag.anchor = hit->state; drag.copies = copied; drag.drew = drew;
        drag.orig.clear();
        for (auto& s : selected)
            if (auto* n = noteFor (s))
                drag.orig.add ({ s, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber(), n });

        if (drew) { drag.mode = e.mods.isAltDown() ? DragMode::paint : DragMode::draw; repaint(); return; }
        const int edge = copied ? 0 : edgeAt (*hit, e.position.x, pass);
        drag.mode = edge < 0 ? DragMode::resizeLeft : edge > 0 ? DragMode::resize : DragMode::move;
        repaint();
    }

    // the pencil's click: a note (or the chosen chord) of the chosen length, on the grid step under the mouse; `step`: one grid step long
    bool drawAt (const MouseEvent& e, bool step)
    {
        // (2026-12-26, app3-24) before the clip's start a note is not heard: it was put onto the start, far from the mouse
        if (xToBeat (e.x) < clipStartBeat() - 1.0e-6)
        {
            if (onStatus) onStatus ("That is before the clip: it starts at bar " + String (Tools::barAtBeat (edit().tempoSequence, clipStartBeat()).number) + " (drag its left edge in the arrange to begin earlier)");
            return false;
        }
        if (e.y >= grid.getY() + contentH() - scrollY) return false;           // (below the last row)
        const double beat = jmax (clipStartBeat(), snap (xToBeat (e.x), true));
        const int pitch = yToNote (e.y);
        selected.clear(); touched(); justDrawn = true;
        drawFrom = beat; drawPitch = pitch; drawGrid = gridBeats (beat); paintedTo = 0;
        putNotes (beat, pitch, step ? drawGrid : lastLength * perAt (beat));
        preview (lockToScale (pitch));
        return ! selected.isEmpty();
    }
    // the note (or the chord on it) at a beat of the song, added to the selection
    void putNotes (double beat, int pitch, double lengthBeats)
    {
        const auto at = toContent (beat);
        for (auto iv : chordIntervals())
        {
            auto p = iv == 0 ? lockToScale (pitch + iv) : lockToScale (lockToScale (pitch) + iv);
            if (! isPositiveAndBelow (p, 128)) continue;
            if (auto* n = clip->getSequence().addNote (p, at, BeatDuration::fromBeats (lengthBeats), lastVelocity, 0, &edit().getUndoManager()))
                selected.add (n->state);
        }
    }
    bool pencilWith (ModifierKeys m) const { return (tool == 1) != m.isCommandDown(); }
    // which edge of a note is under x: -1 left, 1 right, 0 neither (a short note has only the right one)
    int edgeAt (const te::MidiNote& n, float x, double pass) const
    {
        const auto r = noteRect (n).translated ((float) (pass * pxPerBeat), 0.0f);
        if (x > r.getRight() - jmin (8.0f, r.getWidth() * 0.35f)) return 1;
        if (r.getWidth() > 22.0f && x < r.getX() + 6.0f) return -1;
        return 0;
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

        const bool edges = drag.mode == DragMode::resize || drag.mode == DragMode::resizeLeft;
        if ((drag.mode == DragMode::move || edges) && ! dragBegins (e)) return;
        if (drag.mode == DragMode::draw && ! drag.started && ! (drag.started = reallyDragged (e))) return;
        offGrid = e.mods.isShiftDown() && (drag.mode == DragMode::move || edges || drag.mode == DragMode::draw);       // (Shift during the drag: off the grid)
        if (drag.mode == DragMode::move || edges || drag.mode == DragMode::lasso || drag.mode == DragMode::draw || drag.mode == DragMode::paint || drag.mode == DragMode::repeat) edgeScroll (e);

        switch (drag.mode)
        {
            case DragMode::velocity: velocityDrag (e); break;
            case DragMode::ruler:
                rulerTo (e);
                repaint();
                break;
            case DragMode::lane: laneDrag (e); break;
            case DragMode::overview: overviewDrag (e); break;
            case DragMode::draw:
            {
                resolveNotes();
                const double len = jmax (snapOn() ? drawGrid : drawGrid * 0.25, snap (xToBeat (e.x), false) - drawFrom);
                for (auto& o : drag.orig) if (auto* n = o.note) n->setStartAndLength (BeatPosition::fromBeats (o.start), BeatDuration::fromBeats (len), &um);
                lastLength = len / perAt (drawFrom);
                lengthSeg.repaint(); repaint();
                break;
            }
            case DragMode::paint:
            {
                // a note on every step the mouse has passed (not twice where one of this pitch begins)
                const int k = (int) std::floor ((xToBeat (e.x) - drawFrom) / drawGrid + 1.0e-6);
                while (paintedTo != k)
                {
                    paintedTo += k > paintedTo ? 1 : -1;
                    const double at = drawFrom + paintedTo * drawGrid;
                    if (at < clipStartBeat() - 1.0e-6) break;
                    const int p = lockToScale (drawPitch); const double c = toContent (at).inBeats();
                    bool there = false;
                    for (auto n : clip->getSequence().getNotes()) there = there || (n->getNoteNumber() == p && std::abs (n->getStartBeat().inBeats() - c) < drawGrid * 0.5);
                    if (! there) { putNotes (at, drawPitch, drawGrid); preview (p); }
                }
                drag.started = true;
                repaint();
                break;
            }
            case DragMode::repeat:
                if (const auto b = selBounds(); b.valid)
                    repeatCount = jlimit (0, 256, (int) std::ceil ((xToBeat (e.x) - fromContent (b.from) - repeatSpan (b)) / repeatSpan (b) - 0.25));
                repaint();
                break;
            case DragMode::resizeLeft:
                resolveNotes();
                for (auto& o : drag.orig)
                    if (auto* n = o.note)
                    {
                        const double end = o.start + o.length, least = gridBeats (fromContent (o.start)) * (snapOn() ? 1.0 : 0.25);
                        const double to = jlimit (0.0, jmax (0.0, end - jmin (least, o.length)), toContentDelta (snap (fromContent (o.start) + (e.x - dragStart.x) / pxPerBeat, false)));
                        n->setStartAndLength (BeatPosition::fromBeats (to), BeatDuration::fromBeats (end - to), &um);
                        if (o.state == drag.anchor) lastLength = (end - to) / perAt (fromContent (to));
                    }
                lengthSeg.repaint(); repaint();
                break;
            case DragMode::erase:
                if (! drag.started)
                {
                    if (! reallyDragged (e)) break;
                    drag.started = true;
                    if (auto* n = noteFor (drag.anchor)) deleteNote (*n);
                }
                if (auto* n = noteAt (e.position)) deleteNote (*n);
                break;
            case DragMode::lasso:
            {
                // (2026-12-26, c6-3) what has scrolled out of the view stays in the lasso; only the drawing is cut to the grid
                const auto whole = Rectangle<int> (dragStart, grid.getConstrainedPoint (e.getPosition()));
                lasso = whole.getIntersection (grid);
                auto sel = lassoBase;
                for (auto n : clip->getSequence().getNotes())
                    if (noteRect (*n).toNearestInt().intersects (whole)) sel.addIfNotAlreadyThere (n->state);
                selected = sel;
                repaint();
                break;
            }
            case DragMode::move:
            {
                if (noteFor (drag.anchor) == nullptr) break;
                resolveNotes();
                int anchorPitch = 0;
                for (auto& o : drag.orig) if (o.state == drag.anchor) anchorPitch = o.pitch;
                // (2026-12-26, midi-9) the distance is snapped, not the place: a played note keeps its feel
                double anchorAt = -1;
                for (auto& o : drag.orig) if (o.state == drag.anchor) anchorAt = fromContent (o.start);
                const double rawDelta = (e.x - dragStart.x) / pxPerBeat, gb = gridBeats (anchorAt);
                auto delta = snapOn() ? std::round (rawDelta / gb) * gb : rawDelta;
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
                    if (auto* n = o.note)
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
                resolveNotes();
                auto dx = (e.x - dragStart.x) / pxPerBeat;
                for (auto& o : drag.orig)
                    if (auto* n = o.note)
                    {
                        auto endEdit = snap (fromContent (o.start + o.length) + dx, false);      // (midi-9: to the nearest line, not always the one before)
                        auto len = jmax (gridBeats (fromContent (o.start)) * (snapOn() ? 1.0 : 0.25), toContentDelta (endEdit) - o.start);
                        n->setStartAndLength (BeatPosition::fromBeats (o.start), BeatDuration::fromBeats (len), &um);
                        if (o.state == drag.anchor) lastLength = len / perAt (fromContent (o.start));
                    }
                lengthSeg.repaint(); repaint();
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
        const int px = past (e.x, down.x, grid.getX(), grid.getRight()), py = drag.mode != DragMode::move && drag.mode != DragMode::lasso ? 0 : past (e.y, down.y, grid.getY(), grid.getBottom());
        if (px == 0 && py == 0) return;
        const auto ms = Time::getMillisecondCounter();
        const double dt = ms - lastEdgeMs > 100 ? 0.016 : (double) (ms - lastEdgeMs) * 0.001;
        lastEdgeMs = ms;
        auto speed = [] (int p) { return (p > 0 ? 1.0 : -1.0) * jmin (1600.0, 100.0 + 15.0 * std::abs (p)); };        // px a second
        const double was = startBeat; const int wasY = scrollY;
        if (px != 0) startBeat = jmax (0.0, startBeat + speed (px) * dt / pxPerBeat);
        if (py != 0) scrollY = jlimit (0, maxScroll(), scrollY + edgeRest.take (speed (py) * dt));
        dragStart.x -= roundToInt ((startBeat - was) * pxPerBeat); dragStart.y -= scrollY - wasY;
        beginDragAutoRepeat (33);
    }
    uint32 lastEdgeMs = 0;
    Wheel::Pixels edgeRest;

    // (2026-12-27) a double-click on a note deletes it, on an empty place (arrow) puts one there; its numbers are in the menu (right-click)
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (clip == nullptr || ! grid.contains (e.getPosition()) || e.mods.isAnyModifierKeyDown() || e.mods.isPopupMenu() || maSpecial != 0) return;
        if (auto* n = noteAt (e.position))
        {
            if (! doubleOnNote) return;
            HeldDrag::end(); drag = {};
            edit().getUndoManager().beginNewTransaction ("Delete note");
            deleteNote (*n);
        }
        else if (! doubleOnNote && tool == 0 && ! repeatGrip().contains (e.position))
        {
            HeldDrag::end(); drag = {}; lasso.reset();
            edit().getUndoManager().beginNewTransaction ("Add note");
            if (drawAt (e, false)) { growFor (selected); setNoteAnchor (selected.getFirst(), true); }
        }
        updateBar(); repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        HeldDrag::end();
        if (drag.mode == DragMode::lane) laneUp();
        if (drag.mode == DragMode::erase && ! drag.started) showEditMenu (true);
        if (drag.mode == DragMode::repeat) repeatNotes (repeatCount);
        if (oneOfMany && drag.mode == DragMode::move && ! drag.started && noteFor (drag.anchor) != nullptr) { selected.clear(); selected.add (drag.anchor); }      // (a click on one of several: only it)
        if (drag.mode != DragMode::lasso && drag.mode != DragMode::erase && (drag.started || drag.drew)) growFor (selected);
        if (drag.drew && ! selected.isEmpty()) setNoteAnchor (selected.getLast(), false);
        oneOfMany = false; offGrid = false; repeatCount = 0;
        maSpecial = 0; maPlace = {};
        if (heldKey >= 0) { if (auto t = audioTrack()) t->turnOffGuideNotes(); heldKey = -1; }
        lasso.reset();
        drag = {};
        lastPreviewDelta = 0;
        Timer::callAfterDelay (180, [sp = SafePointer<PianoRoll> (this)] { if (sp && sp->heldKey < 0) if (auto t = sp->audioTrack()) t->turnOffGuideNotes(); });      // (c6-10: not the key that is held again)
        updateBar(); refreshHover();
        repaint();
    }

    void mouseMove (const MouseEvent& e) override { refreshHover (e.getPosition(), e.mods); }
    void mouseExit (const MouseEvent&) override { refreshHover ({ -1, -1 }, {}); }
    void modifierKeysChanged (const ModifierKeys& m) override { if (drag.mode == DragMode::none && isMouseOver (true)) refreshHover (getMouseXYRelative(), m); }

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
            noteH = jlimit (6, 34, noteH + by);
            scrollY = jlimit (0, maxScroll(), roundToInt (row * noteH) - my);
        }
        else if (alt || cmd != (wheelZooms && ! shift && swipe.vertical)) zoomAtMouse (e.x, std::exp ((double) way * ArrangeView::zoomSpeed()));
        else if (shift || ! swipe.vertical)
            startBeat = jmax (0.0, startBeat - (std::abs (way) > 0.0f ? way : Wheel::amount (w)) * 400.0 / pxPerBeat);
        else
        {
            const int by = wheelY.take (w.deltaY * 300.0);
            if (by == 0) return;
            scrollY = jlimit (0, maxScroll(), scrollY - by);
        }
        repaint();
    }
    Wheel::Swipe swipe;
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
            noteH = jlimit (6, 34, h);
            scrollY = jlimit (0, maxScroll(), roundToInt (rowPos (midNote) * noteH) - grid.getHeight() / 2);
        }
        repaint();
    }

    // (user 2026-12-26 23:14) the selected notes up / down by so many semitones, together: as far as the MIDI range goes, or not at all. The first one is heard
    void transposeSelected (int semitones)
    {
        if (clip == nullptr) return;
        std::vector<te::MidiNote*> ns; int lo = 127, hi = 0;
        for (auto& s : selected) if (auto* n = noteFor (s)) { ns.push_back (n); lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
        if (ns.empty()) { if (onStatus) onStatus ("Select the notes first (Cmd+A: all of them)"); return; }
        if (lo + semitones < 0 || hi + semitones > 127) { if (onStatus) onStatus ("That is the end of the MIDI range"); return; }
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Transpose"); touched();
        std::vector<int> to; for (auto* n : ns) to.push_back (n->getNoteNumber() + semitones);
        for (size_t i = 0; i < ns.size(); ++i) ns[i]->setNoteNumber (to[i], &um);
        // (what moved stays in the view)
        buildRows();
        const int top = roundToInt (rowPos (hi + semitones) * noteH), bottom = roundToInt ((rowPos (lo + semitones) + 1) * noteH);
        if (top < scrollY) scrollY = jmax (0, top - noteH); else if (bottom > scrollY + grid.getHeight()) scrollY = jlimit (0, maxScroll(), bottom + noteH - grid.getHeight());
        updateBar();
        preview (to[0]);
        Timer::callAfterDelay (220, [sp = SafePointer<PianoRoll> (this)] { if (sp && sp->heldKey < 0) if (auto t = sp->audioTrack()) t->turnOffGuideNotes(); });
        if (onStatus) onStatus (String ((int) ns.size()) + (ns.size() == 1 ? " note " : " notes ") + (semitones > 0 ? "+" : "") + String (semitones) + (std::abs (semitones) == 1 ? " semitone" : " semitones"));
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
        // (2026-12-26, app-8-5) a key with more modifiers is another command (New Audio Track, Slip, Move Clips...): not ours
       #if JUCE_MAC
        const bool ctrlToo = mods.isCtrlDown();
       #else
        const bool ctrlToo = false;
       #endif
        const bool cmdOnly = mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown() && ! ctrlToo;
        const bool arrow = code == KeyPress::upKey || code == KeyPress::downKey || code == KeyPress::leftKey || code == KeyPress::rightKey;
        // (user 2026-12-26 23:14) Option + Up / Down: the selected notes by exactly a semitone (whatever the scale), with Shift too: by an octave
        if ((code == KeyPress::upKey || code == KeyPress::downKey) && mods.isAltDown() && ! ctrlToo && ! mods.isCommandDown())
            { transposeSelected ((code == KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1)); return true; }
        if (arrow && (mods.isAltDown() || ctrlToo || (mods.isCommandDown() && mods.isShiftDown()))) return false;

        if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey)
        {
            if (selected.isEmpty()) return true;            // (2026-12-26, c6-8: nothing edited, a chord player's clip stays one)
            um.beginNewTransaction ("Delete notes"); touched();
            for (auto& s : selected) if (auto* n = noteFor (s)) clip->getSequence().removeNote (*n, &um);
            selected.clear(); repaint(); return true;
        }
        if (code == 'A' && cmdOnly)
        {
            selected.clear(); justDrawn = false;
            for (auto n : clip->getSequence().getNotes()) selected.add (n->state);
            repaint(); return true;
        }
        // (2026-12-26, midi-5) cut / copy / paste of the NOTES: the keys went on to the arrange and took the whole clip
        if (mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown() && (code == 'C' || code == 'X'))
        {
            copyNotes();
            if (code == 'X' && ! selected.isEmpty())
            {
                um.beginNewTransaction ("Cut notes"); touched();
                for (auto& s : selected) if (auto* n = noteFor (s)) clip->getSequence().removeNote (*n, &um);
                selected.clear(); repaint();
            }
            return true;
        }
        if (mods.isCommandDown() && ! mods.isShiftDown() && ! mods.isAltDown() && code == 'V') { pasteNotes(); return true; }
        if (code == 'Q' && ! mods.isAnyModifierKeyDown()) { quantize(); return true; }
        // (2026-12-27) 1 - 6: the length 1/1 .. 1/32; Z: fit
        if (code >= '1' && code <= '6' && ! mods.isAnyModifierKeyDown()) { chooseLength (code - '1'); return true; }
        if (code == 'Z' && ! mods.isAnyModifierKeyDown()) { fitView (! selected.isEmpty()); return true; }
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
            if (lockBtn.getToggleState() && ! mods.isShiftDown())
            {
                // (2026-12-26, midi-36) the scale lock: each note to the next scale note up / down (all or none)
                const int dir = code == KeyPress::upKey ? 1 : -1;
                std::vector<std::pair<te::MidiNote*, int>> to;
                for (auto& s : selected)
                    if (auto* n = noteFor (s))
                    {
                        int p = n->getNoteNumber() + dir;
                        while (isPositiveAndBelow (p, 128) && ! inScale (p)) p += dir;
                        if (! isPositiveAndBelow (p, 128)) return true;
                        to.push_back ({ n, p });
                    }
                if (! to.empty()) touched();
                for (auto& t : to) t.first->setNoteNumber (t.second, &um);
                repaint(); return true;
            }
            int d = (code == KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1);
            int lo = 127, hi = 0;
            for (auto& s : selected) if (auto* n = noteFor (s)) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
            d = jlimit (-lo, 127 - hi, d);
            if (d != 0) touched();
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
            double earliest = 1.0e12;
            for (auto& s : selected) if (auto* n = noteFor (s)) earliest = jmin (earliest, n->getStartBeat().inBeats());
            double d = (code == KeyPress::rightKey ? 1 : -1) * gridBeats (fromContent (earliest));
            d = jmax (d, -earliest);
            if (d != 0.0) touched();
            if (d != 0.0)
                for (auto& s : selected)
                    if (auto* n = noteFor (s))
                        n->setStartAndLength (BeatPosition::fromBeats (n->getStartBeat().inBeats() + d), n->getLengthBeats(), &um);
            if (d > 0.0) growFor (selected);
            repaint(); return true;
        }
        if (code == 'D' && cmdOnly)
        {
            um.beginNewTransaction ("Duplicate notes");
            double lo = 1e9, hi = -1e9;
            for (auto& s : selected) if (auto* n = noteFor (s)) { lo = jmin (lo, n->getStartBeat().inBeats()); hi = jmax (hi, n->getEndBeat().inBeats()); }
            if (hi < lo) return true;
            touched();
            const double gb = gridBeats (fromContent (lo)), span = std::ceil ((hi - lo) / gb - 1e-6) * gb;
            Array<juce::ValueTree> copies;
            for (auto& s : selected)
                if (auto* n = noteFor (s))
                    if (auto* nn = clip->getSequence().addNote (n->getNoteNumber(), n->getStartBeat() + BeatDuration::fromBeats (span), n->getLengthBeats(), n->getVelocity(), n->getColour(), &um))
                        { if (n->isMute()) nn->setMute (true, &um); copies.add (nn->state); }
            selected = copies; growFor (selected); repaint(); return true;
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
    UI::FlatButton ghostBtn { "Ghost" }, lockBtn { "Lock" };
    UI::FlatButton scaleQBtn { "Q" };
    Slider strength, swing, velSlider;
    std::vector<std::pair<juce::ValueTree, int>> velFrom; double velStart = 0; bool velHeld = false;
    UI::FlatButton snapBtn { "Snap" }, quantBtn { "Quantize" }, scaleBtn { "Scale" }, velBtn { "Velocity" }, closeBtn { String (juce::CharPointer_UTF8 ("\xc3\x97")) };

    static constexpr int toolbarH = 36, keyW = 64, rulerH = 22;
    int noteH = 14, scrollY = 60 * 14;
    double pxPerBeat = 80.0, startBeat = 0.0;
    double lastLength = 0.25;       // (in quarter notes: 2026-12-26, app3-21, the first note drawn in 6/8 was a 32nd)
    int lastVelocity = jlimit (1, 127, (int) Prefs::number ("pr.velocity"));
    Rectangle<int> keys, grid, velArea, rulerArea, overview, chordLane, hintArea;

    //==============================================================================
    // (2026-12-27, design/piano_roll_v3.png) the row of small choices in the bar
    struct Seg : public Component, public SettableTooltipClient
    {
        StringArray labels; bool icons = false; int over = -1;
        std::function<bool (int)> isOn; std::function<void (int)> onClick;
        std::vector<Rectangle<float>> cells;
        void resized() override
        {
            cells.clear();
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            std::vector<float> w; float sum = 0;
            for (auto& l : labels) { w.push_back (icons ? 1.0f : (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f), Font::bold), l) + 8.0f); sum += w.back(); }
            const float more = icons ? 0.0f : (r.getWidth() - sum) / (float) jmax (1, labels.size()), k = icons ? r.getWidth() / sum : 1.0f;
            for (auto v : w) cells.push_back (r.removeFromLeft (v * k + more));
        }
        void paint (Graphics& g) override
        {
            auto& c = P();
            g.setColour (c.bg0); g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
            for (int i = 0; i < (int) cells.size(); ++i)
            {
                const auto r = cells[(size_t) i]; const bool on = isOn && isOn (i);
                if (on || i == over) { g.setColour (on ? c.neutralOn : c.text.withAlpha (0.07f)); g.fillRoundedRectangle (r, 5.0f); }
                g.setColour (on ? c.onNeutral() : c.text2);
                if (! icons) { g.setFont (FontOptions (UI::fs (11.5f), Font::bold)); g.drawText (labels[i], r, Justification::centred, false); continue; }
                const auto m = r.getCentre();
                if (i == 0) g.fillPath (arrowPath(), AffineTransform::translation (m.x - 5.5f, m.y - 7.5f));
                else g.fillPath (pencilPath(), AffineTransform::translation (m.x - 8.0f, m.y - 8.0f));
            }
        }
        int at (Point<float> p) const { for (size_t i = 0; i < cells.size(); ++i) if (cells[i].contains (p)) return (int) i; return -1; }
        void mouseMove (const MouseEvent& e) override { if (const int a = at (e.position); a != over) { over = a; repaint(); } }
        void mouseExit (const MouseEvent&) override { over = -1; repaint(); }
        void mouseUp (const MouseEvent& e) override { if (const int a = at (e.position); a >= 0 && onClick) { onClick (a); repaint(); } }
    };
    static Path arrowPath() { Path p; p.startNewSubPath (0, 0); p.lineTo (11.0f, 9.5f); p.lineTo (6.4f, 10.1f); p.lineTo (9.0f, 15.0f); p.lineTo (6.7f, 16.0f); p.lineTo (4.2f, 11.1f); p.lineTo (0, 14.0f); p.closeSubPath(); return p; }
    static Path pencilPath() { Path p; p.startNewSubPath (0, 16.0f); p.lineTo (1.4f, 11.2f); p.lineTo (11.2f, 1.4f); p.lineTo (14.6f, 4.8f); p.lineTo (4.8f, 14.6f); p.closeSubPath(); return p; }
    static const MouseCursor& pencilCursor()
    {
        static const MouseCursor c = []
        {
            Image im (Image::ARGB, 40, 40, true);
            { Graphics g (im); auto p = pencilPath(); p.applyTransform (AffineTransform::translation (2.0f, 2.0f).scaled (2.0f)); g.setColour (Colours::white); g.fillPath (p); g.setColour (Colours::black); g.strokePath (p, PathStrokeType (1.8f)); }
            return MouseCursor (ScaledImage (im, 2.0), { 2, 17 });
        }();
        return c;
    }

    // the bar over the chosen notes: -12 -1 +1 +12, half / double length, their velocity, the menu
    struct NoteBar : public Component
    {
        struct B : public UI::FlatButton { using UI::FlatButton::FlatButton; };
        OwnedArray<B> bs; Slider* vel = nullptr;
        static constexpr int full = 436, small = 292, high = 38;
        void make (PianoRoll& p)
        {
            vel = &p.velSlider;
            const auto minus = String (juce::CharPointer_UTF8 ("\xe2\x88\x92"));
            auto add = [&] (const String& t, const String& tip, std::function<void()> fn)
            {
                auto* b = bs.add (new B (t)); addAndMakeVisible (b); b->setTooltip (tip);
                b->setWantsKeyboardFocus (false); b->setMouseClickGrabsKeyboardFocus (false);
                b->onClick = std::move (fn);
            };
            add (minus + "12", "An octave down (Option + Shift + Down)", [&p] { p.transposeSelected (-12); });
            add (minus + "1", "A semitone down (Option + Down)", [&p] { p.transposeSelected (-1); });
            add ("+1", "A semitone up (Option + Up)", [&p] { p.transposeSelected (1); });
            add ("+12", "An octave up (Option + Shift + Up)", [&p] { p.transposeSelected (12); });
            add (String (juce::CharPointer_UTF8 ("\xc2\xbd")), "Half as long", [&p] { p.scaleLengths (0.5); });
            add (String (juce::CharPointer_UTF8 ("\xc3\x97")) + "2", "Twice as long", [&p] { p.scaleLengths (2.0); });
            add (String (juce::CharPointer_UTF8 ("\xe2\x8b\xaf")), "Mute, copy, legato, numbers and more", [&p] { p.showEditMenu(); });
            setMouseClickGrabsKeyboardFocus (false);
            vel->setMouseClickGrabsKeyboardFocus (false); vel->setWantsKeyboardFocus (false);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 5);
            for (int i = 0; i < 4; ++i) { bs[i]->setBounds (r.removeFromLeft (i == 0 || i == 3 ? 44 : 38)); r.removeFromLeft (4); }
            r.removeFromLeft (6);
            bs[4]->setBounds (r.removeFromLeft (30)); r.removeFromLeft (3); bs[5]->setBounds (r.removeFromLeft (32));
            bs[6]->setBounds (r.removeFromRight (28));
            vel->setVisible (getWidth() >= full);
            if (getWidth() >= full) { r.removeFromLeft (34); r.removeFromRight (32); vel->setBounds (r); }
        }
        void paint (Graphics& g) override
        {
            auto& c = P(); auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (c.bg2.brighter (0.07f)); g.fillRoundedRectangle (r, 9.0f);
            g.setColour (c.text3.withAlpha (0.8f)); g.drawRoundedRectangle (r, 9.0f, 1.0f);
            if (! vel->isVisible()) return;
            g.setFont (FontOptions (UI::fs (11.0f)));
            g.setColour (c.text2); g.drawText ("Vel", vel->getX() - 27, 0, 26, getHeight(), Justification::centredLeft);
            g.setColour (c.text);  g.drawText (String ((int) vel->getValue()), vel->getRight() + 2, 0, 28, getHeight(), Justification::centred);
        }
        void mouseDown (const MouseEvent&) override {}
    };
    Seg toolSeg, lengthSeg, rowsSeg;
    UI::FlatButton quantMenuB { "Quantize" }, scaleMenuB { "Scale" }, fitB { "Fit" }, moreB { String (juce::CharPointer_UTF8 ("\xe2\x8b\xaf")) };
    NoteBar noteBar;

    //============================================================================== the rows on the screen: all, the scale's, or the used ones
    int tool = jlimit (0, 1, Settings::get().getIntValue ("pr.tool", 0)), rowsMode = jlimit (0, 2, Settings::get().getIntValue ("pr.rows", 0));
    std::vector<int> rows; std::array<int, 128> rowOf {};      // (the pitches from the top; where a pitch is, -1 = not shown)
    String rowsMade, keyShown;
    bool chordsShown = false, fitPending = false, pencilNow = false, oneOfMany = false, offGrid = false, justDrawn = false;
    int repeatCount = 0, drawPitch = 60, paintedTo = 0;
    double drawFrom = 0, drawGrid = 0.25;
    bool snapOn() const { return snapBtn.getToggleState() && ! offGrid; }
    void setRowsMode (int m)
    {
        rowsMode = m; Settings::get().setValue ("pr.rows", m);
        if (m == 1 && GlobalLanes::keyOf (project.getEdit()).isEmpty() && onStatus) onStatus ("No project key is set yet: choose it in \"Scale\", all rows are shown until then");
        buildRows(); fitPending = true; fitNow(); rowsSeg.repaint(); repaint();
    }
    // (not in the middle of a drag: the rows stay under the mouse)
    void buildRows (bool force = false)
    {
        if (! force && (drag.mode != DragMode::none || clip == nullptr)) return;
        std::array<bool, 128> show {}; int n = 0;
        const bool key = GlobalLanes::keyOf (project.getEdit()).isNotEmpty();
        int mode = rowsMode;
        if (mode != 0 && clip != nullptr) for (auto x : clip->getSequence().getNotes()) show[(size_t) jlimit (0, 127, x->getNoteNumber())] = true;
        for (bool b : show) n += b ? 1 : 0;
        if (mode == 2 && n == 0) mode = 1;                       // (nothing drawn yet)
        if (mode == 1 && ! key) mode = 0;
        if (mode != 2) for (int i = 0; i < 128; ++i) show[(size_t) i] = show[(size_t) i] || mode == 0 || inScale (i);
        String made; for (bool b : show) made << (b ? '1' : '0');
        if (made == rowsMade) return;
        const int middle = rows.empty() || grid.isEmpty() ? 60 : yToNote (grid.getCentreY());
        rowsMade = made; rows.clear(); rowOf.fill (-1);
        for (int i = 127; i >= 0; --i) if (show[(size_t) i]) { rowOf[(size_t) i] = (int) rows.size(); rows.push_back (i); }
        scrollY = jlimit (0, maxScroll(), roundToInt (rowPos (middle) * noteH) - grid.getHeight() / 2);
    }
    // the row of a pitch; one that is not shown (in the middle of a drag): between its neighbours
    double rowPos (int pitch) const
    {
        const int p = jlimit (0, 127, pitch);
        if (rowOf[(size_t) p] >= 0) return rowOf[(size_t) p];
        for (size_t i = 0; i < rows.size(); ++i) if (rows[i] < p) return (double) i - 0.5;
        return (double) rows.size() - 0.5;
    }
    int contentH() const { return (int) rows.size() * noteH; }
    int maxScroll() const { return jmax (0, contentH() - grid.getHeight()); }

    // opened, or Z: the notes fill the window (the whole clip or the chosen notes; opened: up to 8 bars from its start)
    void fitNow() { if (fitPending && clip != nullptr && ! grid.isEmpty()) { fitPending = false; fitView (false, true); } }
    void fitView (bool onlySelected, bool opening = false)
    {
        if (clip == nullptr || grid.isEmpty()) return;
        buildRows();
        double a = clipStartBeat(), b = clipEndBeat(); int lo = 128, hi = -1;
        if (const auto s = selBounds(); onlySelected && s.valid) { a = fromContent (s.from); b = fromContent (s.to); lo = s.lo; hi = s.hi; }
        else
        {
            for (auto n : clip->getSequence().getNotes()) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
            if (opening) { double e = a; for (int i = 0; i < 8 && e < b - 1.0e-6; ++i) e = Tools::barAtBeat (edit().tempoSequence, e + 1.0e-6).end; b = jmin (b, jmax (e, a + 1.0)); }
        }
        const double room = jmax (60, grid.getWidth() - 40);
        pxPerBeat = jlimit (12.0, onlySelected ? 240.0 : 600.0, room / jmax (0.25, b - a));
        startBeat = jmax (0.0, a - 12.0 / pxPerBeat - (onlySelected ? jmax (0.0, (room / pxPerBeat - (b - a)) * 0.5) : 0.0));
        const bool none = hi < lo;
        const double top = none ? rowPos (72) : rowPos (hi), bottom = none ? rowPos (48) : rowPos (lo);
        // (air around, more of it above: the bar over the notes has its place)
        const double span = bottom - top + 1.0;
        const bool airy = grid.getHeight() / (span + 6.0) >= 14.0;         // (little room: all the notes in the window come first)
        noteH = airy ? jmin (24, (int) (grid.getHeight() / (span + 6.0))) : jlimit (11, 14, (int) (grid.getHeight() / (span + 1.0)));
        scrollY = jlimit (0, maxScroll(), roundToInt ((top + bottom + (airy ? 0.0 : 1.0)) * 0.5 * noteH) - grid.getHeight() / 2);
        followHeld = lastPlayBeat >= 0;
        updateBar(); repaint();
    }

    //============================================================================== the chosen notes: where they are, their bar, the grip
    struct Bounds { bool valid = false; double from = 0, to = 0; int lo = 127, hi = 0; };       // (beats of the clip's content)
    Bounds selBounds() const
    {
        Bounds b;
        for (auto& s : selected)
        {
            if (! s.getParent().isValid()) continue;               // (deleted meanwhile)
            const double at = s[te::IDs::b], len = s[te::IDs::l]; const int p = s[te::IDs::p];
            b.from = b.valid ? jmin (b.from, at) : at; b.to = b.valid ? jmax (b.to, at + len) : at + len;
            b.lo = jmin (b.lo, p); b.hi = jmax (b.hi, p); b.valid = true;
        }
        return b;
    }
    Rectangle<float> selRect (const Bounds& b) const
    {
        const float x = beatToX (fromContent (b.from)), y = (float) noteToY (b.hi);
        return { x, y, (float) ((b.to - b.from) * pxPerBeat), (float) (noteToY (b.lo) + noteH) - y };
    }
    Rectangle<float> repeatGrip() const
    {
        if (clip == nullptr || pencilNow || (drag.mode != DragMode::none && drag.mode != DragMode::repeat)) return {};
        const auto b = selBounds(); if (! b.valid) return {};
        const auto r = selRect (b);
        const auto grip = Rectangle<float> (r.getRight() + 5.0f, r.getCentreY() - jmax (20.0f, r.getHeight()) * 0.5f, 15.0f, jmax (20.0f, r.getHeight()));
        return grip.getX() < (float) grid.getX() || grip.getRight() > (float) grid.getRight() ? Rectangle<float>() : grip.getIntersection (grid.toFloat());
    }
    // how far apart the repeats are: the chosen notes' own length when it is whole beats, otherwise up to the grid (within a beat), to 2, 4, 8 beats
    double repeatSpan (const Bounds& b) const
    {
        const double at = fromContent (b.from), len = b.to - b.from, gb = gridBeats (at);
        if (std::abs (len - std::round (len)) < 1.0e-3 && len >= 1.0) return std::round (len);
        if (len <= 1.0) return jmax (gb, std::ceil (len / gb - 1.0e-6) * gb);
        double s = 2.0; while (s < len - 1.0e-6) s *= 2.0;
        return s;
    }
    void repeatNotes (int times)
    {
        const auto b = selBounds();
        if (times <= 0 || ! b.valid) return;
        const double span = repeatSpan (b);
        auto& um = edit().getUndoManager(); touched();
        Array<juce::ValueTree> made;
        std::vector<ClipNote> v;
        for (auto& s : selected) if (auto* n = noteFor (s)) v.push_back ({ n->getNoteNumber(), n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getVelocity(), n->isMute() });
        for (int k = 1; k <= times; ++k)
            for (auto& n : v)
                if (auto* nn = clip->getSequence().addNote (n.pitch, BeatPosition::fromBeats (n.start + k * span), BeatDuration::fromBeats (n.length), n.velocity, 0, &um))
                    { if (n.mute) nn->setMute (true, &um); made.add (nn->state); }
        selected.addArray (made);
        growFor (made);
        if (onStatus) onStatus ("Repeated " + String (times) + (times == 1 ? " time" : " times"));
    }
    void updateBar()
    {
        const auto b = clip != nullptr && ! grid.isEmpty() && Prefs::flag ("pr.bar") ? selBounds() : Bounds();
        const auto r = b.valid ? selRect (b) : Rectangle<float>();
        const bool show = b.valid && drag.mode == DragMode::none && grid.getHeight() > 90 && grid.getWidth() > NoteBar::small + 10
                           && r.getRight() > (float) grid.getX() && r.getX() < (float) grid.getRight() && r.getBottom() > (float) grid.getY() && r.getY() < (float) grid.getBottom();
        if (show)
        {
            const int w = grid.getWidth() > NoteBar::full + 10 ? NoteBar::full : NoteBar::small, h = NoteBar::high;
            const int x = jlimit (grid.getX() + 4, grid.getRight() - w - 4, roundToInt (r.getX()));
            int y = roundToInt (r.getY()) - h - 7;                                             // above them; no room: under them; none there either: at the top
            if (y < grid.getY() + 3) y = roundToInt (r.getBottom()) + 7;
            if (y + h > grid.getBottom() - 3) y = grid.getY() + 3;
            // (under the mouse it stays: +1 pressed again and again moved it away from the button)
            if (! (noteBar.isVisible() && noteBar.isMouseOver (true) && noteBar.getWidth() == w)) noteBar.setBounds (x, y, w, h);
        }
        if (noteBar.isVisible() != show) noteBar.setVisible (show);
    }

    //============================================================================== lengths
    struct LengthShown { int step = -1; bool dot = false, triplet = false; };
    LengthShown lengthShown() const
    {
        for (int i = 0; i < 6; ++i)
        {
            const double q = 4.0 / (1 << i);
            if (std::abs (lastLength - q) < q * 0.01) return { i, false, false };
            if (std::abs (lastLength - q * 1.5) < q * 0.01) return { i, true, false };
            if (std::abs (lastLength - q * 2.0 / 3.0) < q * 0.01) return { i, false, true };
        }
        return {};
    }
    // 0 - 5: 1/1 .. 1/32, 6: dotted, 7: triplet (both on and off)
    void chooseLength (int i)
    {
        const auto l = lengthShown();
        const double base = 4.0 / (1 << (i < 6 ? i : l.step >= 0 ? l.step : 4));
        const bool dot = i == 6 && ! l.dot, tri = i == 7 && ! l.triplet;
        lastLength = base * (dot ? 1.5 : tri ? 2.0 / 3.0 : 1.0);
        if (clip != nullptr && ! selected.isEmpty() && ! justDrawn)      // (a note just drawn stays: the next one is meant)
        {
            auto& um = edit().getUndoManager(); um.beginNewTransaction ("Note length"); touched();
            for (auto& s : selected) if (auto* n = noteFor (s)) n->setStartAndLength (n->getStartBeat(), BeatDuration::fromBeats (lastLength * perAt (fromContent (n->getStartBeat().inBeats()))), &um);
        }
        lengthSeg.repaint(); updateBar(); repaint();
    }
    void scaleLengths (double by)
    {
        if (clip == nullptr || selected.isEmpty()) return;
        auto& um = edit().getUndoManager(); um.beginNewTransaction (by < 1.0 ? "Half as long" : "Twice as long"); touched();
        for (auto& s : selected) if (auto* n = noteFor (s)) n->setStartAndLength (n->getStartBeat(), BeatDuration::fromBeats (jmax (1.0 / 64.0, n->getLengthBeats().inBeats() * by)), &um);
        updateBar(); repaint();
    }

    //============================================================================== what is under the mouse
    struct Hover { int pitch = -1; bool draw = false, note = false, edge = false, grip = false, chord = false, over = false; double beat = 0; } hover;
    void refreshHover() { refreshHover (isMouseOver (false) ? getMouseXYRelative() : Point<int> (-1, -1), ModifierKeys::getCurrentModifiers()); }
    void refreshHover (Point<int> at, ModifierKeys m)
    {
        Hover h;
        const bool in = clip != nullptr && drag.mode == DragMode::none && getLocalBounds().contains (at);
        const bool p = (tool == 1) != (in && m.isCommandDown());
        if (p != pencilNow) { pencilNow = p; toolSeg.repaint(); repaint(); }
        auto cursor = MouseCursor (MouseCursor::NormalCursor);
        if (in && (grid.contains (at) || keys.contains (at))) h.pitch = yToNote (at.y);
        if (in && grid.contains (at))
        {
            double pass = 0;
            if (auto* n = noteAt (at.toFloat(), &pass))
            {
                h.note = true; h.edge = edgeAt (*n, (float) at.x, pass) != 0;
                cursor = h.edge ? MouseCursor::LeftRightResizeCursor : MouseCursor::DraggingHandCursor;
            }
            else if (repeatGrip().contains (at.toFloat())) { h.grip = true; cursor = MouseCursor::LeftRightResizeCursor; }
            else if (pencilNow)
            {
                h.beat = jmax (clipStartBeat(), snap (xToBeat (at.x), true));
                h.draw = xToBeat (at.x) >= clipStartBeat() && at.y < grid.getY() + contentH() - scrollY;
                cursor = pencilCursor();
            }
        }
        else if (in && chordLane.contains (at)) h.chord = true;
        else if (in && overview.contains (at)) { h.over = true; const int edge = overviewEdge (at.x); cursor = edge == 0 ? MouseCursor::DraggingHandCursor : MouseCursor::LeftRightResizeCursor; }
        setMouseCursor (cursor);
        auto same = [] (const Hover& a, const Hover& b) { return a.pitch == b.pitch && a.draw == b.draw && a.note == b.note && a.edge == b.edge && a.grip == b.grip && a.chord == b.chord && a.over == b.over && std::abs (a.beat - b.beat) < 1.0e-9; };
        if (! same (h, hover)) { hover = h; repaint(); }
    }
    // the note that a click would draw, the grip, the repeats while it is dragged
    void paintHover (Graphics& g)
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (grid);
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : P().accent;
        if (col.isTransparent()) col = P().accent;
        const auto bright = col.withBrightness (jmax (0.88f, col.getBrightness()));
        auto ghost = [&] (double beat, double len, int pitch, bool name)
        {
            const auto r = Rectangle<float> (beatToX (beat), (float) noteToY (pitch) + 1.0f, jmax (3.0f, (float) (len * pxPerBeat)), (float) noteH - 2.0f);
            if (! r.intersects (grid.toFloat())) return;
            const float k = jmin (5.0f, (float) noteH * 0.22f);
            g.setColour (bright.withAlpha (0.2f)); g.fillRoundedRectangle (r, k);
            g.setColour (bright); g.drawRoundedRectangle (r.reduced (0.6f), k, 1.2f);
            if (name && noteH >= 11 && r.getWidth() > 24.0f) { g.setColour (Colours::white.withAlpha (0.85f)); g.setFont (FontOptions ((float) jmin (13, noteH - 3), Font::bold)); g.drawText (noteLabel (pitch), r.reduced (5.0f, 0), Justification::centredLeft, false); }
        };
        if (drag.mode == DragMode::none && hover.draw)
            for (auto iv : chordIntervals())
            {
                const int p = iv == 0 ? lockToScale (hover.pitch) : lockToScale (lockToScale (hover.pitch) + iv);
                if (isPositiveAndBelow (p, 128)) ghost (hover.beat, lastLength * perAt (hover.beat), p, true);
            }
        if (const auto b = selBounds(); drag.mode == DragMode::repeat && b.valid)
            for (int k = 1; k <= repeatCount; ++k)
                for (auto& s : selected) if (s.getParent().isValid()) ghost (fromContent ((double) s[te::IDs::b]) + k * repeatSpan (b), (double) s[te::IDs::l], (int) s[te::IDs::p], false);
        if (const auto r = repeatGrip(); ! r.isEmpty())
        {
            g.setColour (P().bg3.brighter (hover.grip || drag.mode == DragMode::repeat ? 0.35f : 0.12f)); g.fillRoundedRectangle (r, 5.0f);
            g.setColour (P().text3); g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
            Path p; const auto m = r.getCentre();
            p.addCentredArc (m.x, m.y + 0.5f, 3.8f, 3.8f, 0, 0.9f, MathConstants<float>::twoPi - 0.2f, true);
            g.setColour (P().text); g.strokePath (p, PathStrokeType (1.4f));
            Path t; t.addTriangle (m.x - 1.2f, m.y - 6.2f, m.x - 1.2f, m.y - 0.6f, m.x + 2.6f, m.y - 3.4f); g.fillPath (t);
        }
    }
    void paintHint (Graphics& g)
    {
        auto& c = P();
        g.setColour (c.bg2); g.fillRect (hintArea); g.setColour (c.line); g.fillRect (hintArea.withHeight (1));
        const auto cmd = String (juce::CharPointer_UTF8 ("\xe2\x8c\x98")), opt = String (juce::CharPointer_UTF8 ("\xe2\x8c\xa5")), shift = String (juce::CharPointer_UTF8 ("\xe2\x87\xa7")),
                   up = String (juce::CharPointer_UTF8 ("\xe2\x86\x91")), down = String (juce::CharPointer_UTF8 ("\xe2\x86\x93")), pm = String (juce::CharPointer_UTF8 ("\xc2\xb1"));
        std::vector<std::pair<String, String>> h;
        if (hover.over) h = { { "Drag", "scroll" }, { "Its edges", "zoom" } };
        else if (hover.chord) h = { { "Double-click", "puts the chord's notes" } };
        else if (hover.grip || drag.mode == DragMode::repeat) h = { { "Drag right", repeatCount > 0 ? "repeats " + String (repeatCount) + (repeatCount == 1 ? " time" : " times") : String ("repeats the chosen notes") } };
        else if (hover.note) h = { { "Drag", hover.edge ? "length" : "move" }, { opt + " drag", "copy" }, { "Double-click", "delete" }, { shift + " in the drag", "off the grid" } };
        else if (pencilNow) h = { { "Drag", "draw a note" }, { opt + " drag", "one on every step" }, { tool == 1 ? "Hold " + cmd : "Let go of " + cmd, "select" } };
        else h = { { "Drag", "select" }, { cmd + " drag", "draw a note" }, { cmd + opt + " drag", "one on every step" } };
        if (! hover.over && ! hover.chord && ! selected.isEmpty()) { h.push_back ({ opt + " " + up + " " + down, pm + "1" }); h.push_back ({ opt + shift + " " + up + " " + down, pm + "12" }); }
        String info;
        if (quantText.isNotEmpty()) info = "Clip quantize " + quantText + " is on";
        if (const auto b = selBounds(); b.valid)
            info << (info.isEmpty() ? "" : String (juce::CharPointer_UTF8 ("  \xc2\xb7  "))) << selected.size() << (selected.size() == 1 ? " note" : " notes") << String (juce::CharPointer_UTF8 ("  \xc2\xb7  "))
                 << (b.lo == b.hi ? noteLabel (b.lo) : noteLabel (b.lo) + String (juce::CharPointer_UTF8 (" \xe2\x80\x93 ")) + noteLabel (b.hi)) << String (juce::CharPointer_UTF8 ("  \xc2\xb7  velocity ")) << (int) velSlider.getValue();
        const FontOptions f (UI::fs (11.0f)), fb (UI::fs (11.0f), Font::bold);
        auto r = hintArea.reduced (10, 0);
        g.setFont (f); g.setColour (c.text2);
        const int iw = jmin (r.getWidth() / 2, GlyphArrangement::getStringWidthInt (f, info) + 6);
        g.drawText (info, r.removeFromRight (iw), Justification::centredRight, true); r.removeFromRight (12);
        for (auto& [k, what] : h)
        {
            const int kw = GlyphArrangement::getStringWidthInt (fb, k) + 5, ww = GlyphArrangement::getStringWidthInt (f, what) + 18;
            if (kw + ww > r.getWidth()) break;
            g.setFont (fb); g.setColour (c.text); g.drawText (k, r.removeFromLeft (kw), Justification::centredLeft, false);
            g.setFont (f); g.setColour (c.text2); g.drawText (what, r.removeFromLeft (ww), Justification::centredLeft, false);
        }
    }

    //============================================================================== the whole clip, small
    double ovFrom() const { return jmin (clipStartBeat(), startBeat); }
    double ovTo() const { return jmax (clipEndBeat(), ovFrom() + 1.0); }
    float ovX (double beat) const { return (float) overview.getX() + 3.0f + (float) ((beat - ovFrom()) / (ovTo() - ovFrom())) * (float) (overview.getWidth() - 9); }
    Rectangle<float> ovFrame() const
    {
        const float a = jlimit ((float) overview.getX(), (float) overview.getRight() - 12.0f, ovX (startBeat)), b = jlimit (a + 12.0f, (float) overview.getRight(), ovX (xToBeat (grid.getRight())));
        return { a, (float) overview.getY() + 2.0f, b - a, (float) overview.getHeight() - 4.0f };
    }
    int overviewEdge (int x) const { const auto f = ovFrame(); return std::abs ((float) x - f.getX()) < 6.0f ? -1 : std::abs ((float) x - f.getRight()) < 6.0f ? 1 : 0; }
    int ovEdge = 0; double ovStart = 0, ovEnd = 0, ovPerPx = 0;
    void overviewDown (const MouseEvent& e)
    {
        drag = {}; dragStart = e.getPosition();
        ovEdge = overviewEdge (e.x);
        ovPerPx = (ovTo() - ovFrom()) / jmax (1, overview.getWidth() - 9);
        const double seen = xToBeat (grid.getRight()) - startBeat;
        if (ovEdge == 0 && ! ovFrame().contains (e.position)) startBeat = jmax (0.0, ovFrom() + (e.x - overview.getX() - 3) * ovPerPx - seen * 0.5);
        ovStart = startBeat; ovEnd = startBeat + seen;
        drag.mode = DragMode::overview; followHeld = lastPlayBeat >= 0;
        repaint();
    }
    void overviewDrag (const MouseEvent& e)
    {
        const double by = (e.x - dragStart.x) * ovPerPx, w = jmax (40, grid.getWidth());
        if (ovEdge == 0) startBeat = jmax (0.0, ovStart + by);
        else if (ovEdge > 0) pxPerBeat = jlimit (12.0, 600.0, w / jmax (0.05, ovEnd + by - ovStart));
        else { pxPerBeat = jlimit (12.0, 600.0, w / jmax (0.05, ovEnd - jmax (0.0, ovStart + by))); startBeat = jmax (0.0, ovEnd - w / pxPerBeat); }
        repaint();
    }
    void paintOverview (Graphics& g)
    {
        auto& c = P();
        const auto all = overview.withLeft (0);
        g.setColour (c.bg0); g.fillRect (all); g.setColour (c.line); g.fillRect (all.withTrimmedTop (all.getHeight() - 1));
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f))); g.drawText ("Overview", all.withWidth (keyW).withTrimmedLeft (8), Justification::centredLeft);
        Graphics::ScopedSaveState ss (g); g.reduceClipRegion (overview);
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : c.accent; if (col.isTransparent()) col = c.accent;
        int lo = 127, hi = 0;
        for (auto n : clip->getSequence().getNotes()) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
        const float span = (float) jmax (7, hi - lo), h = (float) overview.getHeight() - 12.0f, end = ovX (clipEndBeat());
        const double ll = loopLen(), k = (overview.getWidth() - 9) / (ovTo() - ovFrom());
        for (auto n : clip->getSequence().getNotes())
        {
            if (outsideLoop (*n)) continue;
            const float y = (float) overview.getY() + 5.0f + h * (0.5f + ((float) (hi + lo) * 0.5f - (float) n->getNoteNumber()) / span);
            g.setColour (selected.contains (n->state) ? Colours::white : col);
            const float w = jmax (1.5f, (float) (n->getLengthBeats().inBeats() * k) - 0.5f);
            float x = ovX (fromContent (n->getStartBeat().inBeats()));
            for (int i = 0; i < 512 && x < end; ++i)
            {
                g.fillRect (x, y, jmin (w, end - x), 2.0f);
                if (ll <= 1.0e-3) break;
                x += (float) (ll * k); g.setColour (col.withAlpha (0.45f));
            }
        }
        if (edit().getTransport().isPlaying()) { g.setColour (Colours::white); g.fillRect (ovX (edit().tempoSequence.toBeats (edit().getTransport().getPosition()).inBeats()), (float) overview.getY(), 1.0f, (float) overview.getHeight()); }
        const auto f = ovFrame();
        g.setColour (Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (f, 4.0f);
        g.setColour (Colours::white.withAlpha (hover.over || drag.mode == DragMode::overview ? 0.95f : 0.65f)); g.drawRoundedRectangle (f.reduced (0.6f), 4.0f, 1.2f);
    }

    //============================================================================== the chords of the chord track, above the grid
    bool hasChords() const { const auto l = Chords::list (project.getEdit(), false); return l.isValid() && l.getNumChildren() > 0; }
    void paintChordLane (Graphics& g)
    {
        auto& c = P();
        const auto all = chordLane.withLeft (0);
        g.setColour (c.bg2); g.fillRect (all); g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (all.withTrimmedTop (all.getHeight() - 1));
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f))); g.drawText ("Chords", all.withWidth (keyW).withTrimmedLeft (8), Justification::centredLeft);
        Graphics::ScopedSaveState ss (g); g.reduceClipRegion (chordLane);
        for (auto ch : Chords::list (project.getEdit(), false))
        {
            const float a = beatToX ((double) ch[Chords::beatID]), b = beatToX ((double) ch[Chords::beatID] + (double) ch[Chords::lenID]);
            if (b < (float) chordLane.getX() || a > (float) chordLane.getRight()) continue;
            const auto r = Rectangle<float> (a + 1.0f, (float) chordLane.getY() + 1.0f, jmax (2.0f, b - a - 2.0f), (float) chordLane.getHeight() - 3.0f);
            g.setColour (c.bg3); g.fillRoundedRectangle (r, 4.0f);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText (ch[Chords::nameID].toString(), r.withLeft (jmax (r.getX(), (float) chordLane.getX())).reduced (7.0f, 0), Justification::centredLeft, true);
        }
    }
    // the notes of the chord at this beat, as long as it (inside the clip), chosen: the bar takes them an octave up or down
    void putChord (double beat)
    {
        for (auto ch : Chords::list (project.getEdit(), false))
        {
            const double a = jmax ((double) ch[Chords::beatID], clipStartBeat()), b = (double) ch[Chords::beatID] + (double) ch[Chords::lenID];
            if (beat < (double) ch[Chords::beatID] || beat >= b) continue;
            if (b <= a + 1.0e-6 || a >= clipEndBeat() - 1.0e-6) { if (onStatus) onStatus ("This chord is outside the clip"); return; }
            const auto pcs = Chords::notesOf (ch[Chords::nameID].toString());
            if (pcs.isEmpty()) return;
            auto& um = edit().getUndoManager(); um.beginNewTransaction ("Put a chord"); touched();
            const auto at = toContent (a); selected.clear();
            std::set<int> done;
            for (int pc : pcs)
            {
                const int p = 60 + ((pc % 12) + 12) % 12;
                if (! done.insert (p).second) continue;
                te::MidiNote* there = nullptr;
                for (auto n : clip->getSequence().getNotes()) if (n->getNoteNumber() == p && std::abs ((n->getStartBeat() - at).inBeats()) < 0.01) there = n;
                if (there == nullptr) there = clip->getSequence().addNote (p, at, BeatDuration::fromBeats (jmin (b, clipEndBeat()) - a), lastVelocity, 0, &um);
                if (there != nullptr) selected.add (there->state);
            }
            if (! selected.isEmpty()) setNoteAnchor (selected.getFirst(), true);
            preview (60 + ((pcs[0] % 12) + 12) % 12);
            updateBar();
            return;
        }
    }

    //============================================================================== menus of the bar
    PopupMenu::Options under (Component& c) const { return PopupMenu::Options().withTargetComponent (&c); }
    void fillQuantizeMenu (PopupMenu& m)
    {
        m.addItem ("Quantize Now  (Q)", clip != nullptr, false, [this] { quantize(); });
        m.addItem ("Snap to the Grid", true, snapBtn.getToggleState(), [this] { snapBtn.setToggleState (! snapBtn.getToggleState(), dontSendNotification); Settings::get().setValue ("pr.snap", snapBtn.getToggleState()); });
        m.addSectionHeader ("Grid");
        for (int i : { 7, 1, 2, 3, 4, 5, 6 }) m.addItem (gridBox.getItemText (i - 1), true, gridBox.getSelectedId() == i, [this, i] { gridBox.setSelectedId (i, sendNotificationSync); });
        m.addSeparator();
        PopupMenu st, sw;
        for (int v : { 100, 90, 75, 50, 25 }) st.addItem (String (v) + " %", true, roundToInt (strength.getValue()) == v, [this, v] { strength.setValue (v, sendNotificationSync); });
        for (int v : { 50, 54, 58, 62, 66, 70, 75 }) sw.addItem (String (v) + " %" + (v == 50 ? "  (straight)" : v == 66 ? "  (triplet feel)" : ""), true, roundToInt (swing.getValue()) == v, [this, v] { swing.setValue (v, sendNotificationSync); });
        m.addSubMenu ("Strength  " + String (roundToInt (strength.getValue())) + " %", st);
        m.addSubMenu ("Swing  " + String (roundToInt (swing.getValue())) + " %", sw);
        if (quantText.isNotEmpty())                 // (midi-13) why a moved note does not move
        {
            m.addSeparator();
            m.addItem ("The Clip's Own Quantize Is On (" + quantText + "): Make It Real", [this] { makeQuantizeReal(); });
        }
    }
    void showQuantizeMenu() { PopupMenu m; fillQuantizeMenu (m); m.showMenuAsync (under (quantMenuB)); }
    void fillScaleMenu (PopupMenu& m)
    {
        const auto key = GlobalLanes::keyOf (project.getEdit());
        m.addItem (key.isEmpty() ? String (juce::CharPointer_UTF8 ("Choose the Project Key\xe2\x80\xa6")) : "Project Key: " + key + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")), onKeyMenu != nullptr, false, [this] { if (onKeyMenu) onKeyMenu(); });
        m.addSeparator();
        m.addItem ("Only Scale Notes (new and moved notes)", key.isNotEmpty(), lockBtn.getToggleState(), [this] { lockBtn.setToggleState (! lockBtn.getToggleState(), dontSendNotification); Prefs::S().set ("prScaleLock", lockBtn.getToggleState()); });
        m.addItem ("Darker Rows Outside the Scale", key.isNotEmpty(), scaleBtn.getToggleState(), [this] { scaleBtn.setToggleState (! scaleBtn.getToggleState(), dontSendNotification); repaint(); });
        m.addItem (selected.isEmpty() ? "Move All Notes onto the Scale" : "Move the Chosen Notes onto the Scale", key.isNotEmpty(), false, [this] { quantizeToScale(); });
    }
    void showScaleMenu() { PopupMenu m; fillScaleMenu (m); m.showMenuAsync (under (scaleMenuB)); }
    void showMoreMenu()
    {
        PopupMenu m, n, a, q, s, r, ch;
        if (clip != nullptr) { fillEditMenu (n); fillArpMenu (a); fillQuantizeMenu (q); fillScaleMenu (s); }
        for (int i = 0; i < 3; ++i) r.addItem (StringArray { "All", "Of the Scale", "Used" }[i], true, i == rowsMode, [this, i] { setRowsMode (i); });
        for (int i = 0; i < chordBox.getNumItems(); ++i) ch.addItem (chordBox.getItemText (i), true, chordBox.getSelectedItemIndex() == i, [this, i] { chordBox.setSelectedItemIndex (i, sendNotificationSync); repaint(); });
        m.addSubMenu ("Notes", n, clip != nullptr);
        m.addSubMenu ("Arpeggiator", a, clip != nullptr);
        m.addSubMenu ("Chord Stamp", ch);
        m.addSubMenu ("Quantize and Grid", q, clip != nullptr);
        m.addSubMenu ("Scale", s, clip != nullptr);
        m.addSeparator();
        m.addSubMenu ("Rows", r);
        m.addItem ("Fit  (Z)", clip != nullptr, false, [this] { fitView (! selected.isEmpty()); });
        m.addItem ("Other Tracks' Notes", true, ghostBtn.getToggleState(), [this] { ghostBtn.setToggleState (! ghostBtn.getToggleState(), dontSendNotification); Prefs::S().set ("prGhost", ghostBtn.getToggleState()); repaint(); });
        m.addItem ("Velocity Lane", true, velBtn.getToggleState(), [this] { velBtn.setToggleState (! velBtn.getToggleState(), dontSendNotification); resized(); repaint(); });
        m.addItem ("Bar over the Chosen Notes", true, Prefs::flag ("pr.bar"), [this] { Prefs::S().set ("pr.bar", ! Prefs::flag ("pr.bar")); updateBar(); });
        m.addItem ("Colour Notes by Velocity", true, Prefs::flag ("prVelColours"), [this] { Prefs::S().set ("prVelColours", ! Prefs::flag ("prVelColours")); repaint(); });
        m.showMenuAsync (under (moreB));
    }

public:
    // (tests)
    Rectangle<int> gridArea() const { return grid; }
    Point<int> placeOf (double beat, int pitch) const { return { roundToInt (beatToX (beat)), noteToY (pitch) + noteH / 2 }; }
    Point<int> gripPlace() const { return repeatGrip().getCentre().toInt(); }
    int rowsShown() const { return (int) rows.size(); }
    void chooseTool (int t) { tool = t; refreshHover(); }
    void chooseRows (int m) { setRowsMode (m); }
    bool barShown() { updateBar(); return noteBar.isVisible(); }
    double beatWidth() const { return pxPerBeat; }
    void debugSelect (double a, double b, int above) { selected.clear(); for (auto n : clip->getSequence().getNotes()) if (n->getStartBeat().inBeats() >= a && n->getStartBeat().inBeats() < b && n->getNoteNumber() > above) selected.add (n->state); updateBar(); repaint(); }
    // the mouse and the keys on a clip of its own (hook "rolltest")
    int selfTest (te::MidiClip& mc)
    {
        int fails = 0;
        auto ok = [&] (bool good, const String& what) { std::cout << "ROLL " << (good ? "ok " : "FAIL ") << what << std::endl; if (! good) ++fails; };
        const ModifierKeys none, cmd (ModifierKeys::commandModifier), alt (ModifierKeys::altModifier), shift (ModifierKeys::shiftModifier);
        auto mouse = [this] (std::vector<Point<int>> way, ModifierKeys m, int clicks = 1, ModifierKeys later = {}, bool right = false)
        {
            const auto t = Time::getCurrentTime(); auto src = Desktop::getInstance().getMainMouseSource();
            auto ev = [&] (Point<int> p, ModifierKeys k, bool dragged) { return MouseEvent (src, p.toFloat(), k.withFlags (right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier), MouseInputSource::defaultPressure, 0, 0, 0, 0, this, this, t, way[0].toFloat(), t, clicks, dragged); };
            mouseDown (ev (way[0], m, false));
            if (clicks == 2) mouseDoubleClick (ev (way[0], m, false));
            for (size_t i = 1; i < way.size(); ++i) mouseDrag (ev (way[i], later.getRawFlags() != 0 ? later : m, true));
            mouseUp (ev (way.back(), m, way.size() > 1));
        };
        auto notes = [&] { std::vector<std::array<double, 3>> v; for (auto n : mc.getSequence().getNotes()) v.push_back ({ n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), (double) n->getNoteNumber() }); std::sort (v.begin(), v.end()); return v; };
        auto text = [&] { String s; for (auto& n : notes()) s << "[" << String (n[0], 3) << " " << String (n[1], 3) << " " << (int) n[2] << "]"; return s; };
        auto is = [&] (std::vector<std::array<double, 3>> want, const String& what)
        {
            const auto v = notes(); bool same = v.size() == want.size();
            for (size_t i = 0; same && i < v.size(); ++i) for (int k = 0; k < 3; ++k) same = same && std::abs (v[i][(size_t) k] - want[i][(size_t) k]) < 1.0e-3;
            ok (same, what + (same ? String() : "  got " + text()));
        };
        auto& um = edit().getUndoManager();
        setClip (&mc); buildRows (true); fitView (false);
        const double c0 = clipStartBeat();
        auto at = [&] (double beat, int pitch, int dx = 3) { return placeOf (c0 + beat, pitch) + Point<int> (dx, 0); };
        gridBox.setSelectedId (3, sendNotificationSync); snapBtn.setToggleState (true, dontSendNotification); chordBox.setSelectedId (1); lockBtn.setToggleState (false, dontSendNotification);
        rowsMode = 0; buildRows (true); fitView (false); chooseTool (0); selected.clear();
        chooseLength (3);
        mouse ({ at (0, 60) }, none); is ({}, "arrow: a click on an empty place draws nothing");
        mouse ({ at (0, 60) }, cmd); is ({ { 0, 0.5, 60 } }, "Cmd + click: a note of the chosen length (1/8)");
        mouse ({ at (1, 62), at (1.5, 62), at (2, 62, 0) }, cmd); is ({ { 0, 0.5, 60 }, { 1, 1.0, 62 } }, "Cmd + drag: its length drawn");
        um.undo(); is ({ { 0, 0.5, 60 } }, "one Undo takes the drawn note"); um.redo();
        chooseTool (1); chooseLength (4);
        mouse ({ at (2, 64), at (2.6, 64), at (2.9, 64) }, alt); is ({ { 0, 0.5, 60 }, { 1, 1.0, 62 }, { 2, 0.25, 64 }, { 2.25, 0.25, 64 }, { 2.5, 0.25, 64 }, { 2.75, 0.25, 64 } }, "pencil, Option + drag: one on every step");
        ok (selected.size() == 4, "the four are chosen (" + String (selected.size()) + ")");
        um.undo(); is ({ { 0, 0.5, 60 }, { 1, 1.0, 62 } }, "one Undo takes all four");
        chooseTool (0);
        mouse ({ at (0.8, 59), at (0.1, 61) }, none); ok (selected.size() == 1, "arrow, drag: the note inside is chosen (" + String (selected.size()) + ")");
        ok (barShown(), "the bar is over it");
        transposeSelected (1); is ({ { 0, 0.5, 61 }, { 1, 1.0, 62 } }, "+1: only it"); transposeSelected (-1);
        const auto grip = gripPlace(); ok (! grip.isOrigin(), "the grip is there");
        { const auto to = Point<int> (at (2.0, 60, 0).x, grip.y); mouse ({ grip, grip.translated (12, 0), to }, none); }
        is ({ { 0, 0.5, 60 }, { 0.5, 0.5, 60 }, { 1, 0.5, 60 }, { 1, 1.0, 62 }, { 1.5, 0.5, 60 } }, "the grip: three repeats"); 
        um.undo(); is ({ { 0, 0.5, 60 }, { 1, 1.0, 62 } }, "one Undo takes the repeats");
        mouse ({ at (1, 62, 2), at (1.5, 62, 2) }, none); is ({ { 0, 0.5, 60 }, { 1.5, 0.5, 62 } }, "the left edge: begins later, ends where it did");
        mouse ({ at (2, 62, -3), at (3, 62, -3) }, none); is ({ { 0, 0.5, 60 }, { 1.5, 1.5, 62 } }, "the right edge: longer");
        mouse ({ at (2.2, 62), at (2.2, 62).translated (roundToInt (pxPerBeat * 0.1), 0) }, none, 1, shift); { const auto v = notes(); ok (v.size() == 2 && std::abs (v[1][0] - 1.6) < 0.03, "Shift during a drag: off the grid  " + text()); } um.undo();
        mouse ({ at (2.2, 62), at (2.45, 62), at (3.2, 65) }, alt); is ({ { 0, 0.5, 60 }, { 1.5, 1.5, 62 }, { 2.5, 1.5, 65 } }, "Option + drag: a copy");
        mouse ({ at (3, 65) }, none); mouse ({ at (3, 65) }, none, 2); is ({ { 0, 0.5, 60 }, { 1.5, 1.5, 62 } }, "double-click: deleted");
        mouse ({ at (3.5, 67) }, none); mouse ({ at (3.5, 67) }, none, 2); is ({ { 0, 0.5, 60 }, { 1.5, 1.5, 62 }, { 3.5, 1.5, 67 } }, "arrow, double-click on an empty place: a note");
        selected.clear(); for (auto n : mc.getSequence().getNotes()) selected.add (n->state); justDrawn = false;
        chooseLength (2); is ({ { 0, 1, 60 }, { 1.5, 1, 62 }, { 3.5, 1, 67 } }, "the length of the chosen notes"); scaleLengths (0.5); is ({ { 0, 0.5, 60 }, { 1.5, 0.5, 62 }, { 3.5, 0.5, 67 } }, "half as long");
        mouse ({ at (0.2, 60) }, none); ok (selected.size() == 1, "a click on one of several: only it (" + String (selected.size()) + ")");
        // the rows
        const auto keyWas = edit().state.getProperty ("maxKey");
        edit().state.setProperty ("maxKey", "Cm", nullptr);
        chooseRows (1); ok (rowsShown() >= 74 && rowsShown() < 80, "rows of the scale and the used ones (" + String (rowsShown()) + ")");
        for (int p : { 60, 62, 63, 65, 67 }) ok (yToNote (placeOf (0, p).y) == p, "row <-> pitch " + String (p));
        chooseTool (1); selected.clear(); chooseLength (4); mouse ({ at (2.5, 63) }, none); chooseTool (0); is ({ { 0, 0.5, 60 }, { 1.5, 0.5, 62 }, { 2.5, 0.25, 63 }, { 3.5, 0.5, 67 } }, "drawn on a folded row: its pitch"); um.undo();
        chooseRows (2); ok (rowsShown() == 3, "rows of the used pitches (" + String (rowsShown()) + ")");
        selected.clear(); for (auto n : mc.getSequence().getNotes()) if (n->getNoteNumber() == 67) selected.add (n->state);
        transposeSelected (12); ok (yToNote (placeOf (0, 79).y) == 79, "moved by the keys: its new row is there"); transposeSelected (-12);
        chooseRows (0); ok (rowsShown() == 128, "all rows");
        // velocity: a quick stroke over the lane reaches every note
        if (! velArea.isEmpty())
        {
            selected.clear(); const int top = velArea.getY() + 10, x0 = grid.getX() + 1;
            mouse ({ { x0, top }, { at (3.9, 60).x, top } }, none);
            bool all = true; for (auto n : mc.getSequence().getNotes()) all = all && n->getVelocity() > 115;
            ok (all, "velocity: one quick stroke, every note");
        }
        // the chord lane
        if (hasChords() && ! chordLane.isEmpty())
        {
            const int before = (int) notes().size();
            mouse ({ { roundToInt (beatToX (c0 + 0.5)), chordLane.getCentreY() } }, none, 2);
            ok ((int) notes().size() > before && selected.size() >= 3, "a chord put from the lane: " + String (selected.size()) + " notes");
            um.undo(); ok ((int) notes().size() == before, "and taken back");
        }
        if (! overview.isEmpty())
        {
            pxPerBeat = 400; startBeat = c0; const double was = startBeat;
            const int x = roundToInt (ovFrame().getCentreX()); mouse ({ { x, overview.getCentreY() }, { x + 40, overview.getCentreY() } }, none);
            ok (startBeat > was, "the small picture: dragged, the view goes along");
        }
        if (keyWas.isVoid()) edit().state.removeProperty ("maxKey", nullptr); else edit().state.setProperty ("maxKey", keyWas, nullptr);
        fitView (false); selected.clear(); for (auto n : mc.getSequence().getNotes()) if (n->getStartBeat().inBeats() > 1.0) selected.add (n->state);
        updateBar(); repaint();
        std::cout << "ROLL done failed=" << fails << std::endl;
        return fails;
    }
private:
    Array<juce::ValueTree> selected;
    std::optional<Rectangle<int>> lasso;
    Point<int> dragStart;
    int heldKey = -1, lastPreviewDelta = 0;
    int maSpecial = 0;          // (307) a new mouse action for this click / drag (MouseActions::Special)
    String maPlace;
    double lastPlayBeat = -1;

    bool doubleOnNote = false;
    enum class DragMode { none, move, resize, resizeLeft, draw, paint, repeat, erase, lasso, velocity, ruler, lane, overview };
    struct Orig { juce::ValueTree state; double start, length; int pitch; te::MidiNote* note = nullptr; };      // (note: only after resolveNotes)
    struct Drag { DragMode mode = DragMode::none; juce::ValueTree anchor; Array<Orig> orig; bool started = false, copies = false, drew = false; } drag;
    Array<juce::ValueTree> lassoBase;
    bool followHeld = false;
    String quantText;

    // (2026-12-26, midi-9) a click is not a drag: nothing moves before 4 pixels
    bool dragBegins (const MouseEvent& e)
    {
        if (drag.started) return true;
        if (! reallyDragged (e)) return false;
        drag.started = true;
        touched();
        if (drag.copies)                    // (app3-23)
        {
            auto& um = edit().getUndoManager();
            Array<Orig> now; Array<juce::ValueTree> made;
            juce::ValueTree mine;                   // the copy of the clicked note (2026-12-24: the first copy was taken, so a later note was stretched)
            for (auto& o : drag.orig)
                if (auto* n = noteFor (o.state))
                {
                    const bool mute = n->isMute();
                    if (auto* nn = clip->getSequence().addNote (n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(), n->getVelocity(), n->getColour(), &um))
                    {
                        if (o.state == drag.anchor) mine = nn->state;
                        made.add (nn->state); now.add ({ nn->state, o.start, o.length, o.pitch, nullptr });
                        if (mute) nn->setMute (true, &um);
                    }
                }
            if (! made.isEmpty()) { drag.orig = now; drag.anchor = mine.isValid() ? mine : made.getFirst(); selected = made; }
        }
        return true;
    }
    // (midi-42) the dragged notes, looked up once per mouse move (each one was searched in the whole list, and the list
    // sorted again after every note): a note kept from before is used only while it is still in the clip
    void resolveNotes()
    {
        auto& notes = clip->getSequence().getNotes();
        std::unordered_set<te::MidiNote*> live (notes.begin(), notes.end());
        for (auto& o : drag.orig)
            if (o.note == nullptr || live.count (o.note) == 0 || o.note->state != o.state) o.note = noteFor (o.state);
    }
    // (midi-25) notes of a chord player's clip changed by hand: the clip is his now, the chords do not write it again
    // (inside the edit's undo step)
    void touched()
    {
        if (clip == nullptr) return;
        // (2026-12-26, app3-2) the same for a clip of a Step Rack pattern: the next step clicked wiped his notes, and Undo did not bring them back
        if (PatternModel::detach (*clip) && onStatus) onStatus (clip->getName() + ": edited by hand, this clip does not follow the Step Rack any more");
        if (! clip->state.hasProperty (Players::playerID)) return;
        clip->state.removeProperty (Players::playerID, &edit().getUndoManager());
        if (onStatus) onStatus (clip->getName() + ": edited by hand, it does not follow the chord track any more");
    }

    // (midi-5) the copied notes: start from the first one
    struct ClipNote { int pitch; double start, length; int velocity; bool mute; };
    static std::vector<ClipNote>& noteClipboard() { static std::vector<ClipNote> v; return v; }
    void copyNotes()
    {
        if (selected.isEmpty()) return;
        std::vector<ClipNote> v; double first = 1.0e12;
        for (auto& s : selected)
            if (auto* n = noteFor (s)) { v.push_back ({ n->getNoteNumber(), n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getVelocity(), n->isMute() }); first = jmin (first, v.back().start); }
        for (auto& n : v) n.start -= first;
        noteClipboard() = std::move (v);
        if (onStatus) onStatus (String ((int) noteClipboard().size()) + (noteClipboard().size() == 1 ? " note" : " notes") + " copied - Cmd+V puts them at the playhead");
    }
    void pasteNotes()
    {
        const auto& v = noteClipboard();
        if (v.empty()) { if (onStatus) onStatus ("No notes copied yet"); return; }
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Paste notes"); touched();
        // at the playhead; the playhead is outside the clip: at the clip's start (notes outside are not heard)
        double at = edit().tempoSequence.toBeats (edit().getTransport().getPosition()).inBeats();
        if (at < clipStartBeat() - 1.0e-6 || at >= clipEndBeat() - 1.0e-6) at = clipStartBeat();
        const double from = toContent (at).inBeats();
        selected.clear();
        for (auto& n : v)
            if (auto* nn = clip->getSequence().addNote (n.pitch, BeatPosition::fromBeats (from + n.start), BeatDuration::fromBeats (n.length), n.velocity, 0, &um))
                { if (n.mute) nn->setMute (true, &um); selected.add (nn->state); }           // (2026-12-26, c6-9)
        growFor (selected);
        repaint();
    }

    // (2026-12-26, app3-14) notes put after the clip's end were silent: the clip gets longer, to the end of their bar, in the same undo step; at most up to
    // the next clip on the track. A loop repeats instead, and a note that only rings over the end changes nothing
    void growFor (const Array<juce::ValueTree>& notes)
    {
        if (clip == nullptr || clip->isLooping()) return;
        auto& ts = edit().tempoSequence;
        const double end = clipEndBeat();
        double want = end;
        for (auto& s : notes)
            if (auto* n = noteFor (s))
                if (const double a = fromContent (n->getStartBeat().inBeats()), z = a + n->getLengthBeats().inBeats(); a > end - 1.0e-4)
                    want = jmax (want, Tools::barAtBeat (ts, a).end, z > a + 0.1 ? Tools::barAtBeat (ts, z - 0.05).end : 0.0);
        if (want <= end + 1.0e-6) return;
        const auto was = clip->getPosition().getEnd(), full = ts.toTime (BeatPosition::fromBeats (want));
        auto to = full;
        if (auto* t = clip->getClipTrack())
            for (auto* o : t->getClips())
                if (const auto at = o->getPosition().getStart(); o != clip.get() && at >= was - te::TimeDuration::fromSeconds (1.0e-4)) to = jmin (to, at);
        if (to > was + te::TimeDuration::fromSeconds (1.0e-4)) clip->setEnd (to, true);
        if (to >= full) return;
        int silent = 0;
        for (auto& s : notes) if (auto* n = noteFor (s)) if (fromContent (n->getStartBeat().inBeats()) > clipEndBeat() - 1.0e-4) ++silent;
        if (silent > 0 && onStatus) onStatus (String (silent) + (silent == 1 ? " note is" : " notes are") + " after the clip's end and not heard: another clip begins there");
    }

    // (midi-45) small tools for the selected notes (or all)
    void showEditMenu (bool atMouse = false)
    {
        if (clip == nullptr) return;
        PopupMenu m;
        fillEditMenu (m);
        m.showMenuAsync (atMouse ? PopupMenu::Options().withTargetComponent (this).withMousePosition() : PopupMenu::Options().withTargetComponent (noteBar.isVisible() ? (Component*) &noteBar : (Component*) &moreB));
    }
    void fillEditMenu (PopupMenu& m)
    {
        auto sp = SafePointer<PianoRoll> (this);
        const bool some = ! selected.isEmpty();
        bool allMute = some;
        for (auto& s : selected) if (auto* n = noteFor (s)) allMute = allMute && n->isMute();
        m.addItem ("Delete", some, false, [sp] { if (sp != nullptr) sp->keyPressed (KeyPress (KeyPress::deleteKey)); });
        m.addItem (allMute ? "Unmute" : "Mute", some, false, [sp, allMute]
        {
            if (sp == nullptr || sp->clip == nullptr) return;
            auto& um = sp->edit().getUndoManager();
            um.beginNewTransaction (allMute ? "Unmute notes" : "Mute notes"); sp->touched();
            for (auto& s : sp->selected) if (auto* n = sp->noteFor (s)) n->setMute (! allMute, &um);
            sp->repaint();
        });
        m.addItem (String (juce::CharPointer_UTF8 ("Numbers\xe2\x80\xa6 (place, length, pitch, velocity)")), some, false, [sp] { if (sp != nullptr) sp->showNumbers(); });
        m.addSeparator();
        m.addItem ("Cut", some, false, [sp] { if (sp != nullptr) sp->keyPressed (KeyPress ('X', ModifierKeys::commandModifier, 0)); });
        m.addItem ("Copy", some, false, [sp] { if (sp != nullptr) sp->copyNotes(); });
        m.addItem ("Paste at the playhead", ! noteClipboard().empty(), false, [sp] { if (sp != nullptr && sp->clip != nullptr) sp->pasteNotes(); });
        m.addSeparator();
        m.addItem ("Legato (each note up to the next)", [sp] { if (sp != nullptr) sp->editNotes (0); });
        m.addItem ("Length = grid", [sp] { if (sp != nullptr) sp->editNotes (1); });
        m.addItem ("Quantize the lengths (ends onto the grid)", [sp] { if (sp != nullptr) sp->editNotes (3); });
        m.addItem ("Humanize (time and velocity)", [sp] { if (sp != nullptr) sp->editNotes (2); });
        m.addSeparator();
        m.addItem ("Select every note of the same pitch", ! selected.isEmpty(), false, [sp]
        {
            if (sp == nullptr || sp->clip == nullptr) return;
            std::set<int> pitches;
            for (auto& s : sp->selected) if (auto* n = sp->noteFor (s)) pitches.insert (n->getNoteNumber());
            for (auto n : sp->clip->getSequence().getNotes()) if (pitches.count (n->getNoteNumber()) > 0) sp->selected.addIfNotAlreadyThere (n->state);
            sp->repaint();
        });
        if (clip->hasAnyTakes())                 // (midi-44: a cycle recorded with "New take")
        {
            PopupMenu takes;
            for (int i = 0; i < clip->getNumTakes (true); ++i)
                takes.addItem ("Take " + String (i + 1), true, i == clip->getCurrentTake(), [sp, i]
                {
                    if (sp == nullptr || sp->clip == nullptr) return;
                    sp->edit().getUndoManager().beginNewTransaction ("Choose take " + String (i + 1));
                    sp->selected.clear(); sp->drag = {};
                    sp->clip->setCurrentTake (i); sp->repaint();
                });
            m.addSubMenu ("Takes", takes);
        }
    }
    void editNotes (int what)
    {
        if (clip == nullptr) return;
        struct N { te::MidiNote* note; double start, len; };
        std::vector<N> v;
        for (auto& s : selectionOrAll()) if (auto* n = noteFor (s)) v.push_back ({ n, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats() });
        if (v.empty()) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction (what == 0 ? "Legato" : what == 1 ? "Length = grid" : what == 3 ? "Quantize lengths" : "Humanize"); touched();
        const double off = contentToEditOffset();
        std::sort (v.begin(), v.end(), [] (const N& a, const N& b) { return a.start < b.start; });
        const auto t = clip->getPosition().getStart();
        const double tenMs = 0.01 * edit().tempoSequence.getBpmAt (t) / 60.0 * Tools::beatsPerQuarter (edit().tempoSequence, t);
        Random rnd;
        for (size_t i = 0; i < v.size(); ++i)
        {
            double start = v[i].start, len = v[i].len;
            if (what == 0) { for (size_t k = i + 1; k < v.size(); ++k) if (v[k].start > start + 0.02) { len = v[k].start - start; break; } }
            else if (what == 1) len = gridBeats (start + off);
            else if (what == 3)
            {
                const double end = Tools::snapInBar (edit().tempoSequence, start + len + off, gridStep (start + len + off), false) - off;
                len = end > start + 0.01 ? end - start : gridBeats (start + off);
            }
            else
            {
                start = jmax (0.0, start + (rnd.nextDouble() * 2.0 - 1.0) * tenMs);
                v[i].note->setVelocity (jlimit (1, 127, v[i].note->getVelocity() + rnd.nextInt (13) - 6), &um);
            }
            v[i].note->setStartAndLength (BeatPosition::fromBeats (start), BeatDuration::fromBeats (len), &um);
        }
        repaint();
    }

    // (midi-45) the selected notes as numbers: one note - bar, beat, length, pitch, velocity; several - length and velocity
    void showNumbers()
    {
        if (clip == nullptr || selected.isEmpty()) return;
        auto* n = noteFor (selected.getFirst());
        if (n == nullptr) return;
        const bool one = selected.size() == 1;
        const double at = fromContent (n->getStartBeat().inBeats());
        const auto bar = Tools::barAtBeat (edit().tempoSequence, at);
        auto num = [] (double v) { return String (v, 4).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
        auto* w = new AlertWindow (one ? String ("Note") : String (selected.size()) + " notes", one ? "" : "Every selected note gets what is written; an empty field changes nothing", MessageBoxIconType::NoIcon);
        if (one)
        {
            w->addTextEditor ("bar", String (bar.number), "Bar");
            w->addTextEditor ("beat", num (at - bar.start + 1.0), "Beat (1 = the first, 2.5 = half a beat after the second)");
            w->addTextEditor ("pitch", noteLabel (n->getNoteNumber()), "Pitch (a name or 0 - 127)");
        }
        w->addTextEditor ("length", one ? num (n->getLengthBeats().inBeats()) : String(), "Length in beats");
        w->addTextEditor ("vel", one ? String (n->getVelocity()) : String(), "Velocity (1 - 127)");
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([w, one, sp = SafePointer<PianoRoll> (this), notes = selected, c = clip] (int r)
        {
            if (r != 1 || sp == nullptr || sp->clip != c) return;
            auto field = [w] (const char* id) { return w->getTextEditorContents (id).trim().replaceCharacter (',', '.'); };
            auto& um = sp->edit().getUndoManager();
            um.beginNewTransaction ("Note numbers"); sp->touched();
            for (auto& s : notes)
                if (auto* note = sp->noteFor (s))
                {
                    double start = note->getStartBeat().inBeats(), len = note->getLengthBeats().inBeats();
                    if (one)
                    {
                        auto& ts = sp->edit().tempoSequence;
                        const int b = field ("bar").getIntValue(); const double beat = field ("beat").getDoubleValue();
                        if (b >= 1 && beat >= 1.0)
                        {
                            const double barStart = ts.toBeats (ts.toTime (te::tempo::BarsAndBeats { b - 1, te::BeatDuration() })).inBeats();
                            start = jmax (0.0, sp->toContentDelta (barStart + beat - 1.0));
                        }
                        if (const int p = noteFromText (field ("pitch")); p >= 0) note->setNoteNumber (p, &um);
                    }
                    if (const double l = field ("length").getDoubleValue(); l > 0.0) len = jmax (0.01, l);
                    note->setStartAndLength (BeatPosition::fromBeats (start), BeatDuration::fromBeats (len), &um);
                    if (const int v = field ("vel").getIntValue(); v > 0) note->setVelocity (jlimit (1, 127, v), &um);
                }
            sp->growFor (notes);
            sp->repaint();
        }), true);
    }
    // "C3", "Eb2", "F#-1" or "60" -> the note, -1 = neither
    static int noteFromText (const String& t)
    {
        if (t.isNotEmpty() && t.containsOnly ("0123456789")) return t.getIntValue() < 128 ? t.getIntValue() : -1;
        static const String letters ("C D EF G A B");
        const int pc = t.isEmpty() ? -1 : letters.indexOfChar (CharacterFunctions::toUpperCase (t[0]));
        if (pc < 0 || t[0] == ' ') return -1;
        const int shift = t[1] == '#' ? 1 : t[1] == 'b' ? -1 : 0;
        const auto oct = t.substring (shift != 0 ? 2 : 1);
        if (oct.isEmpty() || ! oct.containsOnly ("-0123456789")) return -1;
        const int n = (oct.getIntValue() + 5 - Prefs::middleC()) * 12 + pc + shift;
        return isPositiveAndBelow (n, 128) ? n : -1;
    }

    //==============================================================================
    // (2026-12-26, midi-43) the lane under the notes: velocity (-1), or a controller of the clip: 64 pedal, 1 mod wheel, pitch bend ...
    // Pedal: drag over the upper half = down for that stretch, over the lower half = up. The others: draw the curve. Right-click /
    // drag, or Option: takes the points away.
    int lane = Settings::get().getIntValue ("pr.lane", -1);
    double laneFrom = 0, laneTo = 0, lanePass = 0; float laneValue = 0; bool laneErase = false;
    Rectangle<int> laneName() const { return velArea.isEmpty() ? Rectangle<int>() : velArea.withX (keys.getX()).withWidth (keyW); }
    static constexpr int pedal = 64, bend = te::MidiControllerEvent::pitchWheelType, pressure = te::MidiControllerEvent::channelPressureType;
    static String laneText (int type) { return type < 0 ? String ("Velocity") : type == pedal ? String ("Sustain") : type == 1 ? String ("Mod wheel") : type == bend ? String ("Pitch bend")
                                             : type == pressure ? String ("Pressure") : te::MidiControllerEvent::getControllerTypeName (type); }
    // 0..1 <-> the engine's 14 bits (a CC in the upper 7)
    static int laneToEngine (int type, float v) { return type == bend ? jlimit (0, 16383, roundToInt (v * 16383.0f)) : jlimit (0, 127, roundToInt (v * 127.0f)) << 7; }
    static float laneFromEngine (int type, int v) { return type == bend ? (float) v / 16383.0f : (float) (v >> 7) / 127.0f; }
    float laneAt (double contentBeat) const
    {
        float v = lane == bend ? 0.5f : 0.0f;
        for (auto e : clip->getSequence().getControllerEvents())
            if (e->getType() == lane) { if (e->getBeatPosition().inBeats() > contentBeat + 1.0e-6) break; v = laneFromEngine (lane, e->getControllerValue()); }
        return v;
    }
    void laneClear (double a, double b)
    {
        std::vector<te::MidiControllerEvent*> gone;
        for (auto e : clip->getSequence().getControllerEvents())
            if (e->getType() == lane && e->getBeatPosition().inBeats() >= a - 1.0e-6 && e->getBeatPosition().inBeats() < b - 1.0e-6) gone.push_back (e);
        if (! gone.empty()) touched();
        for (auto e : gone) clip->getSequence().removeControllerEvent (*e, &edit().getUndoManager());
    }
    void laneSet (double at, float v) { clip->getSequence().addControllerEvent (BeatPosition::fromBeats (jmax (0.0, at)), lane, laneToEngine (lane, v), &edit().getUndoManager()); }
    float laneMouse (const MouseEvent& e) const { return jlimit (0.0f, 1.0f, (float) (velArea.getBottom() - 4 - e.y) / (float) (velArea.getHeight() - 10)); }
    double laneStep() const { return jlimit (1.0 / 64.0, 1.0, 3.0 / pxPerBeat); }      // (a point every three pixels)

    // (2026-12-26, c6-2) in a looped clip the lane stays in the pass that was pressed: over the seam the place jumped back to the loop's start and
    // the whole loop was wiped
    double laneContent (double editBeat) const
    {
        const double c = toContentDelta (editBeat) - lanePass, ll = loopLen();
        return ll > 0.0 ? jlimit (loopStart(), loopStart() + ll, c) : jmax (0.0, c);
    }
    void laneDown (const MouseEvent& e)
    {
        drag.mode = DragMode::lane; drag.started = false;
        laneErase = e.mods.isPopupMenu() || e.mods.isAltDown();
        laneValue = laneMouse (e);
        if (! laneErase && lane != bend && lane != pedal) laneValue = jmax (0.0f, laneValue);
        const double x = xToBeat (e.x);
        laneFrom = laneTo = toContent (lane == pedal && ! laneErase ? snap (x, true) : x, &lanePass).inBeats();
        if (! laneErase) touched();
        if (lane == pedal && ! laneErase) laneTo = laneFrom + gridBeats();
        else laneDrag (e);
        repaint();
    }
    void laneDrag (const MouseEvent& e)
    {
        const double at = laneContent (jmax (0.0, xToBeat (e.x)));
        if (laneErase)
        {
            const double r = 5.0 / pxPerBeat;
            laneClear (jmin (laneTo, at) - r, jmax (laneTo, at) + r);
            laneTo = at;
        }
        else if (lane == pedal)
        {
            // (written when the button is let go)
            laneTo = jmax (laneFrom + gridBeats(), laneContent (snap (xToBeat (e.x), false)));
        }
        else
        {
            const float v = laneMouse (e);
            const double step = laneStep(), a = std::floor (jmin (laneTo, at) / step) * step, b = std::floor (jmax (laneTo, at) / step) * step + step;
            const double from = laneTo; const float fromV = laneValue;
            laneClear (a, b);
            const double end = loopLen() > 0.0 ? jmin (b, loopStart() + loopLen()) : b;           // (nothing after the loop's end)
            for (double x = a; x < end - 1.0e-9; x += step)
                laneSet (x, std::abs (at - from) < step ? v : fromV + (v - fromV) * (float) jlimit (0.0, 1.0, (x - from) / (at - from)));
            laneTo = at; laneValue = v;
        }
        repaint();
    }
    void laneUp()
    {
        if (laneErase || lane != pedal || laneTo <= laneFrom) return;
        // (c6-2) up to the loop's end: the pedal comes up just before it (what stands on the end itself is not played, it would stay down)
        if (loopLen() > 0.0) laneTo = jmax (laneFrom + 1.0e-3, jmin (laneTo, loopStart() + loopLen() - 1.0 / 64.0));
        const float after = laneAt (laneTo), before = laneAt (laneFrom - 1.0e-4);
        const bool down = laneValue >= 0.5f;
        laneClear (laneFrom, laneTo + 1.0e-3);
        if ((before >= 0.5f) != down || ! down) { if ((before >= 0.5f) != down) laneSet (laneFrom, down ? 1.0f : 0.0f); }
        if ((after >= 0.5f) != down) laneSet (laneTo, after >= 0.5f ? 1.0f : 0.0f);
        repaint();
    }
    void showLaneMenu()
    {
        std::set<int> have;
        for (auto e : clip->getSequence().getControllerEvents()) have.insert (e->getType());
        PopupMenu m;
        auto sp = SafePointer<PianoRoll> (this);
        auto add = [&] (int type)
        {
            m.addItem (laneText (type) + (type >= 0 && have.count (type) > 0 ? "  *" : ""), true, lane == type, [sp, type] { if (sp != nullptr) { sp->lane = type; Settings::get().setValue ("pr.lane", type); sp->repaint(); } });
        };
        for (int t : { -1, pedal, 1, bend, pressure }) add (t);
        for (int t : have) if (t != pedal && t != 1 && t != bend && t != pressure && t < 128) add (t);
        m.addSeparator();
        if (lane >= 0)
            m.addItem ("Delete all " + laneText (lane) + " in this clip", have.count (lane) > 0, false, [sp]
            {
                if (sp == nullptr || sp->clip == nullptr) return;
                sp->edit().getUndoManager().beginNewTransaction ("Delete " + laneText (sp->lane)); sp->touched();
                sp->laneClear (-1.0e9, 1.0e9); sp->repaint();
            });
        m.addItem ("* = there is some in this clip", false, false, [] {});
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (laneName().withHeight (18))));
    }
    void paintLane (Graphics& g)
    {
        auto& c = P();
        g.setColour (c.bg0); g.fillRect (velArea);
        g.setColour (c.line); g.fillRect (velArea.getX(), velArea.getY(), velArea.getWidth(), 1);
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (velArea.withLeft (grid.getX()));
        const float bottom = (float) velArea.getBottom() - 4.0f, high = (float) velArea.getHeight() - 10.0f;
        auto yOf = [&] (float v) { return bottom - v * high; };
        const auto col = Colour (0xff9aa0a8);                 // (neutral grey: a controller has no colour of its own)
        if (lane == bend) { g.setColour (c.text3.withAlpha (0.4f)); g.fillRect ((float) velArea.getX(), yOf (0.5f), (float) velArea.getWidth(), 1.0f); }
        const double off = contentToEditOffset(), from = loopLen() > 0.0 ? loopStart() : 0.0, end = loopLen() > 0.0 ? from + loopLen() : clipEndBeat() - off;
        double x = from; float v = laneAt (from);
        const float base = lane == bend ? yOf (0.5f) : bottom;
        auto piece = [&] (double a, double b, float val)
        {
            const float x1 = beatToX (a + off), x2 = beatToX (jmin (b, end) + off);
            if (x2 <= x1 || x2 < (float) velArea.getX() || x1 > (float) velArea.getRight()) return;
            const float y = yOf (val);
            g.setColour (col.withAlpha (0.28f)); g.fillRect (x1, jmin (y, base), x2 - x1, std::abs (base - y));
            g.setColour (col); g.fillRect (x1, y - 0.75f, x2 - x1, 1.5f);
        };
        for (auto e : clip->getSequence().getControllerEvents())
        {
            if (e->getType() != lane) continue;
            const double b = e->getBeatPosition().inBeats();
            if (b <= from) continue;
            if (b >= end) break;
            piece (x, b, v);
            x = b; v = laneFromEngine (lane, e->getControllerValue());
        }
        piece (x, end, v);
        if (drag.mode == DragMode::lane && lane == pedal && ! laneErase)
        {
            g.setColour (Colours::white.withAlpha (0.25f));
            g.fillRect (beatToX (laneFrom + off), laneValue >= 0.5f ? yOf (1.0f) : yOf (0.5f), (float) ((laneTo - laneFrom) * pxPerBeat), high * 0.5f);
        }
    }

    // (midi-13) the clip's own Quantize moves what is heard, not the notes: written into the notes here
    void makeQuantizeReal()
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Make quantize real"); touched();
        auto& q = clip->getQuantisation();
        const double off = contentToEditOffset();
        std::vector<std::pair<te::MidiNote*, double>> to;
        for (auto n : clip->getSequence().getNotes())
            to.push_back ({ n, jmax (0.0, q.roundBeatToNearest (BeatPosition::fromBeats (n->getStartBeat().inBeats() + off)).inBeats() - off) });
        for (auto& t : to) t.first->setStartAndLength (BeatPosition::fromBeats (t.second), t.first->getLengthBeats(), &um);
        q.setType ("(none)");
        repaint();
    }

    te::Edit& edit() { return project.getEdit(); }
    te::AudioTrack* audioTrack() { return clip ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr; }

    // ---- coordinates (x axis = edit beats, notes stored in clip content beats)
    double clipStartBeat() const { return clip->edit.tempoSequence.toBeats (clip->getPosition().getStart()).inBeats(); }
    double clipEndBeat() const   { return clip->edit.tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats(); }
    double contentToEditOffset() const
    {
        // edit beat = content beat + offset (constant within a clip)
        auto t0 = clip->getTimeOfContentBeat (BeatPosition());
        const double at = clip->edit.tempoSequence.toBeats (t0).inBeats(), ll = loopLen();
        if (ll <= 0.0) return at;
        // (2026-12-26, midi-3) a loop plays from its own start; edited is the pass at the clip's start
        return at - loopStart() + std::floor (jmax (0.0, clip->getOffsetInBeats().inBeats()) / ll + 1.0e-6) * ll;
    }
    double loopLen() const   { return clip->isLooping() ? jmax (0.0, clip->getLoopLengthBeats().inBeats()) : 0.0; }
    double loopStart() const { return clip->isLooping() ? clip->getLoopStartBeats().inBeats() : 0.0; }
    // a beat of the song -> of the clip's content; in a later pass of a loop: the note that is repeated there (pass: how far later)
    BeatPosition toContent (double editBeat, double* pass = nullptr) const
    {
        double c = editBeat - contentToEditOffset(), later = 0;
        if (const double ll = loopLen(); ll > 0.0)
        {
            later = jmax (0.0, std::floor ((c - loopStart()) / ll + 1.0e-6)) * ll;
            c = jmax (loopStart(), c - later);
        }
        if (pass != nullptr) *pass = later;
        return BeatPosition::fromBeats (jmax (0.0, c));
    }
    // the later passes of a note in a looped clip that are on the screen: fn (beats later, from, to), song beats
    template <typename Fn> void eachRepeat (const te::MidiNote& n, Fn&& fn) const
    {
        const double ll = loopLen();
        if (ll <= 1.0e-3) return;
        const double ls = loopStart(), b = jmax (ls, n.getStartBeat().inBeats()), e = jmin (ls + ll, n.getEndBeat().inBeats());
        if (e <= b) return;
        const double off = contentToEditOffset(), end = jmin (clipEndBeat(), xToBeat (grid.getRight()));
        for (double k = jmax (1.0, std::floor ((startBeat - off - e) / ll)); off + b + k * ll < end; k += 1.0)
            fn (k * ll, off + b + k * ll, jmin (clipEndBeat(), off + e + k * ll));
    }
    bool outsideLoop (const te::MidiNote& n) const
    {
        const double ll = loopLen();
        return ll > 0.0 && (n.getEndBeat().inBeats() <= loopStart() + 1.0e-6 || n.getStartBeat().inBeats() >= loopStart() + ll - 1.0e-6);
    }
    double toContentDelta (double editBeat) const  { return editBeat - contentToEditOffset(); }
    double fromContent (double contentBeat) const  { return contentBeat + contentToEditOffset(); }

    float beatToX (double b) const  { return (float) (grid.getX() + (b - startBeat) * pxPerBeat); }
    double xToBeat (int x) const    { return startBeat + (x - grid.getX()) / pxPerBeat; }
    int noteToY (int n) const       { return grid.getY() + roundToInt (rowPos (n) * noteH) - scrollY; }
    int yToNote (int y) const       { return rows[(size_t) jlimit (0, (int) rows.size() - 1, (int) std::floor ((y - grid.getY() + scrollY) / (double) noteH))]; }

    // the grid in the engine's beats; "Bar" = 0 (the bar lines themselves)
    // (2026-12-26, midi-7) a 1/8 is an eighth note in 6/8 too, where the engine's beat is an eighth
    // (app3-21) at: a beat of the song; the signature there counts, not the one at the clip's start (< 0)
    double perAt (double at) const { return clip == nullptr ? 1.0 : Tools::beatsPerQuarter (clip->edit.tempoSequence, at < 0.0 ? clip->getPosition().getStart() : clip->edit.tempoSequence.toTime (BeatPosition::fromBeats (at + 1.0e-6))); }
    double gridStep (double at = -1.0) const
    {
        const double steps[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0, 0.0 };
        const double q = steps[jlimit (0, 6, gridBox.getSelectedId() - 1)];
        return q * perAt (at);
    }
    double gridBeats (double at = -1.0) const
    {
        if (const double s = gridStep (at); s > 0.0) return s;
        if (clip == nullptr) return 4.0;
        const auto bar = Tools::barAtBeat (clip->edit.tempoSequence, at < 0.0 ? clipStartBeat() : at);
        return jmax (0.25, bar.end - bar.start);
    }

    double snap (double editBeat, bool floorIt) const
    {
        if (! snapOn() || clip == nullptr) return editBeat;
        return Tools::snapInBar (clip->edit.tempoSequence, editBeat, gridStep (jmax (0.0, editBeat)), floorIt);      // (midi-6: the bars of the time signature)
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

    // (midi-4) the note under the mouse, also where a loop repeats it (pass: how many beats later than the note itself)
    te::MidiNote* noteAt (Point<float> p, double* pass = nullptr) const
    {
        if (pass != nullptr) *pass = 0;
        if (clip == nullptr) return nullptr;
        auto& notes = clip->getSequence().getNotes();
        te::MidiNote* silent = nullptr;
        for (int i = notes.size(); --i >= 0;)
            if (noteRect (*notes[i]).contains (p))
            {
                if (! outsideLoop (*notes[i])) return notes[i];
                if (silent == nullptr) silent = notes[i];
            }
        if (loopLen() > 0.0)
            for (int i = notes.size(); --i >= 0;)
            {
                double found = -1;
                const int y = noteToY (notes[i]->getNoteNumber());
                if (p.y < (float) y || p.y >= (float) (y + noteH)) continue;
                eachRepeat (*notes[i], [&] (double later, double from, double to) { if (p.x >= beatToX (from) && p.x < jmax (beatToX (from) + 3.0f, beatToX (to))) found = later; });
                if (found >= 0) { if (pass != nullptr) *pass = found; return notes[i]; }
            }
        return silent;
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
        touched();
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
        auto off = contentToEditOffset();
        auto& ts = edit().tempoSequence;
        for (auto& s : selectionOrAll())
            if (auto* n = noteFor (s))
            {
                const double at = n->getStartBeat().inBeats() + off, gb = gridStep (jmax (0.0, at));        // (0 = to the bar lines)
                double to;
                if (gb <= 0.0 || swing.getValue() <= 50.0) to = Tools::snapInBar (ts, at, gb, false);
                else
                {
                    // pairs of steps: the second one comes at the swing's share of the pair
                    const double pair = 2.0 * gb, base = Tools::snapInBar (ts, at, pair, true);
                    to = base;
                    // (2026-12-26, app3-11) in 3/4, 7/8 ... the last pair of a bar does not fit: its places end at the bar line, which is one of them
                    const double bar = Tools::barAtBeat (ts, at).end;
                    for (double c : { base + pair * swing.getValue() / 100.0, jmin (bar, base + pair) }) if (c <= bar + 1.0e-6 && std::abs (c - at) < std::abs (to - at)) to = c;
                }
                auto start = at + (to - at) * strength.getValue() / 100.0 - off;
                if (std::abs (start - n->getStartBeat().inBeats()) < 1.0e-9) continue;
                touched();                      // (2026-12-26, c6-8: only when a note moves)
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
                    if (n->getNoteNumber() - d >= 0 && inScale (n->getNoteNumber() - d)) { touched(); n->setNoteNumber (n->getNoteNumber() - d, &um); break; }
                    if (n->getNoteNumber() + d < 128 && inScale (n->getNoteNumber() + d)) { touched(); n->setNoteNumber (n->getNoteNumber() + d, &um); break; }
                }
        repaint();
    }

    // Arpeggiator: every chord (notes starting together) becomes a run of single notes
    void arpeggiate (int pattern, double rate, int octaves)
    {
        if (clip == nullptr) return;
        auto& um = edit().getUndoManager();
        um.beginNewTransaction ("Arpeggiate");
        rate *= Tools::beatsPerQuarter (edit().tempoSequence, clip->getPosition().getStart());      // (midi-7: 1/8 is an eighth note in 6/8 too)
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
            touched();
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

    void fillArpMenu (PopupMenu& m)
    {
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
    }

    void velocityDrag (const MouseEvent& e)
    {
        drag.mode = DragMode::velocity;
        auto& um = edit().getUndoManager();
        auto valueAt = [this] (int y) { return jlimit (1, 127, roundToInt (127.0 * (velArea.getBottom() - 4 - y) / (velArea.getHeight() - 14))); };
        // (2026-12-27) from where the mouse was to where it is: a quick stroke skipped the notes between
        const bool first = e.getDistanceFromDragStart() == 0 && ! e.mouseWasDraggedSinceMouseDown();
        const Point<int> a = first ? e.getPosition() : velLast, b = e.getPosition();
        velLast = b;
        lastVelocity = valueAt (b.y);
        const auto useSel = ! selected.isEmpty();
        const float lo = (float) jmin (a.x, b.x), hi = (float) jmax (a.x, b.x), bw = velBarW();
        for (auto n : clip->getSequence().getNotes())
        {
            const float x = noteRect (*n).getX() + bw * 0.5f;
            if (x < lo - bw * 0.5f - 3.0f || x > hi + bw * 0.5f + 3.0f || (useSel && ! selected.contains (n->state))) continue;
            const float t = b.x == a.x ? 1.0f : jlimit (0.0f, 1.0f, (x - (float) a.x) / (float) (b.x - a.x));
            touched(); n->setVelocity (valueAt (roundToInt ((float) a.y + t * (float) (b.y - a.y))), &um);
        }
        repaint();
    }
    Point<int> velLast;
    float velBarW() const { return (float) jlimit (4.0, 14.0, pxPerBeat * 0.14); }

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
        const auto key = GlobalLanes::keyOf (project.getEdit());
        if (key.isEmpty()) return true;              // (2026-12-26, ui-21: no key was set - Scale lock bent the notes to C minor)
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
        const auto key = GlobalLanes::keyOf (project.getEdit());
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
        g.setColour (light ? Colour (0xff1d1d1d) : Colour (0xff0f0f0f)); g.fillRect (grid);
        const bool folded = rows.size() < 128;
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const int n = rows[(size_t) i];
            auto y = noteToY (n);
            if (y > grid.getBottom() || y + noteH < grid.getY()) continue;
            auto row = folded ? (i % 2 != 0 ? (light ? Colour (0xff1f1f1f) : Colour (0xff141414)) : (light ? Colour (0xff262626) : Colour (0xff1e1e1e))) : light ? (isBlack (n) ? Colour (0xff1d1d1d) : Colour (0xff262626)) : (isBlack (n) ? Colour (0xff0f0f0f) : Colour (0xff202020));
            if (! folded && scaleBtn.getToggleState() && ! inScale (n)) row = row.darker (light ? 0.12f : 0.25f);
            g.setColour (row); g.fillRect (grid.getX(), y, grid.getWidth(), noteH);
            g.setColour (Colours::white.withAlpha (n % 12 == 0 ? 0.13f : 0.02f));
            g.fillRect (grid.getX(), y + noteH - 1, grid.getWidth(), 1);
        }

        // outside-clip shading
        auto cs = beatToX (clipStartBeat()), ce = beatToX (clipEndBeat());
        g.setColour (Colours::black.withAlpha (0.28f));
        g.fillRect (Rectangle<float> ((float) grid.getX(), (float) grid.getY(), jmax (0.0f, cs - grid.getX()), (float) grid.getHeight()));
        g.fillRect (Rectangle<float> (ce, (float) grid.getY(), jmax (0.0f, (float) grid.getRight() - ce), (float) grid.getHeight()));

        // a looped clip: the notes outside its loop are not heard (the first pass shows them)
        if (const double ll = loopLen(); ll > 0.0)
        {
            const auto la = beatToX (contentToEditOffset() + loopStart()), lb = beatToX (contentToEditOffset() + loopStart() + ll);
            g.setColour (Colours::white.withAlpha (0.30f));
            for (auto x : { la, lb }) if (x > cs + 1.0f && x < ce - 1.0f) g.fillRect (PlayheadLook::snap (g, x), (float) grid.getY(), 1.0f, (float) grid.getHeight());
        }

        // (2026-12-26, midi-6) bar by bar, in the song's time signature (a bar was always four beats)
        for (auto& bar : Tools::barsBetween (edit().tempoSequence, startBeat, xToBeat (grid.getRight())))
        {
            const auto gb = gridStep (bar.start);                 // (app3-21)
            for (double b = bar.start; b < bar.end - 1.0e-6 && beatToX (b) < grid.getRight(); b += gb > 0.0 ? gb : bar.end - bar.start)
            {
                auto x = PlayheadLook::snap (g, beatToX (b));
                if (x < (float) grid.getX() - 1.0f) continue;
                const bool isBar = b == bar.start, isBeat = std::abs (b - std::round (b)) < 1.0e-4;
                g.setColour (Colours::white.withAlpha (isBar ? 0.18f : isBeat ? 0.12f : 0.07f));
                g.fillRect (x, (float) grid.getY(), 1.0f, (float) grid.getHeight());
            }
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
                for (int n : rows)
                {
                    auto pc = n % 12;
                    bool tone = false, root = false;
                    for (int i = 0; i < notes.size(); ++i)
                        if ((notes[i] % 12 + 12) % 12 == pc) { tone = true; root = root || i == 0; }
                    if (! tone) continue;
                    auto y = noteToY (n);
                    if (y > grid.getBottom() || y + noteH < grid.getY()) continue;
                    g.setColour (Colours::white.withAlpha (root ? 0.085f : 0.05f));
                    g.fillRect (Rectangle<float> (x1, (float) y, x2 - x1, (float) noteH - 1.0f));
                }
                auto label = Rectangle<float> (x1 + 2.0f, (float) grid.getY() + 2.0f, jmin (x2 - x1 - 4.0f, 70.0f), 15.0f);
                if (label.getWidth() > 14.0f && chordLane.isEmpty())
                {
                    g.setColour (Colour (0xff4a4a4a)); g.fillRoundedRectangle (label, 3.0f);
                    g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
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
        for (auto& at : Tools::barsBetween (edit().tempoSequence, startBeat, xToBeat (rulerArea.getRight())))      // (midi-6)
        for (int k = 0; at.start + k < at.end - 1.0e-6; ++k)
        {
            const bool bar = k == 0;
            const float x = PlayheadLook::snap (g, beatToX (at.start + k));
            if (x < (float) rulerArea.getX() - 50.0f || x > (float) rulerArea.getRight()) continue;
            g.setColour (Colours::white.withAlpha (bar ? 0.35f : 0.15f));
            g.fillRect (x, (float) (bar ? rulerArea.getY() : rulerArea.getBottom() - 7), 1.0f, (float) rulerArea.getHeight());
            if (! bar && ! beats) continue;
            g.setColour (bar ? c.text : c.text3);
            g.drawText (bar ? String (at.number) : String (at.number) + "." + String (k + 1), (int) x + (playX > x - 5.0f && playX < x + 9.0f ? jmax (5, (int) (playX - x) + 11) : 5), rulerArea.getY(), 44, rulerArea.getHeight() - 2, Justification::centredLeft);
        }
        PlayheadLook::handle (g, playX + 0.5f, (float) rulerArea.getBottom());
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
                // (2026-12-26, midi-4) a looped clip: every pass, from the loop's own start
                const bool looped = mc->isLooping();
                const double ls = looped ? mc->getLoopStartBeats().inBeats() : 0.0, ll = jmax (0.001, mc->getLoopLengthBeats().inBeats());
                auto off = cs - mc->getOffsetInBeats().inBeats() - ls;
                auto col = mc->getTrack() != nullptr ? mc->getTrack()->getColour() : P().text3;
                for (auto n : mc->getSequence().getNotes())
                {
                    const double nb = n->getStartBeat().inBeats(), nl = n->getLengthBeats().inBeats();
                    if (looped && (nb < ls - 1.0e-6 || nb >= ls + ll)) continue;
                    const double from = jmax (cs, startBeat - nl), to = jmin (ce, visEnd);
                    const double k0 = looped ? jmax (0.0, std::floor ((from - nb - off) / ll)) : 0.0;
                    for (double at = nb + off + k0 * ll; at < to; at += looped ? ll : 1.0e12)
                    {
                    auto s = at, e = s + nl;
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
        if (loopLen() > 0.0)                     // (midi-4) the later passes of a loop: greyed, a click edits the note itself
            for (auto n : clip->getSequence().getNotes())
            {
                const float y = (float) noteToY (n->getNoteNumber()) + 1.0f;
                if (y > (float) grid.getBottom() || y + (float) noteH < (float) grid.getY()) continue;
                const auto body = velColours ? velocityColour (n->getVelocity()) : col;
                eachRepeat (*n, [&] (double, double from, double to)
                {
                    const bool on = tc.isPlaying() && playBeat >= from && playBeat < to;
                    const auto rr = Rectangle<float> (beatToX (from), y, jmax (3.0f, beatToX (to) - beatToX (from)), (float) noteH - 2.0f);
                    g.setColour (body.withAlpha (on ? 0.8f : 0.35f)); g.fillRoundedRectangle (rr, 3.0f);
                });
            }
        for (auto n : clip->getSequence().getNotes())
        {
            auto r = noteRect (*n).reduced (0.0f, 1.0f);
            if (! r.intersects (grid.toFloat())) continue;
            if (outsideLoop (*n))                // (midi-3) not heard: only an outline
            {
                g.setColour (selected.contains (n->state) ? Colours::white : P().text3.withAlpha (0.5f));
                g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
                continue;
            }
            auto sel = selected.contains (n->state);
            auto vel = n->getVelocity() / 127.0f;
            auto s = fromContent (n->getStartBeat().inBeats()), e = s + n->getLengthBeats().inBeats();
            auto playing = tc.isPlaying() && playBeat >= s && playBeat < e;
            auto body = velColours ? velocityColour (n->getVelocity()) : col.withMultipliedBrightness (0.45f + 0.55f * vel);      // (2026-12-27: the track's colour, a quiet note darker)
            if (sel) body = velColours ? body.brighter (0.35f) : col.withBrightness (jmax (0.88f, col.getBrightness()));
            if (n->isMute())                     // (midi-45) muted: grey, thin
            {
                g.setColour (P().text3.withAlpha (0.25f)); g.fillRoundedRectangle (r, 3.0f);
                g.setColour (sel ? Colours::white : P().text3.withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, sel ? 1.6f : 1.0f);
                continue;
            }
            if (playing) body = body.brighter (0.5f);
            g.setColour (body);
            const float corner = jmin (5.0f, (float) noteH * 0.22f);
            g.fillRoundedRectangle (r, corner);
            g.setColour (sel ? Colours::white : body.darker (0.5f));
            g.drawRoundedRectangle (r.reduced (0.5f), corner, sel ? 1.6f : 1.0f);
            // a line inside as long as the velocity
            if (velColours && r.getWidth() > 14 && noteH >= 9)
            {
                // (after the note's name, in the middle: it ran through the letters)
                const float from = r.getWidth() > 26 && noteH >= 11 ? 28.0f : 3.0f, room = r.getWidth() - from - 4.0f;
                g.setColour (Colours::black.withAlpha (0.38f));
                if (room > 2.0f) g.fillRect (r.getX() + from, PlayheadLook::snap (g, r.getCentreY() - 0.5f), room * vel, 1.0f);
            }
            if (r.getWidth() > 26 && noteH >= 11)
            {
                g.setColour (body.getPerceivedBrightness() > 0.55f ? Colour (0xcc000000) : Colour (0xddffffff));
                g.setFont (FontOptions ((float) jmin (13, noteH - 3), Font::bold));
                g.drawText (noteLabel (n->getNoteNumber()), r.reduced (noteH > 18 ? 7.0f : 4.0f, 0.0f), Justification::centredLeft, false);
            }
        }
    }

    void paintKeys (Graphics& g)
    {
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (keys);
        const bool folded = rows.size() < 128;
        g.fillAll (folded ? P().bg1 : Colour (0xffd4d4d4));
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : P().accent;
        if (col.isTransparent()) col = P().accent;
        for (int n : rows)
        {
            auto y = noteToY (n);
            if (y > keys.getBottom() || y + noteH < keys.getY()) continue;
            auto r = Rectangle<int> (keys.getX(), y, keys.getWidth(), noteH);
            const bool held = n == heldKey, under = n == hover.pitch, black = isBlack (n);
            auto ink = Colour (0xff333333);
            if (folded)
            {
                const auto body = held || under ? col.withBrightness (jmax (0.8f, col.getBrightness())) : black ? Colour (0xff0e0e0e) : Colour (0xffd8d8d8);
                g.setColour (body); g.fillRoundedRectangle (r.toFloat().reduced (1.0f, 0.75f).withTrimmedRight (1.0f), 3.0f);
                ink = body.getPerceivedBrightness() > 0.5f ? Colour (0xff1c1c1c) : Colour (0xffd0d0d0);
            }
            else if (black)
            {
                g.setColour (held || under ? col : Colour (0xff1d1d1d));
                g.fillRect (r.withWidth (keys.getWidth() * 62 / 100));
            }
            else
            {
                g.setColour (held || under ? col.withBrightness (jmax (0.8f, col.getBrightness())) : Colour (0xffd8d8d8));
                g.fillRect (r.withTrimmedRight (1));
                g.setColour (Colour (0xff9c9c9c)); g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);
            }
            if ((folded && noteH >= 10) || n % 12 == 0 || under)
            {
                g.setColour (ink); g.setFont (FontOptions ((float) jlimit (9, 12, noteH - 3), n % 12 == 0 || under ? Font::bold : Font::plain));
                if (r.getY() >= keys.getY() - 2) g.drawText (noteLabel (n), r.withTrimmedRight (6), Justification::centredRight);
            }
        }
        g.setColour (P().line); g.fillRect (keys.getRight() - 1, keys.getY(), 1, keys.getHeight());
    }

    void paintVelocity (Graphics& g)
    {
        auto& c = P();
        g.setColour (c.bg0); g.fillRect (velArea);
        g.setColour (c.line); g.fillRect (velArea.getX(), velArea.getY(), velArea.getWidth(), 1);
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (velArea.withLeft (grid.getX()));
        auto col = clip->getTrack() ? clip->getTrack()->getColour() : c.accent;
        if (col.isTransparent()) col = c.accent;
        const bool velColours = Prefs::flag ("prVelColours");
        const float bw = velBarW(), base = (float) velArea.getBottom() - 4.0f;
        // bars (a chord: the loudest behind, the chosen ones on top), the number where there is room for it
        std::vector<std::pair<te::MidiNote*, bool>> v;
        for (auto n : clip->getSequence().getNotes())
            if (const float x = noteRect (*n).getX(); x > (float) grid.getX() - bw && x < (float) grid.getRight()) v.push_back ({ n, selected.contains (n->state) });
        std::stable_sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.second != b.second ? b.second : a.first->getVelocity() > b.first->getVelocity(); });
        std::map<int, std::pair<int, bool>> tops;
        for (auto& [n, sel] : v)
        {
            const float x = noteRect (*n).getX() + 1.0f, h = jmax (2.0f, (float) (velArea.getHeight() - 14) * (float) n->getVelocity() / 127.0f);
            const auto r = Rectangle<float> (x, base - h, bw, h);
            const auto body = velColours ? velocityColour (n->getVelocity()) : col.withMultipliedBrightness (0.45f + 0.55f * (float) n->getVelocity() / 127.0f);
            g.setColour (sel && ! velColours ? col.withBrightness (jmax (0.88f, col.getBrightness())) : body); g.fillRoundedRectangle (r, jmin (3.0f, bw * 0.3f));
            g.setColour (sel ? Colours::white : c.bg0); g.drawRoundedRectangle (r.reduced (0.4f), jmin (3.0f, bw * 0.3f), sel ? 1.4f : 0.7f);
            auto& t = tops[roundToInt (x)];
            if (sel || ! t.second) t = { n->getVelocity(), sel };
        }
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
        for (auto it = tops.begin(); it != tops.end(); ++it)
        {
            const float x = (float) it->first + bw + 4.0f, h = (float) (velArea.getHeight() - 14) * (float) it->second.first / 127.0f;
            if (auto next = std::next (it); next != tops.end() && (float) next->first < x + 21.0f) continue;
            g.drawText (String (it->second.first), Rectangle<float> (x, base - h - 2.0f, 24.0f, 12.0f), Justification::centredLeft, false);
        }
    }

    //==============================================================================
    void timerCallback() override
    {
        // (2026-12-26, midi-15) the clip (or its track) was deleted: nothing more is written into it
        if (clip != nullptr && clip->getTrack() == nullptr) { setClip (nullptr); return; }
        if (clip == nullptr || ! isShowing()) return;
        updateTitle();                           // (renamed elsewhere)
        {
            const int qi = Tools::clipQuantIndex (*clip);
            const auto t = qi == 0 ? String() : (qi > 0 ? Tools::clipQuantNames()[qi] : clip->getQuantisation().getType (false));
            if (t != quantText) { quantText = t; repaint(); }
            const auto key = GlobalLanes::keyOf (project.getEdit());
            if (key != keyShown) { keyShown = key; repaint(); }
            quantMenuB.setButtonText ("Quantize  " + gridBox.getText()); scaleMenuB.setButtonText (key.isEmpty() ? String ("Scale") : "Scale  " + key);
            if (hasChords() != chordsShown) resized();
            updateBar();
        }
        if (! velHeld)
        {
            // the slider shows the selection's velocity (its mean)
            int sum = 0, n = 0; for (auto& v : selected) { sum += (int) v[te::IDs::v]; ++n; }
            const int shown = n > 0 ? roundToInt ((double) sum / n) : lastVelocity;
            if (shown != (int) velSlider.getValue()) { velSlider.setValue (jlimit (1, 127, shown), dontSendNotification); noteBar.repaint(); }
        }
        auto& tc = edit().getTransport();
        if (tc.isPlaying())
        {
            auto pb = edit().tempoSequence.toBeats (tc.getPosition()).inBeats();
            // follow playhead page-wise (2026-12-26, midi-14: only when he wants it, inside the clip, and never under a drag; control-7: scrolled away it
            // waits until the playhead is in the view again, as in the arrange)
            const bool out = beatToX (pb) > grid.getRight() - 20 || beatToX (pb) < grid.getX();
            if (! out) followHeld = false;
            if (out && ! followHeld && Prefs::flag ("view.follow") && drag.mode == DragMode::none && pb >= clipStartBeat() && pb < clipEndBeat()
                 && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown())
            { startBeat = jmax (0.0, pb - 0.5); repaint(); }
            repaint (grid.withTrimmedLeft (-1)); repaint (rulerArea); if (! overview.isEmpty()) repaint (overview);
            lastPlayBeat = pb;
        }
        else
        {
            followHeld = false;
            if (lastPlayBeat >= 0) { lastPlayBeat = -1; repaint(); }
        }
    }

    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override        { repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
};
