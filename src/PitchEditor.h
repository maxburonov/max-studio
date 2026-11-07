#pragma once
// included from Main.cpp (before AudioEditor.h)

//==============================================================================
// Max Studio Pitch - the "Pitch" view of the audio editor (stage 1).
// The clip's audio is analysed in the background with mspitch::PYin (F0 + voicing, 5 ms); the view draws the pitch
// curve on a cent axis that is not tied to 12 notes: 12-TET lines faintly, the chosen scale's centres (any cents) as
// dashed violet lines, a histogram of where the singer actually sits, a confidence colour (uncertain parts grey).
// The look follows the reference the user chose: near-black navy, lavender, white curve.
// Notes (blobs), the F1-F12 tools, the inspector and AI come in stage 2.
#include "mspitch/analysis/PYin.h"
#include "mspitch/analysis/Notes.h"
#include "mspitch/edit/NoteEdits.h"
#include <set>
#include "mspitch/core/Units.h"
#include "mspitch/tuning/Scale.h"

namespace PitchLook
{
    // the surfaces follow the DAW's theme (a touch of navy left in the canvas); the pitch colours below stay
    inline Colour bg()        { return P().lane.interpolatedWith (Colour (0xff0d0e15), 0.22f); }
    inline Colour band()      { return bg().interpolatedWith (Colours::white, 0.022f); }
    inline Colour panel()     { return P().bg1; }
    inline Colour card()      { return P().bg2; }
    inline Colour line()      { return P().line; }
    inline Colour lineC()     { return P().line2; }
    inline Colour lavender()  { return Colour (0xffa99bf3); }
    inline Colour violet()    { return Colour (0xff7c5cff); }
    inline Colour accent()    { return Colour (0xff6a57e8); }
    inline Colour label()     { return Colour (0xffb9a8ff); }
    inline Colour text()      { return P().text.interpolatedWith (Colour (0xffd6d6de), 0.4f); }
    inline Colour dim()       { return P().text3; }
    inline Colour uncertain() { return Colour (0xff6e6e84); }
}

// the scales offered (stage 1): 12-TET and the sample with quarter tones; more profiles come as JSON files
namespace PitchScales
{
    inline const char* sampleQuarterTones()
    {
        return R"({ "format": "mspitch-scale", "version": 1, "id": "sample-quarter-tones",
                    "name": "Sample: quarter tones", "system": "custom", "placeholder": true,
                    "notes": "SAMPLE / PLACEHOLDER only - shows centres between the 12-TET notes. Not maqom data.",
                    "root": { "cents": 6200 }, "period": 1200,
                    "degrees": [ { "name": "1", "cents": 0 }, { "name": "2", "cents": 150 }, { "name": "3", "cents": 300 },
                                 { "name": "4", "cents": 500 }, { "name": "5", "cents": 700 }, { "name": "6", "cents": 850 },
                                 { "name": "7", "cents": 1000 } ] })";
    }
    inline mspitch::Scale byIndex (int i, double rootCents)
    {
        if (i == 1)
            if (auto s = mspitch::scaleFromJson (sampleQuarterTones())) { auto x = *s; x.rootCents = rootCents; return x; }
        return mspitch::Scale::twelveTet (rootCents);
    }
}

class PitchCanvas : public Component, private Timer, private ValueTree::Listener
{
public:
    explicit PitchCanvas (Project& p) : project (p)
    {
        setOpaque (true);
        for (auto* b : { &scaleBox, &rootBox, &chanBox }) { addAndMakeVisible (*b); b->setColour (ComboBox::backgroundColourId, PitchLook::band()); }
        scaleBox.addItem ("12-TET", 1);
        scaleBox.addItem (String (CharPointer_UTF8 ("Namuna: chorak tonlar (placeholder)")), 2);
        scaleBox.addSeparator();
        scaleBox.addItem (String (CharPointer_UTF8 ("Scale yuklash (JSON)\xe2\x80\xa6")), 10);
        scaleBox.setTooltip ("Scale / maqom: the note centres drawn as violet lines (any cents). Placeholder profiles are only examples");
        scaleBox.onChange = [this] { scaleChosen(); };
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        for (int i = 0; i < 12; ++i) rootBox.addItem (names[i], i + 1);
        rootBox.setTooltip ("Tonic (root) of the scale");
        rootBox.onChange = [this] { scale.rootCents = 6000.0 + (rootBox.getSelectedId() - 1) * 100.0; storeScale(); repaint(); };
        chanBox.addItem ("Mix", 1); chanBox.addItem ("L", 2); chanBox.addItem ("R", 3);
        chanBox.setTooltip ("Which channel of a stereo file is analysed");
        chanBox.onChange = [this] { startAnalysis(); };
        addAndMakeVisible (fitB); fitB.setTooltip ("Show the whole clip (double-click the canvas does the same)");
        fitB.onClick = [this] { fitToClip(); };
        setWantsKeyboardFocus (true);
        startTimerHz (30);
    }
    ~PitchCanvas() override
    {
        if (job != nullptr) job->cancel = true;
        if (clip != nullptr) clip->state.removeListener (this);
    }

    void setClip (te::WaveAudioClip* c)
    {
        if (c == clip.get()) return;
        if (clip != nullptr) clip->state.removeListener (this);
        clip = c;
        selection.clear(); hoverNote = -1;
        if (clip != nullptr) clip->state.addListener (this);
        restoreScale();
        startAnalysis();
        loadEdits();                            // after the job is chosen, so the curve is never built on another clip's analysis
        fitToClip();
    }

    // ---- tools (F1 - F12; stage 2a: Select, Pitch, Vibrato, Drift)
    enum Tool { selectTool = 0, pitchTool, vibratoTool, driftTool, formantTool, gainTool, fadeTool, sibilantTool, timingTool, attackTool, splitTool, aiTool };
    void setTool (int t) { if (t >= 0 && t <= driftTool) { tool = t; repaint(); } }
    int getTool() const { return tool; }

    // ---- analysis (a background thread; results are cached for the session per file + channel)
    struct Job
    {
        std::atomic<double> progress { 0.0 };
        std::atomic<bool> done { false }, cancel { false }, failed { false };
        mspitch::F0Track track;
        double duration = 0.0, sampleRate = 44100.0;
        int channels = 1;
        std::vector<float> histogram;           // 10-cent bins of voiced frames (absolute cents 0 .. 12000)
        std::vector<mspitch::Note> notes;       // the rule-based note split (stage 1 preview)
        double analyseSeconds = 0.0;
    };

    std::shared_ptr<Job> getJob() const { return job; }

