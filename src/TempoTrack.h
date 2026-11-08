#pragma once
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
    TempoTrack (Project& p, ArrangeView& v) : project (p), view (v) { startTimerHz (10); }

    static constexpr int sigH = 18;

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto& ts = project.getEdit().tempoSequence;
        g.fillAll (c.ruler.darker (0.05f));
        g.setColour (c.line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.fillRect (0, sigH, getWidth(), 1);

        // time signatures
        g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        for (auto sig : ts.getTimeSigs())
        {
            auto x = (float) view.secToX (ts.toTime (sig->getStartBeat()).inSeconds());
            if (x > getWidth()) continue;
            g.setColour (c.accent2);
            g.fillRect (x, 2.0f, 1.5f, (float) sigH - 4.0f);
            g.drawText (String (sig->numerator.get()) + "/" + String (sig->denominator.get()),
                        Rectangle<float> (x + 4.0f, 0.0f, 50.0f, (float) sigH), Justification::centredLeft);
        }

        // tempo curve
        updateRange();
        auto a = tempoArea();
        g.setColour (c.line.withAlpha (0.4f));
        g.fillRect (a.getX(), a.getCentreY(), a.getWidth(), 1);
        Path p;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            auto bpm = ts.getBpmAt (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x))));
            auto y = bpmToY (bpm);
            if (x == 0) p.startNewSubPath ((float) x, y); else p.lineTo ((float) x, y);
        }
        g.setColour (c.green.withAlpha (0.9f));
        g.strokePath (p, PathStrokeType (1.6f));

        g.setFont (FontOptions (UI::fs (10.0f)));
        for (int i = 0; i < ts.getNumTempos(); ++i)
        {
            auto pt = pointPos (i);
            bool hot = i == dragIndex || i == hoverIndex;
            g.setColour (hot ? Colours::white : c.green);
            g.fillEllipse (pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f);
            if (pt.x < getWidth() - 40)
            {
                g.setColour (c.text2);
                g.drawText (String (ts.getTempo (i)->getBpm(), 1), Rectangle<float> (pt.x + 5.0f, pt.y - 13.0f, 50.0f, 12.0f), Justification::centredLeft);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& ts = project.getEdit().tempoSequence;
        project.getEdit().getUndoManager().beginNewTransaction ("Tempo");

        auto hit = pointAt (e.position);
        if (hit >= 0 && e.mods.isPopupMenu()) { showPointMenu (hit); return; }
        if (e.y < sigH || e.mods.isPopupMenu())
        {
            showSigMenu (e);
            return;
        }

        if (hit > 0 && e.mods.isAltDown()) { ts.removeTempo (hit, false); repaint(); return; }

        if (hit < 0)
        {
            auto beat = snapBeat (e.x);
            if (auto t = ts.insertTempo (te::BeatPosition::fromBeats (beat), yToBpm ((float) e.y), 1.0f))
                for (int i = 0; i < ts.getNumTempos(); ++i) if (ts.getTempo (i) == t.get()) hit = i;
        }
        dragIndex = hit;
        lockedRange = true;
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragIndex < 0) return;
        auto& ts = project.getEdit().tempoSequence;
        if (auto* t = ts.getTempo (dragIndex))
        {
            t->setBpm (jlimit (20.0, 400.0, (double) std::round (yToBpm ((float) e.y) * 10.0) / 10.0));
            if (dragIndex > 0 && ! e.mods.isShiftDown())     // the first tempo stays at bar 1; shift = BPM only
            {
                // kept between its neighbours (the list is never re-sorted, so a point dragged past one broke the order)
                double b = snapBeat (e.x);
                const double lo = ts.getTempo (dragIndex - 1)->getStartBeat().inBeats() + 0.25;
                if (auto* next = ts.getTempo (dragIndex + 1)) b = jmin (b, next->getStartBeat().inBeats() - 0.25);
                t->setStartBeat (te::BeatPosition::fromBeats (jmax (lo, b)));
            }
        }
        repaint();
    }

    void mouseUp (const MouseEvent&) override { dragIndex = -1; lockedRange = false; repaint(); }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto hit = pointAt (e.position);
        if (hit > 0) { project.getEdit().tempoSequence.removeTempo (hit, false); dragIndex = -1; repaint(); }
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
    bool lockedRange = false;

    Rectangle<int> tempoArea() const { return getLocalBounds().withTrimmedTop (sigH + 5).withTrimmedBottom (5); }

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
        m.addItem ("Jump to next tempo", true, ! ramp, [this, index] { if (auto* x = project.getEdit().tempoSequence.getTempo (index)) x->setCurve (1.0f); repaint(); });
        m.addItem ("Ramp to next tempo", true, ramp, [this, index] { if (auto* x = project.getEdit().tempoSequence.getTempo (index)) x->setCurve (0.0f); repaint(); });
        if (index > 0)
        {
            m.addSeparator();
            m.addItem ("Remove", [this, index] { project.getEdit().tempoSequence.removeTempo (index, false); repaint(); });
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
                te::TimeSigSetting* sig = nullptr;
                if (sigIndex >= 0) sig = seq.getTimeSig (sigIndex);
                else if (auto added = seq.insertTimeSig (barStart)) sig = added.get();
                if (sig != nullptr) sig->setStringTimeSig (s);
                repaint();
                if (auto* p = getParentComponent()) p->repaint();
            });
        if (sigIndex > 0)
        {
            m.addSeparator();
            m.addItem ("Remove this time signature", [this, sigIndex] { project.getEdit().tempoSequence.removeTimeSig (sigIndex); repaint(); });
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
