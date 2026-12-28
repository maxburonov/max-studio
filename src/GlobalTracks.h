#pragma once
#include "TempoEdit.h"
// included from Arrange.h (needs ArrangeView, TempoTrack, ChordLane, ArrangerLane)
//
// Global tracks above the first track (design: design/global_tracks_B.png, "compact", user's choice 2026-11-08):
// a GLOBAL bar (caret to fold, Shift+G; one chip per lane to show / hide it), then the lanes in a fixed order:
//   Arrange (song sections)  Markers  Signature (time signatures + the key)  Tempo  Chords
// (user 2026-12-22 14:13) quiet as the rest of the window: grey names with a + each, no colour bars, chips or standing
// hints; the only colour is what is in the lanes.

namespace GlobalLanes
{
    enum Id { arrange, markers, signature, tempo, chords, numLanes };

    inline const char* name (int i)   { const char* n[] = { "Arrange", "Markers", "Signature", "Tempo", "Chords" }; return n[jlimit (0, numLanes - 1, i)]; }
    inline Colour colour (int i)      { const uint32 c[] = { 0xff4a6fa5, 0xff3f6ea8, 0xff8a8a8a, 0xff2f7de1, 0xff2f7de1 }; return Colour (c[jlimit (0, numLanes - 1, i)]); }
    inline int height (int i)         { const int h[] = { 24, 24, 24, 62, 24 }; return h[jlimit (0, numLanes - 1, i)]; }
    inline String key (int i)         { return "global." + String (name (i)).toLowerCase(); }

    inline bool isOpen()              { return Settings::get().getBoolValue ("global.open", true); }
    inline void setOpen (bool b)      { Settings::get().setValue ("global.open", b); }
    // a fresh install: Arrange, Signature, Tempo and Chords on, Markers on too (they used to sit in the ruler)
    inline bool shown (int i)         { return Settings::get().getBoolValue (key (i), true); }
    inline void setShown (int i, bool b) { Settings::get().setValue (key (i), b); }

    constexpr int barH = 24;

    // which lanes are shown (the bar's button and a right-click on the names)
    inline void menu (std::function<void()> changed)
    {
        PopupMenu m;
        m.addSectionHeader ("Global tracks");
        for (int i = 0; i < numLanes; ++i) m.addItem (name (i), true, shown (i), [i, changed] { setShown (i, ! shown (i)); if (shown (i)) setOpen (true); if (changed) changed(); });
        m.addSeparator();
        m.addItem (isOpen() ? "Hide global tracks" : "Show global tracks", [changed] { setOpen (! isOpen()); if (changed) changed(); });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    inline String keyOf (te::Edit& e)  { return e.state.getProperty ("maxKey").toString(); }       // (empty: none was set; 2026-12-26, arrange-26)
}

//==============================================================================
// Markers: a flag per marker. Click = playhead there, drag = move it (on the beat; Cmd = free),
// double-click = rename, double-click empty = new marker, right-click = add / rename / delete.
class MarkerLane : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    MarkerLane (Project& p, ArrangeView& v) : project (p), view (v) { setRepaintsOnMouseActivity (true); }
    void addAt (double sec) { add (sec); }

    void visibilityChanged() override { if (isVisible()) startTimerHz (10); else stopTimer(); }
    void timerCallback() override
    {
        String k; k << view.startSec << "|" << view.pxPerSec << "|";
        for (auto* m : project.getEdit().getMarkerManager().getMarkers()) k << m->getName() << m->getPosition().getStart().inSeconds() << ";";
        if (k != lastKey) { lastKey = k; repaint(); }
    }

