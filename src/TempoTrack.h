#pragma once
#include "TempoEdit.h"
// included from Arrange.h (needs ArrangeView)

//==============================================================================
// Global "Tempo" track under the ruler: time-signature markers on top,
// tempo curve below. Tempo changes are fully editable with the mouse.
//  click empty        = new tempo point (snapped to the beat)
//  drag point         = change BPM (up/down) and move it (left/right)
//  ⌥-click / dbl-click = remove point      right-click = time-signature menu
class TempoTrack : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    TempoTrack (Project& p, ArrangeView& v) : project (p), view (v) { startTimerHz (10); }

    // the time signatures have their own lane in the global tracks now (GlobalTracks.h): no strip here
    int sigH = 0;

    std::pair<double, double> shownRange() { updateRange(); return { lo, hi }; }        // the scale beside the lane's name

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto& ts = project.getEdit().tempoSequence;
        const Colour col = Colour (0xffa6a6a6);
        GlobalLook::lane (g, *this, project, view);
        if (sigH > 0) { g.setColour (c.line); g.fillRect (0, sigH, getWidth(), 1); }

        // time signatures
        g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        for (auto sig : ts.getTimeSigs())
        {
            if (sigH <= 0) break;
            auto x = (float) view.secToX (ts.toTime (sig->getStartBeat()).inSeconds());
            if (x > getWidth()) continue;
            g.setColour (c.text2);
            g.fillRect (x, 2.0f, 1.5f, (float) sigH - 4.0f);
            g.drawText (String (sig->numerator.get()) + "/" + String (sig->denominator.get()),
                        Rectangle<float> (x + 4.0f, 0.0f, 50.0f, (float) sigH), Justification::centredLeft);
        }

        // tempo curve
        updateRange();
        auto a = tempoArea();
        Path p;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            auto bpm = ts.getBpmAt (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x))));
            auto y = bpmToY (bpm);
            if (x == 0) p.startNewSubPath ((float) x, y); else p.lineTo ((float) x, y);
        }
        {
            // a soft fill under the line
            Path fill (p);
            fill.lineTo ((float) getWidth(), (float) getHeight()); fill.lineTo (0.0f, (float) getHeight()); fill.closeSubPath();
            ignoreUnused (a);
            g.setColour (col.withAlpha (0.20f));
            g.fillPath (fill);
        }
        g.setColour (col);
        g.strokePath (p, PathStrokeType (1.2f));

        g.setFont (FontOptions (UI::fs (10.0f)));
        for (int i = 0; i < ts.getNumTempos(); ++i)
        {
            auto pt = pointPos (i);
            bool hot = i == dragIndex || i == hoverIndex;
            const float rad = hot ? 4.0f : 2.8f;
            g.setColour (hot ? Colours::white : col.brighter (0.25f)); g.fillEllipse (pt.x - rad, pt.y - rad, rad * 2.0f, rad * 2.0f);
            // the value next to a point: when the lane is tall enough, or on the point under the mouse
            if (pt.x < getWidth() - 40 && (getHeight() >= 56 || hot))
            {
                g.setColour (hot ? c.text : col.brighter (0.25f));
                const auto v = ts.getTempo (i)->getBpm();
                g.drawText (String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2), Rectangle<float> (pt.x + 5.0f, pt.y + 3.0f, 50.0f, 12.0f), Justification::centredLeft);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& ts = project.getEdit().tempoSequence;
        project.getEdit().getUndoManager().beginNewTransaction ("Tempo");

        auto hit = pointAt (e.position);
        if (hit >= 0 && e.mods.isPopupMenu()) { showPointMenu (hit); return; }
        if (e.y < sigH)
        {
            showSigMenu (e);
            return;
        }
        if (e.mods.isPopupMenu())
        {
            PopupMenu m;
            const auto beat = snapBeat (e.x);
            const auto bpm = ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (beat)));
            m.addItem ("Add a tempo change here (" + String (bpm, 1) + " BPM)", tempoOnBeat (beat) < 0, false, [this, beat, bpm]
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Tempo");
                TempoEdit::change (project.getEdit(), [&] { project.getEdit().tempoSequence.insertTempo (te::BeatPosition::fromBeats (beat), bpm, 1.0f); });
                repaint();
            });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
            return;
        }

        if (hit > 0 && e.mods.isAltDown()) { TempoEdit::change (project.getEdit(), [&] { ts.removeTempo (hit, false); }); repaint(); return; }

        // (review Q1) the content's bars / beats as they are now: every step of the drag puts the content back on them
        dragSnap = std::make_unique<TempoEdit::Snapshot> (TempoEdit::take (project.getEdit()));
        // (2026-12-26, arrange-16) a tempo stands on this beat already: that one is taken (a second one on the same beat replaced it unseen)
        if (hit < 0) hit = tempoOnBeat (snapBeat (e.x));
        grabY = hit >= 0 ? pointPos (hit).y - (float) e.y : 0.0f;          // (it moves from where it is, it does not jump to the mouse)
        if (hit < 0)
        {
            auto beat = snapBeat (e.x);
            if (auto t = ts.insertTempo (te::BeatPosition::fromBeats (beat), yToBpm ((float) e.y), 1.0f))
                for (int i = 0; i < ts.getNumTempos(); ++i) if (ts.getTempo (i) == t.get()) hit = i;
            TempoEdit::restore (project.getEdit(), *dragSnap);
        }
        dragIndex = hit;
        lockedRange = true;
        HeldDrag::begin (*this, [this]              // (2026-12-26, control-11) Esc: the tempo as it was at the press
        {
            const auto kept = std::move (dragSnap);
            dragIndex = -1; dragging = false; lockedRange = false;
            auto& ed = project.getEdit();
            ed.getUndoManager().undoCurrentTransactionOnly();
            if (kept != nullptr && kept->haveLoop)             // (the cycle is not in the undo step)
                ed.getTransport().setLoopRange ({ ed.tempoSequence.toTime (te::BeatPosition::fromBeats (kept->loopStart)), ed.tempoSequence.toTime (te::BeatPosition::fromBeats (kept->loopEnd)) });
            repaint();
        });
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragIndex < 0) return;
        if (! dragging && e.getDistanceFromDragStart() < 3) return;       // (arrange-16: a click with a shaking hand changes nothing)
        dragging = true;
        auto& ts = project.getEdit().tempoSequence;
        if (auto* t = ts.getTempo (dragIndex))
        {
            t->set (t->getStartBeat(), jlimit (20.0, 400.0, (double) std::round (yToBpm ((float) e.y + grabY) * 10.0) / 10.0), t->getCurve(), false);
            if (dragIndex > 0 && ! e.mods.isShiftDown())     // the first tempo stays at bar 1; shift = BPM only
            {
                // kept between its neighbours (the list is never re-sorted, so a point dragged past one broke the order)
                double b = snapBeat (e.x);
                const double lo = ts.getTempo (dragIndex - 1)->getStartBeat().inBeats() + 0.25;
                if (auto* next = ts.getTempo (dragIndex + 1)) b = jmin (b, next->getStartBeat().inBeats() - 0.25);
                t->setStartBeat (te::BeatPosition::fromBeats (jmax (lo, b)));
            }
            if (dragSnap != nullptr) TempoEdit::restore (project.getEdit(), *dragSnap);
        }
        repaint();
    }

    void mouseUp (const MouseEvent&) override { HeldDrag::end(); dragIndex = -1; dragging = false; dragSnap.reset(); lockedRange = false; repaint(); }
    std::unique_ptr<TempoEdit::Snapshot> dragSnap;

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto hit = pointAt (e.position);
        if (hit > 0)
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Remove tempo");
            TempoEdit::change (project.getEdit(), [&] { project.getEdit().tempoSequence.removeTempo (hit, false); });
            dragIndex = -1; repaint();
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto h = e.y < sigH ? -1 : pointAt (e.position);
        if (h != hoverIndex) { hoverIndex = h; repaint(); }
        setMouseCursor (h >= 0 ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
    }