    void paint (Graphics& g) override
    {
        using namespace PitchLook;
        g.fillAll (bg());
        const auto L = layout();
        g.setColour (panel()); g.fillRect (L.bar);
        auto mini = L.mini.withX (0).withWidth (L.mini.getRight());
        auto timeRuler = L.timeRuler;
        auto ruler = L.ruler;
        auto plot = L.plot;
        drawTools (g, L.tools);
        if (! L.insp.isEmpty()) drawInspector (g, L.insp);

        drawStatus (g);
        if (clip == nullptr) { g.setColour (dim()); g.setFont (FontOptions (UI::fs (13.0f))); g.drawText ("Double-click an audio clip to edit its pitch here", plot, Justification::centred); return; }

        // semitone bands (the black keys a shade lighter), 12-TET lines, finer lines when zoomed in
        const double pxPer100 = 100.0 / (centsHi - centsLo) * plot.getHeight();
        g.saveState();
        g.reduceClipRegion (plot);           // (the bands past the view would paint over the bars above)
        for (int m = (int) std::floor (centsLo / 100.0) - 1; m <= (int) std::ceil (centsHi / 100.0) + 1; ++m)
        {
            const int pc = ((m % 12) + 12) % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            const auto yTop = (float) centsToY (m * 100.0 + 50.0, plot), yBot = (float) centsToY (m * 100.0 - 50.0, plot);
            if (black) { g.setColour (band()); g.fillRect (Rectangle<float> ((float) plot.getX(), yTop, (float) plot.getWidth(), yBot - yTop)); }
            g.setColour (pc == 0 ? lineC() : line());
            g.fillRect ((float) plot.getX(), (float) centsToY (m * 100.0, plot), (float) plot.getWidth(), 1.0f);
            if (pxPer100 > 90)
                for (int q : { 25, 50, 75 })
                { g.setColour (line().withAlpha (0.45f)); g.fillRect ((float) plot.getX(), (float) centsToY (m * 100.0 + q, plot), (float) plot.getWidth(), 1.0f); }
        }
        g.restoreState();
        // time grid (seconds)
        {
            const double span = viewEnd - viewStart;
            const double steps[] = { 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120 };
            double st = 120; for (auto s : steps) if (span / s <= 14) { st = s; break; }
            g.setColour (panel()); g.fillRect (timeRuler.withX (0).withRight (timeRuler.getRight()));
            g.setFont (FontOptions (UI::fs (9.5f)));
            for (double t = std::ceil (viewStart / st) * st; t <= viewEnd; t += st)
            {
                const float x = (float) timeToX (t, plot);
                g.setColour (line()); g.fillRect (x, (float) plot.getY(), 1.0f, (float) plot.getHeight());
                g.setColour (dim()); g.drawText (st < 1 ? String (t, 2) + "s" : String ((int) t / 60) + ":" + String ((int) t % 60).paddedLeft ('0', 2),
                                                 Rectangle<float> (x + 3, (float) timeRuler.getY(), 60, (float) timeRuler.getHeight()), Justification::centredLeft);
            }
            // the part of the file the clip plays
            auto [u0, u1] = usedRange();
            g.setColour (lavender().withAlpha (0.05f));
            const float x0 = (float) timeToX (u0, plot), x1 = (float) timeToX (u1, plot);
            g.fillRect (Rectangle<float> (x0, (float) plot.getY(), x1 - x0, (float) plot.getHeight()));
            g.setColour (lavender().withAlpha (0.35f));
            g.fillRect (x0, (float) timeRuler.getBottom() - 2.0f, x1 - x0, 2.0f);
        }
        // the scale's centres: dashed violet lines with their names
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (plot);
            g.setFont (FontOptions (UI::fs (10.0f)));
            const double rel0 = centsLo - scale.rootCents;
            for (int o = (int) std::floor (rel0 / scale.periodCents) - 1; o <= (int) std::ceil ((centsHi - scale.rootCents) / scale.periodCents); ++o)
                for (auto& d : scale.degrees)
                {
                    const double c = scale.rootCents + o * scale.periodCents + d.cents;
                    if (c < centsLo - 20 || c > centsHi + 20) continue;
                    const float y = (float) centsToY (c, plot);
                    Path dash; dash.startNewSubPath ((float) plot.getX(), y); dash.lineTo ((float) plot.getRight(), y);
                    const float pattern[] = { 6.0f, 4.0f };
                    PathStrokeType (1.2f).createDashedStroke (dash, dash, pattern, 2);
                    g.setColour (violet().withAlpha (scale.system == "12tet" ? 0.30f : 0.55f)); g.fillPath (dash);
                    if (scale.system != "12tet" || pxPer100 > 26)
                    {
                        g.setColour (label().withAlpha (0.85f));
                        const String tag = String (mspitch::centsToName (c)) + (d.name.empty() || scale.system == "12tet" ? String() : String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (d.name));
                        g.drawText (tag, Rectangle<float> ((float) plot.getRight() - 160.0f, y - 14.0f, 154.0f, 12.0f), Justification::centredRight, false);
                    }
                }
        }

        // the pitch curve
        if (job != nullptr && job->done && ! job->failed) drawCurve (g, plot);
        else if (job != nullptr && ! job->failed)
        {
            g.setColour (dim()); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText ("Analysing pitch  " + String (roundToInt (job->progress.load() * 100)) + "%", plot, Justification::centred);
        }
        else if (job != nullptr && job->failed)
        { g.setColour (Colour (0xffff7a6e)); g.setFont (FontOptions (UI::fs (13.0f))); g.drawText ("The audio file could not be read", plot, Justification::centred); }

        // the pitch ruler with note names and the histogram of where the voice sits
        g.setColour (panel()); g.fillRect (ruler);
        g.setColour (line()); g.fillRect (ruler.getRight() - 1, ruler.getY(), 1, ruler.getHeight());
        if (job != nullptr && job->done && ! job->histogram.empty())
        {
            float peak = 1e-6f; for (auto v : job->histogram) peak = jmax (peak, v);
            for (int b = 0; b < (int) job->histogram.size(); ++b)
            {
                const double c = b * 10.0;
                if (c < centsLo || c > centsHi || job->histogram[(size_t) b] <= 0) continue;
                const float w = 16.0f * std::sqrt (job->histogram[(size_t) b] / peak);
                const float y = (float) centsToY (c + 5.0, ruler);
                g.setColour (violet().withAlpha (0.65f));
                g.fillRect ((float) ruler.getRight() - 2.0f - w, y - 1.0f, w, jmax (1.5f, (float) (pxPer100 / 10.0) - 0.5f));
            }
        }
        g.setFont (FontOptions (UI::fs (10.5f)));
        for (int m = (int) std::ceil (centsLo / 100.0); m <= (int) std::floor (centsHi / 100.0); ++m)
        {
            const int pc = ((m % 12) + 12) % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            if (pxPer100 < 9 && pc != 0) continue;
            if (pxPer100 < 16 && black) continue;
            g.setColour (black ? dim().withAlpha (0.7f) : text());
            g.drawText (mspitch::centsToName (m * 100.0, false), Rectangle<float> ((float) ruler.getX(), (float) centsToY (m * 100.0, ruler) - 7.0f, (float) ruler.getWidth() - 22.0f, 14.0f), Justification::centredRight, false);
        }

        drawMiniMap (g, mini);

        // playhead
        if (auto ph = playheadSeconds(); ph >= viewStart && ph <= viewEnd)
        {
            g.setColour (Colours::white.withAlpha (0.9f));
            g.fillRect ((float) timeToX (ph, plot) - 0.5f, (float) timeRuler.getY(), 1.2f, (float) (plot.getBottom() - timeRuler.getY()));
        }
        // the cursor readout
        if (hover && plot.contains (hoverPos))
        {
            const double c = yToCents (hoverPos.y, plot), hz = mspitch::centsToHz (c);
            auto m = scale.nearest (c);
            g.setColour (Colours::white.withAlpha (0.10f));
            g.fillRect ((float) plot.getX(), (float) hoverPos.y, (float) plot.getWidth(), 1.0f);
            String t = String (mspitch::centsToName (c)) + " c  " + String (CharPointer_UTF8 ("\xc2\xb7  ")) + String (hz, 1) + " Hz";
            if (m.degree >= 0 && scale.system != "12tet") t << String (CharPointer_UTF8 ("  \xc2\xb7  ")) << (m.deviation >= 0 ? "+" : "") << String (roundToInt (m.deviation)) << " c from " << String (scale.degrees[(size_t) m.degree].name);
            auto box = Rectangle<float> ((float) plot.getRight() - 300.0f, (float) plot.getBottom() - 26.0f, 292.0f, 20.0f);
            g.setColour (panel().withAlpha (0.92f)); g.fillRoundedRectangle (box, 6.0f);
            g.setColour (text()); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (t, box.reduced (8, 0), Justification::centredRight, true);
        }
        if (drag == Drag::marquee && ! marquee.isEmpty())
        {
            g.setColour (lavender().withAlpha (0.10f)); g.fillRect (marquee);
            g.setColour (lavender().withAlpha (0.7f)); g.drawRect (marquee, 1);
        }
        if ((drag == Drag::note || drag == Drag::transition || hoverJoin >= 0) && dragLabel.isNotEmpty())
        {
            auto box = Rectangle<float> ((float) hoverPos.x + 14.0f, (float) hoverPos.y - 28.0f, 150.0f, 20.0f);
            g.setColour (accent()); g.fillRoundedRectangle (box, 6.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (dragLabel, box.reduced (8, 0), Justification::centredLeft, true);
        }
    }

    void resized() override
    {
        auto bar = getLocalBounds().removeFromTop (barH).reduced (8, 4);
        scaleBox.setBounds (bar.removeFromLeft (230)); bar.removeFromLeft (6);
        rootBox.setBounds (bar.removeFromLeft (62)); bar.removeFromLeft (6);
        chanBox.setBounds (bar.removeFromLeft (62)); bar.removeFromLeft (6);
        chanBox.setVisible (job != nullptr && job->channels > 1);
        fitB.setBounds (bar.removeFromRight (56));
    }