    void paint (Graphics& g) override
    {
        const auto col = GlobalLanes::colour (GlobalLanes::markers);
        GlobalLook::lane (g, *this, project, view);
        auto markers = sorted();
        if (markers.isEmpty())
        {
            GlobalLook::hint (g, *this, "Double-click: add a marker (or Cmd+Option+M at the playhead)");
            return;
        }
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        for (auto* m : markers)
        {
            const float x = (float) view.secToX (m->getPosition().getStart().inSeconds());
            if (x > getWidth() + 2) continue;
            const auto text = m->getName();
            const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 14.0f;
            if (x + w < 0) continue;
            const bool hot = m == dragging || m == hover;
            Rectangle<float> tag (x, 2.0f, w, (float) getHeight() - 5.0f);
            g.setColour (hot ? col.brighter (0.15f) : col); g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (Colours::white); g.fillRect (x, 2.0f, 1.0f, (float) getHeight() - 3.0f);
            g.drawText (text, tag.withTrimmedLeft (6.0f), Justification::centredLeft, false);
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto* m = markerAt (e.x);
        if (m != hover) { hover = m; repaint(); }
        setMouseCursor (m != nullptr ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    }
    void mouseExit (const MouseEvent&) override { if (hover != nullptr) { hover = nullptr; repaint(); } }

    void mouseDown (const MouseEvent& e) override
    {
        auto* m = markerAt (e.x);
        if (e.mods.isPopupMenu()) { showMenu (m, e.x); return; }
        dragging = m; moved = false;
        if (m != nullptr)
        {
            HeldDrag::begin (*this, [this] { if (moved) project.getEdit().getUndoManager().undoCurrentTransactionOnly(); dragging = nullptr; repaint(); });
            project.getEdit().getUndoManager().beginNewTransaction ("Move marker");
            view.press (e.x); dragFrom = m->getPosition().getStart().inSeconds();
            project.getEdit().getTransport().setPosition (m->getPosition().getStart());
        }
        else project.getEdit().getTransport().setPosition (view.playheadAt (project.getEdit(), e.x, e.mods));
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragging == nullptr || ! reallyDragged (e)) return;
        moved = true;
        // (2026-12-26, ui-24 / control-13) from where it was, by the distance the mouse went (taken by its name it jumped to the mouse); Shift or Cmd: off the grid
        const auto t = snapSec (jmax (0.0, dragFrom + view.xToSec (e.x) - view.pressSec), e.mods.isCommandDown() || e.mods.isShiftDown());
        dragging->setStart (te::TimePosition::fromSeconds (t), false, true);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { HeldDrag::end(); dragging = nullptr; repaint(); }
    bool moved = false;
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* m = markerAt (e.x)) rename (m);
        else add (snap (e.x, e.mods.isCommandDown() || e.mods.isShiftDown()));
    }

private:
    Project& project;
    ArrangeView& view;
    te::Clip::Ptr dragging, hover;             // (review A3: kept alive while the mouse holds it - Undo by key can delete it)
    String lastKey;

