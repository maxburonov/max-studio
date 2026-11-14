#pragma once
#include "TempoEdit.h"
// included from Arrange.h (needs ArrangeView, TempoTrack, ChordLane, ArrangerLane)
//
// Global tracks above the first track (design: design/global_tracks_B.png, "compact", user's choice 2026-11-08):
// a GLOBAL bar (caret to fold, Shift+G; one chip per lane to show / hide it), then the lanes in a fixed order:
//   Arrange (song sections)  Markers  Signature (time signatures + the key)  Tempo  Chords
// Each lane has its own vivid colour, shown as a bar on the left of its header and in the lane itself.

namespace GlobalLanes
{
    enum Id { arrange, markers, signature, tempo, chords, numLanes };

    inline const char* name (int i)   { const char* n[] = { "Arrange", "Markers", "Signature", "Tempo", "Chords" }; return n[jlimit (0, numLanes - 1, i)]; }
    inline Colour colour (int i)      { const uint32 c[] = { 0xff9b6bff, 0xff22d3ee, 0xff34d399, 0xffff4d8d, 0xff4f8dff }; return Colour (c[jlimit (0, numLanes - 1, i)]); }
    inline int height (int i)         { const int h[] = { 24, 20, 20, 40, 24 }; return h[jlimit (0, numLanes - 1, i)]; }
    inline String key (int i)         { return "global." + String (name (i)).toLowerCase(); }

    inline bool isOpen()              { return Settings::get().getBoolValue ("global.open", true); }
    inline void setOpen (bool b)      { Settings::get().setValue ("global.open", b); }
    // a fresh install: Arrange, Signature, Tempo and Chords on, Markers on too (they used to sit in the ruler)
    inline bool shown (int i)         { return Settings::get().getBoolValue (key (i), true); }
    inline void setShown (int i, bool b) { Settings::get().setValue (key (i), b); }

    constexpr int barH = 26;

    inline String keyOf (te::Edit& e)  { return e.state.getProperty ("maxKey", "Cm").toString(); }
}

//==============================================================================
// Markers: a flag per marker. Click = playhead there, drag = move it (on the beat; Cmd = free),
// double-click = rename, double-click empty = new marker, right-click = add / rename / delete.
class MarkerLane : public Component, private Timer
{
public:
    MarkerLane (Project& p, ArrangeView& v) : project (p), view (v) {}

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
        g.fillAll (Colour (0xff17171a));
        g.setColour (Colour (0xff0c0c0c)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        auto markers = sorted();
        if (markers.isEmpty())
        {
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText ("Double-click: add a marker (or Option+M at the playhead)", getLocalBounds().reduced (8, 0), Justification::centredLeft);
            return;
        }
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        for (auto* m : markers)
        {
            const float x = (float) view.secToX (m->getPosition().getStart().inSeconds());
            if (x > getWidth() + 2) continue;
            const auto text = m->getName();
            const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 18.0f, h = (float) getHeight() - 6.0f, y = 3.0f;
            if (x + w < 0) continue;
            const bool hot = m == dragging || m == hover;
            g.setColour (col); g.fillRect (x, 2.0f, 2.0f, (float) getHeight() - 4.0f);
            Path flag;
            flag.startNewSubPath (x + 2.0f, y); flag.lineTo (x + 2.0f + w, y); flag.lineTo (x + w - 3.0f, y + h * 0.5f);
            flag.lineTo (x + 2.0f + w, y + h); flag.lineTo (x + 2.0f, y + h); flag.closeSubPath();
            g.setColour (col.withAlpha (hot ? 0.38f : 0.22f)); g.fillPath (flag);
            g.setColour (col); g.strokePath (flag, PathStrokeType (1.0f));
            g.setColour (Colour (0xffd2f8ff));
            g.drawText (text, Rectangle<float> (x + 7.0f, 0.0f, w, (float) getHeight()), Justification::centredLeft, false);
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
        dragging = m;
        if (m != nullptr)
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Move marker");
            project.getEdit().getTransport().setPosition (m->getPosition().getStart());
        }
        else project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragging == nullptr || e.getDistanceFromDragStart() < 4) return;
        const auto t = snap (e.x, e.mods.isCommandDown());
        dragging->setStart (te::TimePosition::fromSeconds (t), false, true);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { dragging = nullptr; repaint(); }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* m = markerAt (e.x)) rename (m);
        else add (snap (e.x, e.mods.isCommandDown()));
    }