    // ---- mouse: wheel scrolls time, Shift = pitch, Cmd = zoom time, Option = zoom pitch; double-click = fit
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        auto plot = plotArea();
        const double dy = w.deltaY, dx = w.deltaX;
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            const double t = xToTime (e.position.x, plot), f = std::pow (0.82, dy * 4.0);
            const double ns = jlimit (0.05, jmax (1.0, duration() * 1.2), (viewEnd - viewStart) * f);
            viewStart = t - (t - viewStart) * ns / (viewEnd - viewStart); viewEnd = viewStart + ns;
        }
        else if (e.mods.isAltDown())
        {
            const double c = yToCents (e.position.y, plot), f = std::pow (0.82, dy * 4.0);
            const double ns = jlimit (150.0, 6000.0, (centsHi - centsLo) * f);
            centsLo = c - (c - centsLo) * ns / (centsHi - centsLo); centsHi = centsLo + ns;
        }
        else if (e.mods.isShiftDown() && std::abs (dx) < 1e-6)
        {
            const double d = dy * (centsHi - centsLo) * 0.3;
            centsLo += d; centsHi += d;
        }
        else
        {
            const double span = viewEnd - viewStart;
            const double d = -(std::abs (dx) > 1e-6 ? dx : dy) * span * 0.3;
            viewStart += d; viewEnd += d;
            if (std::abs (dx) > 1e-6 && std::abs (dy) > 1e-6) { const double c = dy * (centsHi - centsLo) * 0.3; centsLo += c; centsHi += c; }
        }
        clampView();
        repaint();
    }

    void mouseMove (const MouseEvent& e) override
    {
        hover = true; hoverPos = e.getPosition();
        const bool inPlot = layout().plot.contains (hoverPos);
        hoverJoin = inPlot ? joinAt (e.position) : -1;
        const int h = inPlot && hoverJoin < 0 ? noteAt (e.position) : -1;
        if (h != hoverNote) hoverNote = h;
        dragLabel = hoverJoin >= 0 ? joinLabel (hoverJoin) : String();
        setMouseCursor ((hoverNote >= 0 && tool != selectTool) || hoverJoin >= 0 ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
        repaint();
    }
    void mouseExit (const MouseEvent&) override  { hover = false; hoverNote = -1; hoverJoin = -1; dragLabel = {}; repaint(); }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        const auto L = layout();
        if (! L.plot.contains (e.getPosition())) return;
        if (const int j = joinAt (e.position); j >= 0)
        {   // the transition back to the sung length
            beginEdit ("Pitch: transition as sung");
            auto ne = edits.get (job->notes[(size_t) j + 1]); ne.transition = 1.0; edits.set (ne);
            commitEdits(); dragLabel = joinLabel (j); return;
        }
        const int n = noteAt (e.position);
        if (n < 0) { fitToClip(); return; }
        // double-click a note: straight onto its scale centre (all selected notes when it is one of them)
        if (! selection.count (n)) selection = { n };
        beginEdit ("Pitch: snap to the scale");
        for (int i : selection)
        {
            auto ne = edits.get (job->notes[(size_t) i]);
            ne.centerCorrection = 1.0;
            edits.set (ne);
        }
        commitEdits();
    }

    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus();
        const auto L = layout();
        const auto pos = e.getPosition();
        hoverPos = pos;
        if (L.mini.contains (pos)) { drag = Drag::mini; moveMiniTo (e.position.x); return; }
        if (L.timeRuler.contains (pos)) { setPlayhead (xToTime (e.position.x, L.plot)); return; }
        if (L.tools.contains (pos)) { toolsClick (pos, L.tools); return; }
        if (! L.insp.isEmpty() && L.insp.contains (pos)) { inspectorDown (pos, L.insp); return; }
        if (! L.plot.contains (pos) || job == nullptr || ! job->done) return;
        if (e.mods.isMiddleButtonDown() || (e.mods.isAltDown() && noteAt (e.position) < 0))
        {   // middle button, or Option on the empty canvas: move the view
            drag = Drag::pan; panStart = pos; panView = { viewStart, viewEnd, centsLo, centsHi };
            setMouseCursor (MouseCursor::DraggingHandCursor); return;
        }
        if (const int j = joinAt (e.position); j >= 0)
        {
            drag = Drag::transition; dragNote = j + 1; dragStart = pos; dragFrom = edits;
            beginEdit ("Pitch: transition");
            return;
        }
        const int n = noteAt (e.position);
        if (n < 0)
        {
            if (! e.mods.isShiftDown() && ! e.mods.isCommandDown()) selection.clear();
            drag = Drag::marquee; dragStart = pos; marquee = {};
            repaint(); return;
        }
        if (e.mods.isShiftDown() || e.mods.isCommandDown()) { if (selection.count (n)) selection.erase (n); else selection.insert (n); }
        else if (! selection.count (n)) selection = { n };
        if (tool == selectTool) { repaint(); return; }
        drag = Drag::note; dragNote = n; dragStart = pos; dragFrom = edits;
        beginEdit (tool == pitchTool ? "Pitch: move notes" : tool == vibratoTool ? "Pitch: vibrato" : "Pitch: drift");
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        const auto L = layout();
        hoverPos = e.getPosition();
        if (drag == Drag::mini) { moveMiniTo (e.position.x); return; }
        if (drag == Drag::inspector) { inspectorDrag (e.getPosition(), L.insp); return; }
        if (drag == Drag::pan)
        {
            const double dt = (double) (e.getPosition().x - panStart.x) / jmax (1, L.plot.getWidth()) * (panView[1] - panView[0]);
            const double dc = (double) (e.getPosition().y - panStart.y) / jmax (1, L.plot.getHeight()) * (panView[3] - panView[2]);
            viewStart = panView[0] - dt; viewEnd = panView[1] - dt; centsLo = panView[2] + dc; centsHi = panView[3] + dc;
            clampView(); repaint(); return;
        }
        if (drag == Drag::marquee)
        {
            marquee = Rectangle<int> (dragStart, e.getPosition()).getIntersection (L.plot);
            for (int i = 0; i < (int) job->notes.size(); ++i)
                if (marquee.toFloat().intersects (blobRect ((size_t) i, L.plot))) selection.insert (i);
            repaint(); return;
        }
        if (drag == Drag::transition && dragNote > 0)
        {   // up = a longer, softer glide; down = shorter, sharper (0.25 .. 4 x the sung length)
            const double dy = (double) (dragStart.y - e.getPosition().y);
            edits = dragFrom;
            auto ne = edits.get (job->notes[(size_t) dragNote]);
            ne.transition = jlimit (0.25, 4.0, dragFrom.get (job->notes[(size_t) dragNote]).transition * std::pow (2.0, dy / (e.mods.isAltDown() ? 400.0 : 80.0)));
            if (std::abs (ne.transition - 1.0) < 0.03) ne.transition = 1.0;          // a soft catch at "as sung"
            edits.set (ne);
            recomputeCurve();
            dragLabel = joinLabel (dragNote - 1);
            repaint(); return;
        }
        if (drag != Drag::note || dragNote < 0) return;
        const double dy = (double) (dragStart.y - e.getPosition().y);
        edits = dragFrom;
        if (tool == pitchTool)
        {
            double cents = dy / jmax (1, L.plot.getHeight()) * (centsHi - centsLo);
            if (e.mods.isAltDown()) cents *= 0.1;                                   // fine: one cent at a time
            const auto& dn = job->notes[(size_t) dragNote];
            const double from = dragFrom.editedCentre (dn, scale);
            double to = from + cents;
            if (! e.mods.isShiftDown() && ! e.mods.isAltDown()) to = scale.nearest (to).targetCents;   // onto the scale's centres
            else if (e.mods.isAltDown()) to = std::round (to);
            const double delta = to - from;
            for (int i : selection)
            {
                auto ne = dragFrom.get (job->notes[(size_t) i]);
                const double before = dragFrom.editedCentre (job->notes[(size_t) i], scale);
                ne.centerCorrection = 0.0;                                         // the move says where it goes
                ne.shiftCents = before + delta - job->notes[(size_t) i].centreCents;
                edits.set (ne);
            }
            auto m = scale.nearest (to);
            dragLabel = String (mspitch::centsToName (to)) + " c";
            if (m.degree >= 0 && scale.system != "12tet" && std::abs (m.deviation) < 0.5) dragLabel << String (CharPointer_UTF8 ("  \xc2\xb7  ")) << String (scale.degrees[(size_t) m.degree].name);
        }
        else
        {
            const double v = dy / 150.0;
            for (int i : selection)
            {
                auto ne = dragFrom.get (job->notes[(size_t) i]);
                if (tool == vibratoTool) ne.ornamentPreserve = jlimit (0.0, 2.0, ne.ornamentPreserve + v);
                else                     ne.driftPreserve = jlimit (0.0, 1.0, ne.driftPreserve + v);
                edits.set (ne);
            }
            const auto ne = edits.get (job->notes[(size_t) dragNote]);
            dragLabel = (tool == vibratoTool ? "Vibrato " : "Drift ") + String (roundToInt ((tool == vibratoTool ? ne.ornamentPreserve : ne.driftPreserve) * 100)) + "%";
        }
        recomputeCurve();
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (drag == Drag::note || drag == Drag::inspector || drag == Drag::transition) commitEdits();
        if (drag == Drag::pan) setMouseCursor (MouseCursor::NormalCursor);
        drag = Drag::none; dragNote = -1; dragSlider = -1; marquee = {}; dragLabel = {};
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        const int kc = k.getKeyCode();
        for (int i = 0; i < 12; ++i)
            if (kc == KeyPress::F1Key + i) { setTool (i); return true; }
        if (k == KeyPress ('a', ModifierKeys::commandModifier, 0) && job != nullptr && job->done)
        { selection.clear(); for (int i = 0; i < (int) job->notes.size(); ++i) selection.insert (i); repaint(); return true; }
        if (k == KeyPress::escapeKey && ! selection.empty()) { selection.clear(); repaint(); return true; }
        if ((k == KeyPress::backspaceKey || k == KeyPress::deleteKey) && ! selection.empty()) { resetSelected(); return true; }
        return false;
    }

    // for the tests / screenshots
    void selectNotes (std::set<int> s) { selection = std::move (s); repaint(); }
    void editForTest (int note, double shift, double orn, double drift, double cc)
    {
        if (job == nullptr || ! job->done || note < 0 || note >= (int) job->notes.size()) return;
        beginEdit ("Pitch: test edit");
        auto ne = edits.get (job->notes[(size_t) note]);
        ne.shiftCents = shift; ne.ornamentPreserve = orn; ne.driftPreserve = drift; ne.centerCorrection = cc;
        edits.set (ne); commitEdits();
    }
    const mspitch::NoteEdits& getEdits() const { return edits; }
    int widestNote() const      // the longest note (in the demo voice: a vibrato note), for the screenshots
    {
        int best = -1; double w = -1;
        for (int i = 0; i < noteCount(); ++i) if (const auto& n = job->notes[(size_t) i]; n.end - n.start > w) { w = n.end - n.start; best = i; }
        return best;
    }
    // screenshots: move the note after the first touching pair, lengthen its glide, show the handle
    int moveJoinForTest (double shift, double factor)
    {
        for (int i = 0; i < (int) joins.size(); ++i)
            if (joins[(size_t) i].legato)
            {
                beginEdit ("Pitch: test transition");
                auto ne = edits.get (job->notes[(size_t) i + 1]); ne.shiftCents = shift; ne.transition = factor; edits.set (ne);
                commitEdits();
                hoverJoin = i; hover = true; hoverPos = joinPoint (i, plotArea()).toInt(); dragLabel = joinLabel (i);
                repaint(); return i;
            }
        return -1;
    }
    int noteCount() const { return job != nullptr && job->done ? (int) job->notes.size() : 0; }
    void correctPitchForTest (double cc, double drift) { correctPitch (cc, drift); }

    // the view (for tests and the editor)
    void setView (double t0, double t1, double c0, double c1) { viewStart = t0; viewEnd = t1; centsLo = c0; centsHi = c1; clampView(); repaint(); }
    const mspitch::Scale& getScale() const { return scale; }
    void chooseScale (int index) { scaleBox.setSelectedId (index + 1, sendNotificationSync); }