    Array<te::Clip*> sorted() const
    {
        Array<te::Clip*> out;
        for (auto* m : project.getEdit().getMarkerManager().getMarkers()) out.add (m);
        std::sort (out.begin(), out.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return out;
    }
    te::Clip* markerAt (int x) const
    {
        te::Clip* hit = nullptr;
        Font f (FontOptions (UI::fs (10.0f), Font::bold));
        for (auto* m : sorted())
        {
            const auto mx = view.secToX (m->getPosition().getStart().inSeconds());
            const auto w = GlyphArrangement::getStringWidth (f, m->getName()) + 20.0f;
            if (x >= mx - 3 && x <= mx + w) hit = m;          // (the later one wins where flags overlap)
        }
        return hit;
    }
    double dragFrom = 0.0;                     // where the dragged marker was
    double snap (int x, bool free) const { return snapSec (jmax (0.0, view.xToSec (x)), free); }
    double snapSec (double sec, bool free) const
    {
        auto& ts = project.getEdit().tempoSequence;
        if (free) return sec;
        const auto b = std::round (ts.toBeats (te::TimePosition::fromSeconds (sec)).inBeats());
        return ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, b))).inSeconds();
    }
    void add (double sec)
    {
        // (2026-12-26, arrange-28 / c6-5) the name first, the marker with OK: one step in Undo, and none after Cancel
        const auto name = "Marker " + String (project.getEdit().getMarkerManager().getMarkers().size() + 1);
        auto* w = new AlertWindow ("Marker name", {}, MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", name);
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        Component::SafePointer<MarkerLane> self (this);
        w->enterModalState (true, ModalCallbackFunction::create ([w, name, sec, self, ed = te::makeSafeRef (project.getEdit())] (int r)
        {
            if (r != 1 || self == nullptr || ed.get() == nullptr || self->project.getEditPtr() != ed.get()) return;
            const auto n = w->getTextEditorContents ("name").trim();
            ed->getUndoManager().beginNewTransaction ("Add marker");
            if (auto m = ed->getMarkerManager().createMarker (-1, te::TimePosition::fromSeconds (sec), {}, nullptr)) m->setName (n.isNotEmpty() ? n : name);
            self->repaint();
        }), true);
    }
    void rename (te::Clip* m)
    {
        auto* w = new AlertWindow ("Marker name", {}, MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", m->getName());
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        te::Clip::Ptr keep (m);
        Component::SafePointer<MarkerLane> self (this);
        w->enterModalState (true, ModalCallbackFunction::create ([w, keep, self] (int r)
        {
            if (r == 1 && keep != nullptr)
            {
                auto n = w->getTextEditorContents ("name").trim();
                if (n.isNotEmpty()) { keep->edit.getUndoManager().beginNewTransaction ("Rename marker"); keep->setName (n); }
            }
            if (self != nullptr) self->repaint();
        }), true);
    }
    void showMenu (te::Clip* m, int x)
    {
        PopupMenu menu;
        const auto at = snap (x, false);
        menu.addItem ("Add Marker Here", [this, at] { add (at); });
        if (m != nullptr)
        {
            te::Clip::Ptr keep (m);
            menu.addSeparator();
            menu.addItem ("Rename \"" + m->getName() + "\"", [this, keep] { rename (keep.get()); });
            menu.addItem ("Delete \"" + m->getName() + "\"", [this, keep]
            {
                keep->edit.getUndoManager().beginNewTransaction ("Delete marker");
                keep->removeFromParent();
                repaint();
            });
        }
        menu.showMenuAsync (PopupMenu::Options().withMousePosition());
    }
};

//==============================================================================
// Signature: a chip per time signature, and the project key at the start.
// Click a chip = change it, right-click anywhere = a time signature from that bar.
class SignatureLane : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    SignatureLane (Project& p, ArrangeView& v) : project (p), view (v) { setRepaintsOnMouseActivity (true); }
    void addAt (double sec) { showSigMenu (-1, barStartAt ((int) view.secToX (sec))); }

    void visibilityChanged() override { if (isVisible()) startTimerHz (10); else stopTimer(); }
    void timerCallback() override
    {
        auto& ts = project.getEdit().tempoSequence;
        String k; k << view.startSec << "|" << view.pxPerSec << "|" << GlobalLanes::keyOf (project.getEdit()) << "|";
        for (auto s : ts.getTimeSigs()) k << s->getStartBeat().inBeats() << s->numerator.get() << "/" << s->denominator.get() << ";";
        if (k != lastKey) { lastKey = k; repaint(); }
    }

    void paint (Graphics& g) override
    {
        GlobalLook::lane (g, *this, project, view);
        chips.clear();
        g.setColour (P().bg3.withAlpha (0.75f)); g.fillRect (0, 0, getWidth(), getHeight() - 1);
        auto& ts = project.getEdit().tempoSequence;
        g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        for (int i = 0; i < ts.getNumTimeSigs(); ++i)
        {
            auto* s = ts.getTimeSig (i);
            const float x = (float) view.secToX (ts.toTime (s->getStartBeat()).inSeconds()) + 3.0f;
            auto r = chip (g, x, String (s->numerator.get()) + "/" + String (s->denominator.get()));
            chips.push_back ({ r, i });
            const auto key = GlobalLanes::keyOf (project.getEdit());
            if (i == 0) chips.push_back ({ chip (g, r.getRight() + 2.0f, key.isNotEmpty() ? key : String (CharPointer_UTF8 ("Key\xe2\x80\xa6"))), -1 });
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        for (auto& c : chips)
            if (c.first.contains (e.position))
            {
                if (c.second < 0) showKeyMenu();
                else showSigMenu (c.second, {});
                return;
            }
        if (e.mods.isPopupMenu()) { showSigMenu (-1, barStartAt (e.x)); return; }
        project.getEdit().getTransport().setPosition (view.playheadAt (project.getEdit(), e.x, e.mods));
    }
    void mouseDoubleClick (const MouseEvent& e) override { showSigMenu (-1, barStartAt (e.x)); }

private:
    Project& project;
    ArrangeView& view;
    std::vector<std::pair<Rectangle<float>, int>> chips;     // area, time-signature index (-1 = the key)
    String lastKey;

    Rectangle<float> chip (Graphics& g, float x, const String& text)
    {
        const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 8.0f;
        Rectangle<float> r (x, 0.0f, w, (float) getHeight());
        if (r.contains (getMouseXYRelative().toFloat())) { g.setColour (Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (r.reduced (0.0f, 3.0f), 4.0f); }
        g.setColour (P().text); g.drawText (text, r, Justification::centred, false);
        return r;
    }
    te::BeatPosition barStartAt (int x) const
    {
        auto& ts = project.getEdit().tempoSequence;
        auto bars = ts.toBarsAndBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x))));
        return ts.toBeats (te::tempo::BarsAndBeats { bars.bars, {} });
    }
    void showSigMenu (int sigIndex, te::BeatPosition barStart)
    {
        auto& ts = project.getEdit().tempoSequence;
        PopupMenu m;
        m.addSectionHeader (sigIndex >= 0 ? "Change time signature"
                                          : "Time signature from bar " + String (ts.toBarsAndBeats (ts.toTime (barStart)).bars + 1));
        for (auto s : { "4/4", "3/4", "2/4", "6/8", "12/8", "5/8", "7/8", "9/8", "5/4", "7/4" })
            m.addItem (s, [this, s, sigIndex, barStart]
            {
                if (TempoEdit::lockedByTake (project.getEdit())) return;       // (2026-12-26, app-1-16)
                auto& seq = project.getEdit().tempoSequence;
                project.getEdit().getUndoManager().beginNewTransaction ("Time signature");
                te::TimeSigSetting* sig = nullptr;
                if (sigIndex >= 0) sig = seq.getTimeSig (sigIndex);
                else if (auto added = seq.insertTimeSig (barStart)) sig = added.get();
                if (sig != nullptr) TempoEdit::change (project.getEdit(), [&] { sig->setStringTimeSig (s); });   // (review Q1)
                repaint();
            });
        if (sigIndex > 0)
        {
            m.addSeparator();
            m.addItem ("Remove This Time Signature", [this, sigIndex]
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Remove time signature");
                TempoEdit::change (project.getEdit(), [&] { project.getEdit().tempoSequence.removeTimeSig (sigIndex); }); repaint();
            });
        }
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }
    void showKeyMenu()
    {
        static const char* roots[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const auto cur = GlobalLanes::keyOf (project.getEdit());
        PopupMenu maj, min;
        for (auto r : roots)
        {
            const String a (r), b = String (r) + "m";
            maj.addItem (a, true, cur == a, [this, a] { setKey (a); });
            min.addItem (b, true, cur == b, [this, b] { setKey (b); });
        }
        PopupMenu m;
        m.addSectionHeader ("Project key");
        m.addSubMenu ("Major", maj);
        m.addSubMenu ("Minor", min);
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }
    void setKey (const String& k)
    {
        auto& e = project.getEdit();
        e.getUndoManager().beginNewTransaction ("Project key");
        e.state.setProperty ("maxKey", k, &e.getUndoManager());
        repaint();
    }
};