private:
    Project& project;
    ArrangeView& view;
    int dragIndex = -1, hoverIndex = -1;
    double lo = 60, hi = 200;
    bool lockedRange = false, dragging = false;
    float grabY = 0.0f;
    // the tempo that stands on this beat (-1: none)
    int tempoOnBeat (double beat) const
    {
        auto& ts = project.getEdit().tempoSequence;
        for (int i = 0; i < ts.getNumTempos(); ++i)
            if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 0.01) return i;
        return -1;
    }

    Rectangle<int> tempoArea() const { return getLocalBounds().withTrimmedTop (sigH + 6).withTrimmedBottom (6); }

    void updateRange()
    {
        if (lockedRange) return;                       // keep the scale steady while dragging
        auto& ts = project.getEdit().tempoSequence;
        double mn = 1000, mx = 0;
        for (auto t : ts.getTempos()) { mn = jmin (mn, t->getBpm()); mx = jmax (mx, t->getBpm()); }
        lo = jmax (20.0, std::floor ((mn - 20.0) / 10.0) * 10.0);
        hi = std::ceil ((mx + 20.0) / 10.0) * 10.0;
    }

    float bpmToY (double bpm) const
    {
        auto a = tempoArea();
        return (float) (a.getBottom() - (bpm - lo) / (hi - lo) * a.getHeight());
    }

    double yToBpm (float y) const
    {
        auto a = tempoArea();
        return jlimit (20.0, 400.0, lo + (a.getBottom() - y) / (double) a.getHeight() * (hi - lo));
    }

    double snapBeat (int x) const
    {
        auto& ts = project.getEdit().tempoSequence;
        auto b = ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x)))).inBeats();
        return ModifierKeys::getCurrentModifiers().isCommandDown() ? b : std::round (b);
    }

    Point<float> pointPos (int i) const
    {
        auto& ts = project.getEdit().tempoSequence;
        auto* t = ts.getTempo (i);
        return { (float) view.secToX (t->getStartTime().inSeconds()), bpmToY (t->getBpm()) };
    }

    int pointAt (Point<float> p) const
    {
        auto& ts = project.getEdit().tempoSequence;
        for (int i = ts.getNumTempos(); --i >= 0;)
            if (pointPos (i).getDistanceFrom (p) < 7.0f) return i;
        return -1;
    }

    // tempo point: instant change (default) or a smooth ramp to the next point
    void showPointMenu (int index)
    {
        auto& ts = project.getEdit().tempoSequence;
        auto* t = ts.getTempo (index);
        if (t == nullptr) return;
        bool ramp = t->getCurve() > -1.0f && t->getCurve() < 1.0f;
        PopupMenu m;
        m.addSectionHeader (String (t->getBpm(), 1) + " BPM");
        auto curveTo = [this, index] (float c)
        {
            auto& ed = project.getEdit();
            ed.getUndoManager().beginNewTransaction ("Tempo curve");
            if (auto* x = ed.tempoSequence.getTempo (index)) TempoEdit::change (ed, [&] { x->set (x->getStartBeat(), x->getBpm(), c, false); });
            repaint();
        };
        m.addItem ("Jump to next tempo", true, ! ramp, [curveTo] { curveTo (1.0f); });
        m.addItem ("Ramp to next tempo", true, ramp, [curveTo] { curveTo (0.0f); });
        if (index > 0)
        {
            m.addSeparator();
            m.addItem ("Remove", [this, index]
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Remove tempo");
                TempoEdit::change (project.getEdit(), [&] { project.getEdit().tempoSequence.removeTempo (index, false); });
                repaint();
            });
        }
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    void showSigMenu (const MouseEvent& e)
    {
        auto& ts = project.getEdit().tempoSequence;
        auto beat = ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
        // snap to the start of the bar under the mouse
        auto bars = ts.toBarsAndBeats (ts.toTime (beat));
        auto barStart = ts.toBeats (te::tempo::BarsAndBeats { bars.bars, {} });

        // marker under the mouse?
        int sigIndex = -1;
        for (int i = 0; i < ts.getNumTimeSigs(); ++i)
        {
            auto x = view.secToX (ts.toTime (ts.getTimeSig (i)->getStartBeat()).inSeconds());
            if (std::abs (x - e.x) < 30 && e.x >= x - 4) sigIndex = i;
        }

        PopupMenu m;
        m.addSectionHeader (sigIndex >= 0 ? "Change time signature" : "Time signature from bar " + String (bars.bars + 1));
        for (auto s : { "4/4", "3/4", "2/4", "6/8", "12/8", "5/8", "7/8", "9/8", "5/4", "7/4" })
            m.addItem (s, [this, s, sigIndex, barStart]
            {
                auto& seq = project.getEdit().tempoSequence;
                project.getEdit().getUndoManager().beginNewTransaction ("Time signature");
                TempoEdit::change (project.getEdit(), [&]
                {
                    te::TimeSigSetting* sig = nullptr;
                    if (sigIndex >= 0) sig = seq.getTimeSig (sigIndex);
                    else if (auto added = seq.insertTimeSig (barStart)) sig = added.get();
                    if (sig != nullptr) sig->setStringTimeSig (s);
                });
                repaint();
                if (auto* p = getParentComponent()) p->repaint();
            });
        if (sigIndex > 0)
        {
            m.addSeparator();
            m.addItem ("Remove this time signature", [this, sigIndex]
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Remove time signature");
                TempoEdit::change (project.getEdit(), [&] { project.getEdit().tempoSequence.removeTimeSig (sigIndex); });
                repaint();
            });
        }
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    void timerCallback() override
    {
        if (dragIndex >= 0 || ! isShowing()) return;
        auto& tr = project.getEdit().getTransport();
        gate.add (view.startSec).add (view.pxPerSec).add (getWidth()).add (getHeight())
            .add (std::round (view.secToX (tr.getPosition().inSeconds()))).add (isMouseOver());
        if (gate.changed (1000.0)) repaint();
    }
    RedrawGate gate;
};