private:
    static constexpr int barH = 32, toolsH = 34, miniH = 22, rulerH = 18, rulerW = 72, inspW = 262;
    struct Layout { Rectangle<int> bar, tools, mini, timeRuler, ruler, plot, insp; };
    Layout layout() const
    {
        Layout L;
        auto r = getLocalBounds();
        L.bar = r.removeFromTop (barH);
        L.tools = r.removeFromTop (toolsH);
        if (getWidth() > 900) L.insp = r.removeFromRight (inspW);
        L.mini = r.removeFromTop (miniH);
        L.timeRuler = r.removeFromTop (rulerH);
        L.ruler = r.removeFromLeft (rulerW);
        L.timeRuler = L.timeRuler.withTrimmedLeft (rulerW);
        L.plot = r;
        return L;
    }
    // edits
    mspitch::NoteEdits edits;
    mspitch::EditedCurve curve;
    std::set<int> selection;
    int tool = pitchTool;
    bool showOriginal = true;
    // a drag in progress
    enum class Drag { none, marquee, note, inspector, mini, pan, transition } drag = Drag::none;
    int dragNote = -1, dragSlider = -1;
    Point<int> dragStart;
    mspitch::NoteEdits dragFrom;
    Rectangle<int> marquee;
    String dragLabel;
    Project& project;
    te::WaveAudioClip::Ptr clip;
    std::shared_ptr<Job> job;
    String jobKey;
    double viewStart = 0, viewEnd = 5, centsLo = 5400, centsHi = 7400;
    mspitch::Scale scale = mspitch::Scale::twelveTet (6000.0);
    ComboBox scaleBox, rootBox, chanBox;
    UI::FlatButton fitB { "Fit" };
    bool hover = false, draggingMini = false;
    int hoverNote = -1;
    Point<int> hoverPos, panStart;
    std::array<double, 4> panView {};
    double lastPlayhead = -1;
    std::unique_ptr<FileChooser> chooser;

    static std::map<String, std::shared_ptr<Job>>& cache() { static std::map<String, std::shared_ptr<Job>> m; return m; }

    Rectangle<int> plotArea() const { return layout().plot; }
    double timeToX (double t, Rectangle<int> a) const { return a.getX() + (t - viewStart) / jmax (1e-9, viewEnd - viewStart) * a.getWidth(); }
    double xToTime (float x, Rectangle<int> a) const { return viewStart + ((double) x - a.getX()) / jmax (1, a.getWidth()) * (viewEnd - viewStart); }
    double centsToY (double c, Rectangle<int> a) const { return a.getBottom() - (c - centsLo) / jmax (1e-9, centsHi - centsLo) * a.getHeight(); }
    double yToCents (int y, Rectangle<int> a) const { return centsLo + (double) (a.getBottom() - y) / jmax (1, a.getHeight()) * (centsHi - centsLo); }

    double duration() const { return job != nullptr && job->duration > 0 ? job->duration : (clip != nullptr ? clip->getSourceLength().inSeconds() : 5.0); }

    // the seconds of the source file that the clip plays
    std::pair<double, double> usedRange() const
    {
        if (clip == nullptr) return { 0, 0 };
        const double speed = jmax (0.001, clip->getSpeedRatio());
        const double off = clip->getPosition().getOffset().inSeconds() * speed;
        return { off, off + clip->getPosition().getLength().inSeconds() * speed };
    }

    double playheadSeconds() const
    {
        if (clip == nullptr) return -1;
        auto pos = project.getEdit().getTransport().getPosition().inSeconds();
        auto p = clip->getPosition();
        if (pos < p.getStart().inSeconds() || pos > p.getEnd().inSeconds()) return -1;
        return (pos - p.getStart().inSeconds()) * jmax (0.001, clip->getSpeedRatio()) + p.getOffset().inSeconds() * jmax (0.001, clip->getSpeedRatio());
    }

    void setPlayhead (double src)
    {
        if (clip == nullptr) return;
        auto p = clip->getPosition();
        const double speed = jmax (0.001, clip->getSpeedRatio());
        const double t = p.getStart().inSeconds() + (src - p.getOffset().inSeconds() * speed) / speed;
        project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jlimit (p.getStart().inSeconds(), p.getEnd().inSeconds(), t)));
        repaint();
    }

    void clampView()
    {
        const double d = duration(), span = viewEnd - viewStart;
        if (viewStart < -span * 0.1) { viewStart = -span * 0.1; viewEnd = viewStart + span; }
        if (viewEnd > d + span * 0.1) { viewEnd = d + span * 0.1; viewStart = viewEnd - span; }
        const double cs = centsHi - centsLo;
        if (centsLo < 1800) { centsLo = 1800; centsHi = centsLo + cs; }
        if (centsHi > 10800) { centsHi = 10800; centsLo = centsHi - cs; }
    }

    void fitToClip()
    {
        auto [u0, u1] = usedRange();
        if (u1 <= u0) { u0 = 0; u1 = duration(); }
        const double pad = (u1 - u0) * 0.03;
        viewStart = u0 - pad; viewEnd = u1 + pad;
        // the pitch range the voice uses (from the histogram), with room around it
        if (job != nullptr && job->done && ! job->histogram.empty())
        {
            double total = 0; for (auto v : job->histogram) total += v;
            double acc = 0, lo = -1, hi = -1;
            for (size_t b = 0; b < job->histogram.size(); ++b)
            {
                acc += job->histogram[b];
                if (lo < 0 && acc >= total * 0.01) lo = (double) b * 10.0;
                if (hi < 0 && acc >= total * 0.99) hi = (double) b * 10.0;
            }
            if (lo > 0 && hi > lo) { centsLo = lo - 250; centsHi = hi + 250; if (centsHi - centsLo < 1000) { const double m = (lo + hi) / 2; centsLo = m - 500; centsHi = m + 500; } }
        }
        clampView();
        repaint();
    }

    void startAnalysis()
    {
        if (job != nullptr && ! job->done) job->cancel = true;
        job = nullptr;
        if (clip == nullptr) { repaint(); return; }
        const File file = clip->getOriginalFile();
        const int channel = chanBox.getSelectedId() <= 1 ? -1 : chanBox.getSelectedId() - 2;
        jobKey = file.getFullPathName() + "|" + String (file.getLastModificationTime().toMilliseconds()) + "|" + String (file.getSize()) + "|" + String (channel);
        if (auto it = cache().find (jobKey); it != cache().end() && ! it->second->failed) { job = it->second; fittedOnce = false; resized(); repaint(); return; }
        auto j = std::make_shared<Job>();
        job = j;
        fittedOnce = false;
        cache()[jobKey] = j;
        std::thread ([j, file, channel]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (file));
            if (reader == nullptr || reader->lengthInSamples <= 0) { j->failed = true; j->done = true; return; }
            mspitch::Signal sig;
            sig.sampleRate = reader->sampleRate;
            j->sampleRate = reader->sampleRate;
            j->channels = (int) reader->numChannels;
            const auto len = std::min<int64> (reader->lengthInSamples, (int64) (reader->sampleRate * 60 * 30));   // (30 minutes at most)
            sig.samples.assign ((size_t) len, 0.0f);
            AudioBuffer<float> buf ((int) reader->numChannels, 65536);
            for (int64 pos = 0; pos < len && ! j->cancel; pos += 65536)
            {
                const int n = (int) std::min<int64> (65536, len - pos);
                reader->read (&buf, 0, n, pos, true, true);
                for (int i = 0; i < n; ++i)
                {
                    float v = 0;
                    if (channel >= 0 && channel < buf.getNumChannels()) v = buf.getSample (channel, i);
                    else { for (int c = 0; c < buf.getNumChannels(); ++c) v += buf.getSample (c, i); v /= (float) jmax (1, buf.getNumChannels()); }
                    sig.samples[(size_t) (pos + i)] = v;
                }
                j->progress = 0.1 * (double) pos / (double) len;
            }
            j->duration = sig.durationSeconds();
            const auto t0 = Time::getMillisecondCounterHiRes();
            auto track = mspitch::PYin().analyse (sig, [j] (double p) { j->progress = 0.1 + 0.9 * p; return ! j->cancel.load(); });
            if (j->cancel) return;
            j->analyseSeconds = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            j->histogram.assign (1200, 0.0f);
            for (auto& f : track.frames)
                if (f.voiced && f.confidence > 0.3)
                {
                    const int b = (int) std::floor (f.cents / 10.0);
                    if (b >= 0 && b < 1200) j->histogram[(size_t) b] += 1.0f;
                }
            j->notes = mspitch::splitNotes (track);
            j->track = std::move (track);
            j->done = true;
        }).detach();
        resized();
        repaint();
    }

    void timerCallback() override
    {
        if (job != nullptr && ! job->done) { repaint(); return; }
        if (job != nullptr && job->done && ! fittedOnce) { fittedOnce = true; recomputeCurve(); resized(); fitToClip(); }
        const double ph = playheadSeconds();
        if (std::abs (ph - lastPlayhead) > 1e-4)
        {
            // follow the playhead while playing (page by page)
            if (ph >= 0 && project.getEdit().getTransport().isPlaying() && (ph > viewEnd || ph < viewStart))
            { const double span = viewEnd - viewStart; viewStart = ph - span * 0.1; viewEnd = viewStart + span; repaint(); }
            else
            {
                auto plot = plotArea();
                for (auto t : { lastPlayhead, ph })
                    if (t >= viewStart && t <= viewEnd) repaint ((int) timeToX (t, plot) - 2, 0, 5, getHeight());
            }
            lastPlayhead = ph;
        }
    }
    bool fittedOnce = false;

    // the note blobs (reference look): a rounded lavender body, lighter under the pitch curve, a handle dot on top;
    // a note off its scale centre keeps its colour and gets a small dot and "+27 c"
    Rectangle<float> blobRect (size_t i, Rectangle<int> plot) const
    {
        const auto& n = job->notes[i];
        const float x0 = (float) timeToX (n.start, plot), x1 = (float) timeToX (n.end, plot);
        const float h = jlimit (14.0f, 30.0f, (float) jmap (n.rmsDb, -45.0, -10.0, 14.0, 30.0));
        const float y = (float) centsToY (edits.editedCentre (n, scale), plot);
        return { x0, y - h / 2, jmax (4.0f, x1 - x0 - 1.0f), h };
    }
    int noteAt (Point<float> p) const
    {
        if (job == nullptr || ! job->done) return -1;
        auto plot = plotArea();
        for (int i = 0; i < (int) job->notes.size(); ++i) if (blobRect ((size_t) i, plot).expanded (2).contains (p)) return i;
        return -1;
    }
    void drawNotes (Graphics& g, Rectangle<int> plot)
    {
        using namespace PitchLook;
        const auto& fr = job->track.frames;
        for (int i = 0; i < (int) job->notes.size(); ++i)
        {
            const auto& n = job->notes[(size_t) i];
            if (n.end < viewStart || n.start > viewEnd) continue;
            auto r = blobRect ((size_t) i, plot);
            const float rad = jmin (r.getHeight() * 0.42f, r.getWidth() * 0.5f);
            const bool hot = i == hoverNote, sel = selection.count (i) > 0;
            if (hot || sel) { g.setColour (lavender().withAlpha (sel ? 0.30f : 0.22f)); g.fillRoundedRectangle (r.expanded (4.0f), rad + 4.0f); }
            g.setGradientFill (ColourGradient (lavender().brighter (hot ? 0.25f : 0.08f).withAlpha (0.92f), r.getX(), r.getY(),
                                               lavender().darker (0.18f).withAlpha (0.82f), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, rad);
            // lighter under the curve, inside the blob
            {
                Graphics::ScopedSaveState ss (g);
                Path body; body.addRoundedRectangle (r, rad);
                g.reduceClipRegion (body);
                Path under; bool first = true;
                for (int f = n.firstFrame; f <= n.lastFrame; ++f)
                {
                    if (! fr[(size_t) f].voiced) continue;
                    const float px = (float) timeToX (fr[(size_t) f].time, plot), py = (float) centsToY (edited ((size_t) f), plot);
                    if (first) { under.startNewSubPath (px, r.getBottom()); under.lineTo (px, py); first = false; } else under.lineTo (px, py);
                }
                if (! first)
                {
                    under.lineTo (under.getCurrentPosition().x, r.getBottom()); under.closeSubPath();
                    g.setColour (Colours::white.withAlpha (0.16f)); g.fillPath (under);
                }
            }
            if (sel) { g.setColour (Colours::white); g.drawRoundedRectangle (r.reduced (0.5f), rad, 2.0f); }
            else { g.setColour (Colours::white.withAlpha (hot ? 0.55f : 0.22f)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f); }
            // the handle dot on top
            if (r.getWidth() > 10)
            {
                auto d = Rectangle<float> (7.0f, 7.0f).withCentre ({ r.getCentreX(), r.getY() });
                g.setColour (bg()); g.fillEllipse (d);
                g.setColour (Colours::white.withAlpha (0.9f)); g.drawEllipse (d, 1.3f);
            }
            // off the scale centre: a dot and the cents
            auto m = scale.nearest (edits.editedCentre (n, scale));
            if (m.degree >= 0 && std::abs (m.deviation) > 8.0 && n.confidence > 0.3)
            {
                g.setColour (std::abs (m.deviation) > 25.0 ? Colour (0xffff7a6e) : Colour (0xfff2b33d));
                g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ r.getRight() - rad * 0.6f, r.getY() + 3.5f }));
                if (r.getWidth() > 24 || hot)
                {
                    g.setColour (Colour (0xffcfc8f5).withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                    g.drawText ((m.deviation > 0 ? "+" : "") + String (roundToInt (m.deviation)) + " c", Rectangle<float> (r.getRight() + 4.0f, r.getCentreY() - 7.0f, 48.0f, 14.0f), Justification::centredLeft, false);
                }
            }
        }
    }

    void drawCurve (Graphics& g, Rectangle<int> plot)
    {
        using namespace PitchLook;
        Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (plot);
        const bool blobs = ! job->notes.empty();
        // the original curve of edited notes, as a faint dashed ghost
        if (showOriginal && ! edits.empty())
        {
            Path ghost;
            for (auto& n : job->notes)
            {
                if (edits.get (n).isIdentity()) continue;
                bool first = true;
                for (int f = n.firstFrame; f <= n.lastFrame; ++f)
                {
                    const auto& x = job->track.frames[(size_t) f];
                    if (! x.voiced) { first = true; continue; }
                    const float px = (float) timeToX (x.time, plot), py = (float) centsToY (x.cents, plot);
                    if (first) ghost.startNewSubPath (px, py); else ghost.lineTo (px, py);
                    first = false;
                }
            }
            Path dashed; const float pattern[] = { 4.0f, 3.0f };
            PathStrokeType (1.3f).createDashedStroke (dashed, ghost, pattern, 2);
            g.setColour (Colour (0xffff9f43).withAlpha (0.55f)); g.fillPath (dashed);
        }
        if (blobs) drawNotes (g, plot);
        const auto& fr = job->track.frames;
        if (fr.empty()) return;
        const double hop = job->track.hopSeconds;
        const int f0 = jmax (0, (int) std::floor (viewStart / hop) - 1), f1 = jmin ((int) fr.size() - 1, (int) std::ceil (viewEnd / hop) + 1);
        const double framesPerPx = (double) (f1 - f0) / jmax (1, plot.getWidth());
        const int stride = jmax (1, (int) std::floor (framesPerPx));        // far out: one point per pixel or so
        // two passes: a soft lavender ribbon (the "note" body, reference style), then the white line;
        // uncertain frames (low confidence) in grey
        for (int pass = 0; pass < 2; ++pass)
        {
            Path sure, unsure;
            bool inSure = false, inUnsure = false;
            double lastC = 0;
            for (int f = f0; f <= f1; f += stride)
            {
                const auto& x = fr[(size_t) f];
                const bool ok = x.voiced && std::abs (edited ((size_t) f) - lastC) < 300.0;
                const bool confident = x.confidence >= 0.35;
                const float px = (float) timeToX (x.time, plot), py = (float) centsToY (edited ((size_t) f), plot);
                if (! x.voiced) { inSure = inUnsure = false; lastC = 0; continue; }
                if (confident)
                {
                    if (! inSure || ! ok) sure.startNewSubPath (px, py); else sure.lineTo (px, py);
                    inSure = true; inUnsure = false;
                }
                else
                {
                    if (! inUnsure || ! ok) unsure.startNewSubPath (px, py); else unsure.lineTo (px, py);
                    inUnsure = true; inSure = false;
                }
                lastC = edited ((size_t) f);
            }
            if (pass == 0 && blobs) continue;
            if (pass == 0)
            {
                g.setColour (lavender().withAlpha (0.30f));
                g.strokePath (sure, PathStrokeType (9.0f, PathStrokeType::curved, PathStrokeType::rounded));
                g.setColour (lavender().withAlpha (0.55f));
                g.strokePath (sure, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            else
            {
                g.setColour (Colours::white.withAlpha (0.95f));
                g.strokePath (sure, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
                Path dashed; const float pattern[] = { 3.0f, 3.0f };
                PathStrokeType (1.4f).createDashedStroke (dashed, unsure, pattern, 2);
                g.setColour (uncertain()); g.fillPath (dashed);
            }
        }
        drawJoins (g, plot);
    }

    void drawMiniMap (Graphics& g, Rectangle<int> mini)
    {
        using namespace PitchLook;
        g.setColour (band()); g.fillRect (mini);
        auto m = mini.withTrimmedLeft (rulerW).reduced (0, 3);
        const double d = jmax (0.001, duration());
        if (job != nullptr && job->done && ! job->track.frames.empty())
        {
            // the whole clip's pitch, tiny
            const auto& fr = job->track.frames;
            const int step = jmax (1, (int) fr.size() / jmax (1, m.getWidth()));
            g.setColour (lavender().withAlpha (0.6f));
            for (size_t f = 0; f < fr.size(); f += (size_t) step)
                if (fr[f].voiced)
                {
                    const float x = (float) (m.getX() + fr[f].time / d * m.getWidth());
                    const float y = (float) (m.getBottom() - (fr[f].cents - (centsLo - 600)) / ((centsHi + 600) - (centsLo - 600)) * m.getHeight());
                    g.fillRect (x, jlimit ((float) m.getY(), (float) m.getBottom() - 1.0f, y), 1.0f, 1.0f);
                }
        }
        const float x0 = (float) (m.getX() + jmax (0.0, viewStart) / d * m.getWidth()), x1 = (float) (m.getX() + jmin (d, viewEnd) / d * m.getWidth());
        auto vr = Rectangle<float> (x0, (float) m.getY(), jmax (4.0f, x1 - x0), (float) m.getHeight());
        g.setColour (lavender().withAlpha (0.12f)); g.fillRoundedRectangle (vr, 4.0f);
        g.setColour (lavender().withAlpha (0.8f)); g.drawRoundedRectangle (vr.reduced (0.5f), 4.0f, 1.0f);
    }

    void moveMiniTo (float x)
    {
        auto m = layout().mini.withTrimmedLeft (rulerW);
        const double t = ((double) x - m.getX()) / jmax (1, m.getWidth()) * duration(), span = viewEnd - viewStart;
        viewStart = t - span / 2; viewEnd = viewStart + span;
        clampView(); repaint();
    }

    void drawStatus (Graphics& g)
    {
        using namespace PitchLook;
        auto bar = layout().bar.reduced (10, 0);
        bar.removeFromLeft (230 + 6 + 62 + 6 + (chanBox.isVisible() ? 62 + 6 : 0) + 4);
        bar.removeFromRight (64);
        g.setFont (FontOptions (UI::fs (11.0f)));
        String s;
        if (scale.placeholder) { g.setColour (Colour (0xfff2b33d)); g.drawText (String (CharPointer_UTF8 ("namuna \xe2\x80\x94 tasdiqlanmagan qiymatlar")), bar.removeFromLeft (220), Justification::centredLeft, false); }
        if (job != nullptr && job->done && ! job->failed)
            s << "F0: pYIN  " << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String (job->track.hopSeconds * 1000.0, 0) << " ms  "
              << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String ((int) job->track.frames.size()) << " frames  "
              << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String (roundToInt (job->duration / jmax (1e-3, job->analyseSeconds))) << String (CharPointer_UTF8 ("\xc3\x97")) << " real time";
        else if (job != nullptr && ! job->failed) s << "Analysing  " << roundToInt (job->progress.load() * 100) << "%";
        g.setColour (dim()); g.drawText (s, bar, Justification::centredRight, true);
    }

    // ---- the scale is kept with the clip (project file)
    void storeScale()
    {
        recomputeCurve();                       // centre correction aims at the new scale's centres
        if (clip == nullptr) return;
        clip->state.setProperty ("mspitchScale", String (mspitch::scaleToJson (scale)), nullptr);
    }
    void restoreScale()
    {
        scale = mspitch::Scale::twelveTet (6000.0);
        if (clip != nullptr)
            if (auto j = clip->state.getProperty ("mspitchScale").toString(); j.isNotEmpty())
                if (auto s = mspitch::scaleFromJson (j.toStdString())) scale = *s;
        scaleBox.setSelectedId (scale.system == "12tet" ? 1 : (scale.id == "sample-quarter-tones" ? 2 : 0), dontSendNotification);
        if (scaleBox.getSelectedId() == 0) scaleBox.setText (scale.name, dontSendNotification);
        const int pc = ((int) std::lround (scale.rootCents / 100.0) % 12 + 12) % 12;
        rootBox.setSelectedId (pc + 1, dontSendNotification);
    }
    void scaleChosen()
    {
        const int id = scaleBox.getSelectedId();
        if (id == 10)
        {
            chooser = std::make_unique<FileChooser> ("Load a scale (mspitch JSON)", File(), "*.json");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp = SafePointer<PitchCanvas> (this)] (const FileChooser& fc)
            {
                if (sp == nullptr) return;
                std::string err;
                if (fc.getResult().existsAsFile())
                    if (auto s = mspitch::loadScale (fc.getResult().getFullPathName().toStdString(), &err)) { sp->scale = *s; sp->storeScale(); }
                sp->restoreScale(); sp->repaint();
            });
            return;
        }
        if (id >= 1 && id <= 2) { scale = PitchScales::byIndex (id - 1, 6000.0 + (rootBox.getSelectedId() - 1) * 100.0); if (id == 2) { scale.rootCents = 6200; rootBox.setSelectedId (3, dontSendNotification); } storeScale(); repaint(); }
    }

    // ---- edits: kept on the clip (project file); every change is one undo step of the project
    double edited (size_t f) const
    {
        if (f < curve.cents.size() && curve.cents[f] != 0.0) return curve.cents[f];
        return job->track.frames[f].cents;
    }
    void recomputeCurve()
    {
        joins.clear();
        if (job == nullptr || ! job->done) { curve = {}; return; }
        curve = edits.apply (job->track, job->notes, scale);
        for (size_t i = 0; i + 1 < job->notes.size(); ++i) joins.push_back (edits.transitionAt (job->track, job->notes, i, scale));
    }
    // ---- transitions between touching notes: a handle on the curve at the boundary (F2: drag = length)
    std::vector<mspitch::Transition> joins;
    int hoverJoin = -1;
    Point<float> joinPoint (int i, Rectangle<int> plot) const
    {
        const auto& j = joins[(size_t) i];
        return { (float) timeToX (job->track.frames[(size_t) j.boundary].time, plot), (float) centsToY (edited ((size_t) j.boundary), plot) };
    }
    int joinAt (Point<float> p) const
    {
        if (job == nullptr || ! job->done || tool != pitchTool) return -1;
        auto plot = plotArea();
        for (int i = 0; i < (int) joins.size(); ++i)
            if (joins[(size_t) i].legato && joinPoint (i, plot).getDistanceFrom (p) < 9.0f) return i;
        return -1;
    }
    String joinLabel (int i) const
    {
        const auto& j = joins[(size_t) i];
        return String (CharPointer_UTF8 ("O\xe2\x80\x99tish ")) + String (roundToInt (j.factor * 100)) + "%  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (roundToInt (j.seconds * 1000)) + " ms";
    }
    void drawJoins (Graphics& g, Rectangle<int> plot)
    {
        using namespace PitchLook;
        if (tool != pitchTool) return;
        for (int i = 0; i < (int) joins.size(); ++i)
        {
            const auto& j = joins[(size_t) i];
            if (! j.legato) continue;
            const auto pt = joinPoint (i, plot);
            if (! plot.toFloat().contains (pt)) continue;
            const bool hot = i == hoverJoin || (drag == Drag::transition && dragNote == i + 1);
            if (hot)
            {
                // the span the transition covers, under the curve
                const float x0 = (float) timeToX (job->track.frames[(size_t) jmax (0, j.first)].time, plot);
                const float x1 = (float) timeToX (job->track.frames[(size_t) jmin ((int) job->track.frames.size() - 1, j.last)].time, plot);
                g.setColour (violet().withAlpha (0.16f)); g.fillRoundedRectangle (x0, (float) plot.getY(), jmax (2.0f, x1 - x0), (float) plot.getHeight(), 3.0f);
                g.setColour (violet().withAlpha (0.55f));
                g.fillRect (x0, (float) plot.getY(), 1.0f, (float) plot.getHeight()); g.fillRect (x1, (float) plot.getY(), 1.0f, (float) plot.getHeight());
            }
            const float r = hot ? 5.5f : 3.6f;
            g.setColour (bg()); g.fillEllipse (pt.x - r - 1.5f, pt.y - r - 1.5f, (r + 1.5f) * 2, (r + 1.5f) * 2);
            g.setColour (std::abs (j.factor - 1.0) > 1e-6 ? violet() : Colours::white); g.fillEllipse (pt.x - r, pt.y - r, r * 2, r * 2);
            if (hot) { g.setColour (Colours::white); g.drawEllipse (pt.x - r, pt.y - r, r * 2, r * 2, 1.2f); }
        }
    }
    void loadEdits()
    {
        edits.clear();
        if (clip != nullptr)
            if (auto j = clip->state.getProperty ("mspitchEdits").toString(); j.isNotEmpty())
                if (auto e = mspitch::NoteEdits::fromJson (j.toStdString())) edits = *e;
        recomputeCurve();
    }
    void beginEdit (const String& what)
    {
        if (clip != nullptr) project.getEdit().getUndoManager().beginNewTransaction (what);
    }
    void commitEdits()
    {
        if (clip == nullptr) return;
        recomputeCurve();
        const String j = edits.empty() ? String() : String (edits.toJson());
        if (j != clip->state.getProperty ("mspitchEdits").toString())
        {
            ignoreTreeChange = true;
            if (j.isEmpty()) clip->state.removeProperty ("mspitchEdits", &project.getEdit().getUndoManager());
            else clip->state.setProperty ("mspitchEdits", j, &project.getEdit().getUndoManager());
            ignoreTreeChange = false;
        }
        repaint();
    }
    bool ignoreTreeChange = false;
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override
    {
        if (clip == nullptr || v != clip->state || ignoreTreeChange) return;
        if (id == Identifier ("mspitchEdits")) { loadEdits(); repaint(); }     // undo / redo
    }
    void resetSelected()
    {
        if (job == nullptr || ! job->done) return;
        beginEdit ("Pitch: reset notes");
        for (int i : selection) { auto ne = edits.get (job->notes[(size_t) i]); mspitch::NoteEdit id; id.firstFrame = ne.firstFrame; edits.set (id); }
        commitEdits();
    }
    void correctPitch (double cc, double drift)
    {
        if (job == nullptr || ! job->done) return;
        beginEdit ("Pitch: correct pitch");
        std::vector<int> only (selection.begin(), selection.end());
        edits.correctPitch (job->notes, cc, drift, only);
        commitEdits();
    }

    // ---- the tools bar: F1 - F12, Correct Pitch, the original curve
    struct Chip { Rectangle<int> r; int id; };
    std::vector<Chip> toolChips() const
    {
        std::vector<Chip> out;
        auto r = layout().tools.reduced (8, 4);
        static const char* names[] = { "Select", "Pitch", "Vibrato", "Drift", "Formant", "Gain", "Fade", "Sibilant", "Timing", "Attack", "Split", "AI" };
        for (int i = 0; i < 12; ++i)
        {
            const int w = 36 + GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), names[i]);
            if (r.getWidth() < w + 260) break;
            out.push_back ({ r.removeFromLeft (w), i });
            r.removeFromLeft (2);
        }
        r.removeFromLeft (8);
        out.push_back ({ r.removeFromLeft (118), 100 });                 // Correct Pitch...
        out.push_back ({ r.removeFromRight (104), 101 });                // the original curve on / off
        return out;
    }
    void drawTools (Graphics& g, Rectangle<int> area)
    {
        using namespace PitchLook;
        g.setColour (band()); g.fillRect (area);
        g.setColour (line()); g.fillRect (area.getX(), area.getBottom() - 1, area.getWidth(), 1);
        static const char* names[] = { "Select", "Pitch", "Vibrato", "Drift", "Formant", "Gain", "Fade", "Sibilant", "Timing", "Attack", "Split", "AI" };
        for (auto& c : toolChips())
        {
            auto r = c.r.toFloat();
            if (c.id < 12)
            {
                const bool on = c.id == tool, ready = c.id <= driftTool;
                if (on) { g.setColour (accent()); g.fillRoundedRectangle (r, 7.0f); }
                auto k = r.reduced (5.0f, 7.0f).removeFromLeft (24.0f);
                g.setColour (on ? Colour (0xff5443c9) : P().bg3); g.fillRoundedRectangle (k, 4.0f);
                g.setColour (on ? Colour (0xffdbe0ff) : dim()); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
                g.drawText ("F" + String (c.id + 1), k, Justification::centred, false);
                g.setColour (on ? Colours::white : (ready ? text() : dim().withAlpha (0.55f)));
                g.setFont (FontOptions (UI::fs (11.5f)));
                g.drawText (names[c.id], r.withTrimmedLeft (32.0f), Justification::centredLeft, false);
            }
            else if (c.id == 100)
            {
                g.setColour (accent().withAlpha (0.25f)); g.fillRoundedRectangle (r, 7.0f);
                g.setColour (lavender()); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (String (CharPointer_UTF8 ("Correct Pitch\xe2\x80\xa6")), r, Justification::centred, false);
            }
            else
            {
                g.setColour (line()); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
                g.setColour (showOriginal ? Colour (0xffffb877) : dim()); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (String (showOriginal ? CharPointer_UTF8 ("Asl egri \xe2\x98\x91") : CharPointer_UTF8 ("Asl egri \xe2\x98\x90")), r, Justification::centred, false);
            }
        }
    }
    void toolsClick (Point<int> p, Rectangle<int>)
    {
        for (auto& c : toolChips())
        {
            if (! c.r.contains (p)) continue;
            if (c.id < 12)
            {
                if (c.id <= driftTool) setTool (c.id);
                else showToolNote (c.id);
            }
            else if (c.id == 100) showCorrectMenu (c.r);
            else { showOriginal = ! showOriginal; repaint(); }
            return;
        }
    }
    void showToolNote (int id)
    {
        PopupMenu m;
        m.addItem (String (id == aiTool ? "AI: stage 2c" : "Comes with the audio engine (stage 2b)"), false, false, [] {});
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void showCorrectMenu (Rectangle<int> r)
    {
        PopupMenu m;
        m.addSectionHeader (selection.empty() ? String ("All notes (uncertain ones stay as they are)") : String ((int) selection.size()) + " selected notes");
        m.addItem ("Centre 100%, keep the drift", [this] { correctPitch (1.0, 1.0); });
        m.addItem ("Centre 75%, keep the drift", [this] { correctPitch (0.75, 1.0); });
        m.addItem ("Centre 50%, keep the drift", [this] { correctPitch (0.5, 1.0); });
        m.addItem ("Centre 100%, drift 50%", [this] { correctPitch (1.0, 0.5); });
        m.addItem ("Centre 100%, flat (no drift)", [this] { correctPitch (1.0, 0.0); });
        m.addSeparator();
        m.addItem ("Back to the original", [this]
        {
            beginEdit ("Pitch: back to the original");
            if (selection.empty()) edits.clear(); else for (int i : selection) { mspitch::NoteEdit id; id.firstFrame = job->notes[(size_t) i].firstFrame; edits.set (id); }
            commitEdits();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (r)));
    }

    // ---- the inspector (right): the selected note, its three layers, formant and gain
    struct Row { const char* label; int field; double lo, hi; };
    static const std::vector<Row>& rows()
    {
        static std::vector<Row> r { { "Center Correction", 0, 0.0, 1.0 }, { "Trajectory Preserve", 1, 0.0, 1.0 }, { "Ornament Preserve", 2, 0.0, 2.0 },
                                    { "Transition in", 5, 0.25, 4.0 }, { "Formant", 3, -1200.0, 1200.0 }, { "Gain", 4, -24.0, 24.0 } };
        return r;
    }
    static double fieldOf (const mspitch::NoteEdit& e, int f) { return f == 0 ? e.centerCorrection : f == 1 ? e.driftPreserve : f == 2 ? e.ornamentPreserve : f == 3 ? e.formantCents : f == 5 ? e.transition : e.gainDb; }
    static void setField (mspitch::NoteEdit& e, int f, double v)
    { if (f == 0) e.centerCorrection = v; else if (f == 1) e.driftPreserve = v; else if (f == 2) e.ornamentPreserve = v; else if (f == 3) e.formantCents = v; else if (f == 5) e.transition = v; else e.gainDb = v; }
    // the sliders sit under the note's facts; their spacing shrinks on a low panel so the reset button stays visible
    static int rowsTop() { return 262; }
    static int rowStep (Rectangle<int> insp) { return jlimit (32, 44, (insp.getHeight() - rowsTop() - 52) / (int) rows().size()); }
    // slider position 0..1 <-> value (the transition is on a log scale, "as sung" in the middle)
    static double toPos (const Row& rw, double v) { return rw.field == 5 ? std::log2 (v / rw.lo) / std::log2 (rw.hi / rw.lo) : (v - rw.lo) / (rw.hi - rw.lo); }
    static double fromPos (const Row& rw, double x) { return rw.field == 5 ? rw.lo * std::pow (rw.hi / rw.lo, x) : rw.lo + x * (rw.hi - rw.lo); }
    Rectangle<int> rowBar (Rectangle<int> insp, int i) const { return Rectangle<int> (insp.getX() + 22, insp.getY() + rowsTop() + i * rowStep (insp) + 22, insp.getWidth() - 44, 8); }
    Rectangle<int> resetButton (Rectangle<int> insp) const { return Rectangle<int> (insp.getX() + 22, insp.getY() + rowsTop() + (int) rows().size() * rowStep (insp) + 10, insp.getWidth() - 44, 26); }

    void drawInspector (Graphics& g, Rectangle<int> insp)
    {
        using namespace PitchLook;
        g.setColour (panel()); g.fillRect (insp);
        g.setColour (line()); g.fillRect (insp.getX(), insp.getY(), 1, insp.getHeight());
        auto r = insp.reduced (12, 10);
        auto card = [&] (Rectangle<int> c, Colour edge)
        { g.setColour (PitchLook::card()); g.fillRoundedRectangle (c.toFloat(), 10.0f); g.setColour (edge); g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 10.0f, 1.0f); };
        // the tool's hint
        {
            auto c = r.removeFromTop (92); r.removeFromTop (10);
            card (c, accent());
            static const char* hints[] = {
                "Click a note to select it, Shift / Cmd-click for more, drag on the empty canvas to select a range.",
                "Drag a note up / down: it lands on the scale's centres (Option = 1 cent, Shift = free; double-click = onto the centre). The dot between two notes: drag up = a longer glide, down = shorter.",
                "Drag up or down: the vibrato and fast ornaments get deeper or flatter (0 - 200%).",
                "Drag up or down: the slow drift inside the note is kept or flattened (0 - 100%)." };
            g.setColour (Colour (0xff9db8ff)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            static const char* titles[] = { "F1 \xc2\xb7 SELECT", "F2 \xc2\xb7 PITCH", "F3 \xc2\xb7 VIBRATO", "F4 \xc2\xb7 DRIFT" };
            g.drawText (String (CharPointer_UTF8 (titles[jlimit (0, 3, tool)])), c.reduced (12, 8).removeFromTop (14), Justification::centredLeft, false);
            g.setColour (text().withAlpha (0.8f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText (hints[jlimit (0, 3, tool)], c.reduced (12, 8).withTrimmedTop (18), Justification::topLeft, 4);
        }
        // the selected note
        auto c = Rectangle<int> (r.getX(), r.getY(), r.getWidth(), jmin (r.getHeight(), resetButton (insp).getBottom() + 12 - r.getY()));
        card (c, lineC());
        auto t = c.reduced (12, 10);
        g.setColour (dim()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        const int n = job != nullptr && job->done && ! selection.empty() ? *selection.begin() : -1;
        g.drawText (n < 0 ? String ("NOTA TANLANMAGAN") : selection.size() > 1 ? String ((int) selection.size()) + " NOTA TANLANGAN" : String ("TANLANGAN NOTA"),
                    t.removeFromTop (16), Justification::centredLeft, false);
        if (n < 0)
        {
            g.setColour (text().withAlpha (0.6f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText ("Notani bosing (F1 / F2), yoki bo'sh joyda sudrab bir nechtasini tanlang. Cmd+A = hammasi.", t.removeFromTop (60), Justification::topLeft, 3);
            return;
        }
        const auto& note = job->notes[(size_t) n];
        const auto ne = edits.get (note);
        const double now = edits.editedCentre (note, scale);
        const auto m = scale.nearest (now);
        auto kv = [&] (const String& k, const String& v, Colour vc)
        {
            auto row = t.removeFromTop (19);
            g.setColour (text().withAlpha (0.65f)); g.setFont (FontOptions (UI::fs (11.0f))); g.drawText (k, row, Justification::centredLeft, false);
            g.setColour (vc); g.setFont (FontOptions (UI::fs (11.0f), Font::bold)); g.drawText (v, row, Justification::centredRight, false);
        };
        kv ("Asl markaz", String (mspitch::centsToName (note.centreCents)) + " c", text());
        kv ("Endi", String (mspitch::centsToName (now)) + " c", Colours::white);
        if (m.degree >= 0) kv ("Maqsad", String (mspitch::centsToName (m.targetCents)) + (scale.system == "12tet" ? String() : " (" + String (scale.degrees[(size_t) m.degree].name) + ")"), text());
        kv ("Farq", (m.deviation >= 0 ? "+" : "") + String (roundToInt (m.deviation)) + " c", std::abs (m.deviation) <= 8 ? Colour (0xffa99bf3) : std::abs (m.deviation) <= 25 ? Colour (0xfff2b33d) : Colour (0xffff7a6e));
        kv ("Boshlanish / davom.", String (note.start, 2) + " s  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (note.end - note.start, 2) + " s", text());
        kv ("Ishonch", String (note.confidence, 2) + (note.confidence < 0.35 ? "  (noaniq)" : ""), note.confidence < 0.35 ? Colour (0xfff2b33d) : text());
        // the sliders
        for (int i = 0; i < (int) rows().size(); ++i)
        {
            const auto& rw = rows()[(size_t) i];
            auto bar = rowBar (insp, i);
            const double v = fieldOf (ne, rw.field);
            String vt = rw.field <= 2 || rw.field == 5 ? String (roundToInt (v * 100)) + "%" : rw.field == 3 ? String (roundToInt (v)) + " c" : String (v, 1) + " dB";
            g.setColour (text().withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (rw.label + String (rw.field == 3 || rw.field == 4 ? "  (2b)" : ""), bar.withY (bar.getY() - 18).withHeight (16), Justification::centredLeft, false);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (vt, bar.withY (bar.getY() - 18).withHeight (16), Justification::centredRight, false);
            g.setColour (P().bg3); g.fillRoundedRectangle (bar.toFloat(), 4.0f);
            const float x = (float) jlimit (0.0, 1.0, toPos (rw, v));
            auto fill = bar.toFloat();
            if (rw.field >= 3) { const float mid = fill.getX() + fill.getWidth() * 0.5f, xx = fill.getX() + fill.getWidth() * x; fill = Rectangle<float>::leftTopRightBottom (jmin (mid, xx), fill.getY(), jmax (mid, xx), fill.getBottom()); }
            else fill = fill.withWidth (fill.getWidth() * x);
            g.setGradientFill (ColourGradient (Colour (0xff00c2ff), (float) bar.getX(), 0, Colour (0xff7c5cff), (float) bar.getRight(), 0, false));
            g.fillRoundedRectangle (fill, 4.0f);
        }
        auto rb = resetButton (insp).toFloat();
        g.setColour (P().bg3); g.fillRoundedRectangle (rb, 6.0f);
        g.setColour (text()); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText ("Asliga qaytarish", rb, Justification::centred, false);
    }
    void inspectorDown (Point<int> p, Rectangle<int> insp)
    {
        if (job == nullptr || ! job->done || selection.empty()) return;
        if (resetButton (insp).contains (p)) { resetSelected(); return; }
        for (int i = 0; i < (int) rows().size(); ++i)
            if (rowBar (insp, i).expanded (0, 8).contains (p))
            {
                drag = Drag::inspector; dragSlider = i; dragFrom = edits;
                beginEdit ("Pitch: " + String (rows()[(size_t) i].label));
                inspectorDrag (p, insp);
                return;
            }
    }
    void inspectorDrag (Point<int> p, Rectangle<int> insp)
    {
        if (dragSlider < 0) return;
        const auto& rw = rows()[(size_t) dragSlider];
        auto bar = rowBar (insp, dragSlider);
        double v = fromPos (rw, (double) jlimit (0, bar.getWidth(), p.x - bar.getX()) / jmax (1, bar.getWidth()));
        if (rw.field == 5 && std::abs (v - 1.0) < 0.04) v = 1.0;
        edits = dragFrom;
        for (int i : selection) { auto ne = edits.get (job->notes[(size_t) i]); setField (ne, rw.field, rw.field == 3 ? std::round (v) : v); edits.set (ne); }
        recomputeCurve();
        repaint();
    }
};