//==============================================================================
// The bar of the global tracks: a click folds the lanes away (Shift+G), the dots choose which lanes are shown
class GlobalBar : public Component
{
public:
    std::function<void()> onChanged;      // the arrange lays itself out again

    GlobalBar() { setRepaintsOnMouseActivity (true); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        const bool open = GlobalLanes::isOpen();
        g.fillAll (c.lane);
        g.setColour (c.bg1); g.fillRect (0, 0, headerW, getHeight());
        g.setColour (c.bg0); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        const auto mouse = getMouseXYRelative();
        const bool over = isMouseOver() && mouse.x < headerW;
        Path caret;
        const float cx = 15.0f, cy = (float) getHeight() * 0.5f - 0.5f;
        if (open) { caret.startNewSubPath (cx - 3.5f, cy - 2.0f); caret.lineTo (cx, cy + 2.0f); caret.lineTo (cx + 3.5f, cy - 2.0f); }
        else      { caret.startNewSubPath (cx - 2.0f, cy - 3.5f); caret.lineTo (cx + 2.0f, cy); caret.lineTo (cx - 2.0f, cy + 3.5f); }
        g.setColour (over ? c.text : c.text2); g.strokePath (caret, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText ("Global tracks", 26, 0, 140, getHeight() - 1, Justification::centredLeft);
        // which lanes: three dots
        g.setColour (menuArea().contains (mouse) && over ? c.text : c.text3);
        for (int i = 0; i < 3; ++i) g.fillEllipse ((float) headerW - 24.0f + 5.0f * (float) i, cy - 1.2f, 2.6f, 2.6f);
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (e.x >= headerW) return;
        if (e.mods.isPopupMenu() || menuArea().contains (e.getPosition())) { GlobalLanes::menu ([sp = SafePointer<GlobalBar> (this)] { if (sp != nullptr) sp->changed(); }); return; }
        GlobalLanes::setOpen (! GlobalLanes::isOpen()); changed();
    }

    int headerW = 250;

private:
    Rectangle<int> menuArea() const { return { headerW - 32, 0, 32, getHeight() }; }
    void changed() { repaint(); if (onChanged) onChanged(); }
};

//==============================================================================
// The lane names in the header column: a colour bar, the name, and the value now (tempo, signature · key)
class GlobalHeads : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    GlobalHeads (Project& p) : project (p) { startTimerHz (8); setRepaintsOnMouseActivity (true); }
    std::function<void()> onChanged;
    std::function<void (int lane)> onAdd;                 // the + of a lane: a new one at the playhead
    std::function<std::pair<double, double>()> tempoRange;  // the tempo lane's scale