private:
    Project& project;
    ArrangeView& view;
    te::Clip* dragging = nullptr;
    te::Clip* hover = nullptr;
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
    double snap (int x, bool free) const
    {
        auto& ts = project.getEdit().tempoSequence;
        const auto sec = jmax (0.0, view.xToSec (x));
        if (free) return sec;
        const auto b = std::round (ts.toBeats (te::TimePosition::fromSeconds (sec)).inBeats());
        return ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, b))).inSeconds();
    }
    void add (double sec)
    {
        auto& e = project.getEdit();
        e.getUndoManager().beginNewTransaction ("Add marker");
        auto& mm = e.getMarkerManager();
        if (auto m = mm.createMarker (-1, te::TimePosition::fromSeconds (sec), {}, nullptr))
        {
            m->setName ("Marker " + String (mm.getMarkers().size()));
            rename (m.get());
        }
        repaint();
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
        menu.addItem ("Add marker here", [this, at] { add (at); });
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
    SignatureLane (Project& p, ArrangeView& v) : project (p), view (v) {}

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
        g.fillAll (Colour (0xff17171a));
        g.setColour (Colour (0xff0c0c0c)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        chips.clear();
        auto& ts = project.getEdit().tempoSequence;
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        for (int i = 0; i < ts.getNumTimeSigs(); ++i)
        {
            auto* s = ts.getTimeSig (i);
            const float x = (float) view.secToX (ts.toTime (s->getStartBeat()).inSeconds()) + 3.0f;
            auto r = chip (g, x, String (s->numerator.get()) + "/" + String (s->denominator.get()));
            chips.push_back ({ r, i });
            if (i == 0) chips.push_back ({ chip (g, r.getRight() + 5.0f, GlobalLanes::keyOf (project.getEdit())), -1 });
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
        project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
    }
    void mouseDoubleClick (const MouseEvent& e) override { showSigMenu (-1, barStartAt (e.x)); }

private:
    Project& project;
    ArrangeView& view;
    std::vector<std::pair<Rectangle<float>, int>> chips;     // area, time-signature index (-1 = the key)
    String lastKey;

    Rectangle<float> chip (Graphics& g, float x, const String& text)
    {
        const auto col = GlobalLanes::colour (GlobalLanes::signature);
        const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 14.0f, h = (float) getHeight() - 6.0f;
        Rectangle<float> r (x, 3.0f, w, h);
        g.setColour (col.withAlpha (0.16f)); g.fillRoundedRectangle (r, h * 0.5f);
        g.setColour (col); g.drawRoundedRectangle (r.reduced (0.5f), h * 0.5f, 1.0f);
        g.setColour (Colour (0xffbaf5dd)); g.drawText (text, r, Justification::centred, false);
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
            m.addItem ("Remove this time signature", [this, sigIndex]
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
// The GLOBAL bar: the caret folds the lanes away (Shift+G), each chip shows / hides its lane
class GlobalBar : public Component
{
public:
    std::function<void()> onChanged;      // the arrange lays itself out again

    void paint (Graphics& g) override
    {
        const bool open = GlobalLanes::isOpen();
        // folded (user, 21:09): the bar stops where the track headers end; the lanes' side is plain lane (it opens
        // to the right edge only when the global tracks are shown)
        if (open) g.fillAll (Colour (0xff202024));
        else { g.fillAll (P().lane); g.setColour (Colour (0xff202024)); g.fillRect (0, 0, headerW, getHeight()); }
        g.setColour (Colour (0xff0c0c0c)); g.fillRect (0, getHeight() - 1, open ? getWidth() : headerW, 1);
        // caret + title (inside the header column)
        Path caret;
        const float cx = 18.0f, cy = getHeight() * 0.5f;
        if (open) { caret.startNewSubPath (cx - 5, cy - 3); caret.lineTo (cx, cy + 3); caret.lineTo (cx + 5, cy - 3); }
        else      { caret.startNewSubPath (cx - 3, cy - 5); caret.lineTo (cx + 3, cy); caret.lineTo (cx - 3, cy + 5); }
        g.setColour (Colour (0xffcfcfd6)); g.strokePath (caret, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText ("GLOBAL", 32, 0, 60, getHeight(), Justification::centredLeft);
        g.setColour (Colour (0xff6c6c74)); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
        g.drawText (String (CharPointer_UTF8 ("\xe2\x87\xa7" "G")), 82, 0, 30, getHeight(), Justification::centredLeft);
        // chips: only while the lanes are open (folded = just the bar)
        chipRects.clear();
        if (! open) return;
        float x = (float) headerW + 10.0f;
        g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        for (int i = 0; i < GlobalLanes::numLanes; ++i)
        {
            const bool on = GlobalLanes::shown (i);
            const auto col = GlobalLanes::colour (i);
            const auto text = String (GlobalLanes::name (i));
            const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 30.0f, h = (float) getHeight() - 8.0f;
            Rectangle<float> r (x, 4.0f, w, h);
            chipRects.add (r);
            g.setColour (on ? col.withAlpha (0.18f) : Colour (0xff2a2a30)); g.fillRoundedRectangle (r, h * 0.5f);
            g.setColour (on ? col : Colour (0xff3a3a42)); g.drawRoundedRectangle (r.reduced (0.5f), h * 0.5f, 1.0f);
            g.setColour (on ? col : Colour (0xff55555e)); g.fillEllipse (r.getX() + 8.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
            g.setColour (on ? Colour (0xfff2f2f5) : Colour (0xff7a7a84));
            g.drawText (text, r.withTrimmedLeft (20.0f), Justification::centredLeft, false);
            x += w + 8.0f;
        }
        if (getWidth() > (int) x + 280)
        {
            g.setColour (Colour (0xff5f5f68)); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (String (CharPointer_UTF8 ("click a chip: show / hide that lane \xc2\xb7 right-click a lane name for the menu")),
                        getLocalBounds().withTrimmedRight (14), Justification::centredRight);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        for (int i = 0; i < chipRects.size(); ++i)
            if (chipRects[i].contains (e.position))
            {
                GlobalLanes::setShown (i, ! GlobalLanes::shown (i));
                if (GlobalLanes::shown (i)) GlobalLanes::setOpen (true);
                changed();
                return;
            }
        if (e.x < headerW) { GlobalLanes::setOpen (! GlobalLanes::isOpen()); changed(); }
    }

    int headerW = 250;

private:
    Array<Rectangle<float>> chipRects;
    void changed() { repaint(); if (onChanged) onChanged(); }
};

//==============================================================================
// The lane names in the header column: a colour bar, the name, and the value now (tempo, signature · key)
class GlobalHeads : public Component, private Timer
{
public:
    GlobalHeads (Project& p) : project (p) { startTimerHz (8); }
    std::function<void()> onChanged;

    struct Row { int lane; int y, h; };
    std::vector<Row> rows;

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff1d1d21));
        auto& e = project.getEdit();
        auto& ts = e.tempoSequence;
        const auto now = e.getTransport().getPosition();
        for (auto& r : rows)
        {
            const auto col = GlobalLanes::colour (r.lane);
            Rectangle<int> a (0, r.y, getWidth(), r.h);
            g.setColour (col); g.fillRect (a.removeFromLeft (3));
            g.setColour (Colour (0xff0c0c0c)); g.fillRect (0, r.y + r.h - 1, getWidth(), 1);
            g.setColour (Colour (0xffd8d8de)); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText (GlobalLanes::name (r.lane), a.withTrimmedLeft (13), Justification::centredLeft);
            String v;
            if (r.lane == GlobalLanes::tempo) v = String (ts.getBpmAt (now), 2);
            if (r.lane == GlobalLanes::signature)
            {
                auto& sig = ts.getTimeSigAt (now);
                v = String (sig.numerator.get()) + "/" + String (sig.denominator.get()) + String (CharPointer_UTF8 (" \xc2\xb7 ")) + GlobalLanes::keyOf (e);
            }
            if (v.isNotEmpty())
            {
                g.setColour (col.interpolatedWith (Colours::white, 0.35f)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText (v, a.withTrimmedRight (14), Justification::centredRight);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return;
        PopupMenu m;
        m.addSectionHeader ("Global tracks");
        for (int i = 0; i < GlobalLanes::numLanes; ++i)
            m.addItem (GlobalLanes::name (i), true, GlobalLanes::shown (i), [this, i] { GlobalLanes::setShown (i, ! GlobalLanes::shown (i)); if (onChanged) onChanged(); });
        m.addSeparator();
        m.addItem ("Hide global tracks", [this] { GlobalLanes::setOpen (false); if (onChanged) onChanged(); });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

private:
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