    struct Row { int lane; int y, h; };
    std::vector<Row> rows;

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        auto& ts = project.getEdit().tempoSequence;
        const auto now = project.getEdit().getTransport().getPosition();
        const auto mouse = getMouseXYRelative();
        for (auto& r : rows)
        {
            Rectangle<int> a (0, r.y, getWidth(), r.h);
            g.setColour (c.bg0); g.fillRect (0, r.y + r.h - 1, getWidth(), 1);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (GlobalLanes::name (r.lane), a.withTrimmedLeft (26).withHeight (23), Justification::centredLeft);
            if (r.lane == GlobalLanes::tempo)
            {
                // the tempo now, and the lane's scale at its right edge
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
                if (r.h >= 44) g.drawText (String (ts.getBpmAt (now), 2) + " BPM", a.withTrimmedLeft (26).withTrimmedTop (20).withHeight (16), Justification::centredLeft);
                if (tempoRange && r.h >= 44)
                {
                    const auto [lo, hi] = tempoRange();
                    g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
                    const float top = (float) r.y + 6.0f, h = (float) r.h - 12.0f;
                    for (int k = 0; k < 3; ++k)
                        g.drawText (String (roundToInt (hi - (hi - lo) * 0.5 * k)), Rectangle<float> (0.0f, top + h * 0.5f * (float) k - 6.0f, (float) getWidth() - 6.0f, 12.0f), Justification::centredRight);
                }
                continue;
            }
            const auto p = plus (r).toFloat();
            const bool hot = isMouseOver() && plus (r).expanded (4).contains (mouse);
            g.setColour (hot ? Colours::white : c.text2); g.fillEllipse (p);
            g.setColour (c.bg1); g.fillRect (p.getCentreX() - 3.5f, p.getCentreY() - 0.75f, 7.0f, 1.5f); g.fillRect (p.getCentreX() - 0.75f, p.getCentreY() - 3.5f, 1.5f, 7.0f);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { GlobalLanes::menu (onChanged); return; }
        for (auto& r : rows) if (r.lane != GlobalLanes::tempo && plus (r).expanded (4).contains (e.getPosition()) && onAdd) { onAdd (r.lane); return; }
    }

private:
    Rectangle<int> plus (const Row& r) const { return { getWidth() - 23, r.y + (r.h - 1 - 13) / 2, 13, 13 }; }
    Project& project;
    String last;
    void timerCallback() override
    {
        if (! isShowing()) return;
        auto& e = project.getEdit();
        auto& ts = e.tempoSequence;
        const auto now = e.getTransport().getPosition();
        auto& sig = ts.getTimeSigAt (now);
        String k; k << ts.getBpmAt (now) << sig.numerator.get() << sig.denominator.get() << GlobalLanes::keyOf (e);
        if (k != last) { last = k; repaint(); }
    }
};
