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
#include "mspitch/analysis/Sibilants.h"
#include "mspitch/analysis/Breaths.h"
#include "mspitch/dsp/PitchShifter.h"
#include "mspitch/ml/HarmonicNet.h"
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
        scaleBox.addItem (String ("Example: quarter tones (placeholder)"), 2);
        scaleBox.addSeparator();
        scaleBox.addItem (String (CharPointer_UTF8 ("Load scale (JSON)\xe2\x80\xa6")), 10);
        scaleBox.setTooltip ("Scale / maqom: the note centres drawn as violet lines (any cents). Placeholder profiles are only examples");
        scaleBox.onChange = [this] { scaleChosen(); };
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        for (int i = 0; i < 12; ++i) rootBox.addItem (names[i], i + 1);
        rootBox.setTooltip ("Tonic (root) of the scale");
        rootBox.onChange = [this] { scale.rootCents = 6000.0 + (rootBox.getSelectedId() - 1) * 100.0; storeScale(); repaint(); };
        chanBox.addItem ("Mix", 1); chanBox.addItem ("L", 2); chanBox.addItem ("R", 3);
        chanBox.setTooltip ("Which channel of a stereo file is analysed");
        chanBox.onChange = [this]
        {   // the analysed channel belongs to the clip (its edits are tied to that analysis)
            if (clip != nullptr) clip->state.setProperty ("mspitchChannel", chanBox.getSelectedId() <= 1 ? -1 : chanBox.getSelectedId() - 2, nullptr);
            startAnalysis(); loadEdits(); scheduleRender (0);
        };
        addAndMakeVisible (fitB); fitB.setTooltip ("Show the whole clip (double-click the canvas does the same)");
        fitB.onClick = [this] { fitToClip(); };
        setWantsKeyboardFocus (true);
        startTimerHz (30);
    }
    ~PitchCanvas() override
    {
        if (job != nullptr && ! job->done) cancelJob (job);
        for (auto& r : renders) r->cancel = true;
        watched.removeListener (this);
    }

    void setClip (te::WaveAudioClip* c)
    {
        if (c == clip.get()) return;
        watchEdit();
        clip = c;
        renderStatus = {};
        if (clip != nullptr)
        {
            const int ch = (int) clip->state.getProperty ("mspitchChannel", -1);
            chanBox.setSelectedId (ch < 0 ? 1 : ch + 2, dontSendNotification);
        }
        restoreScale();
        startAnalysis();
        loadEdits();                            // after the job is chosen, so the curve is never built on another clip's analysis
        fitToClip();
    }

    // ---- tools (F1 - F12; stage 2a: Select, Pitch, Vibrato, Drift)
    enum Tool { selectTool = 0, pitchTool, vibratoTool, driftTool, formantTool, gainTool, breathTool, sibilantTool, timingTool, attackTool, splitTool, aiTool };
    void setTool (int t) { if ((t >= 0 && t <= gainTool) || t == sibilantTool || t == breathTool) { tool = t; repaint(); } }
    int getTool() const { return tool; }

    // ---- analysis (a background thread; results are cached for the session per file + channel)
    struct Job
    {
        std::atomic<double> progress { 0.0 };
        std::atomic<bool> done { false }, cancel { false }, failed { false };
        mspitch::F0Track track;
        std::atomic<double> duration { 0.0 }, sampleRate { 44100.0 };       // (read while the thread runs)
        std::atomic<int> channels { 1 };
        std::vector<float> histogram;           // 10-cent bins of voiced frames (absolute cents 0 .. 12000)
        std::vector<mspitch::Note> notes;       // the rule-based note split (stage 1 preview)
        mspitch::SibilantTrack sibilants;       // "s", "sh" ...: never pitch-shifted, their own level (F8)
        std::vector<mspitch::Breath> breaths;   // breaths: their own level (F7), never removed
        bool maxf0 = false;                     // the pitch chosen by MaxF0 (our model) on top of pYIN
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
        if ((drag == Drag::note || drag == Drag::transition || drag == Drag::sibilant || hoverJoin >= 0 || hoverSib >= 0) && dragLabel.isNotEmpty())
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
        hoverSib = inPlot ? sibilantAt (e.position) : -1;
        hoverJoin = inPlot && hoverSib < 0 ? joinAt (e.position) : -1;
        const int h = inPlot && hoverJoin < 0 ? noteAt (e.position) : -1;
        if (h != hoverNote) hoverNote = h;
        dragLabel = hoverJoin >= 0 ? joinLabel (hoverJoin) : hoverSib >= 0 ? sibilantLabel (hoverSib) : String();
        setMouseCursor ((hoverNote >= 0 && tool != selectTool) || hoverJoin >= 0 || hoverSib >= 0 ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
        repaint();
    }
    void mouseExit (const MouseEvent&) override  { hover = false; hoverNote = -1; hoverJoin = -1; hoverSib = -1; dragLabel = {}; repaint(); }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        const auto L = layout();
        if (! L.plot.contains (e.getPosition())) return;
        if (const int sb = sibilantAt (e.position); sb >= 0)
        {
            beginEdit (tool == breathTool ? "Pitch: breath level back" : "Pitch: sibilant level back");
            setMarkGain (edits, sb, 0.0);
            commitEdits(); dragLabel = sibilantLabel (sb); return;
        }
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
        if (L.bar.contains (pos)) { if (! abRect().contains (pos) && pos.x > abRect().getX() - 420) showTrackerMenu(); else listenClick (pos); return; }
        if (! L.insp.isEmpty() && L.insp.contains (pos)) { inspectorDown (pos, L.insp); return; }
        if (! L.plot.contains (pos) || job == nullptr || ! job->done) return;
        if (e.mods.isMiddleButtonDown() || (e.mods.isAltDown() && noteAt (e.position) < 0))
        {   // middle button, or Option on the empty canvas: move the view
            drag = Drag::pan; panStart = pos; panView = { viewStart, viewEnd, centsLo, centsHi };
            setMouseCursor (MouseCursor::DraggingHandCursor); return;
        }
        if (const int sb = sibilantAt (e.position); sb >= 0)
        {
            auto& sel = marksSel();
            if (e.mods.isShiftDown() || e.mods.isCommandDown()) { if (sel.count (sb)) sel.erase (sb); else sel.insert (sb); }
            else if (! sel.count (sb)) sel = { sb };
            drag = Drag::sibilant; dragStart = pos; dragFrom = edits; dragNote = sb;
            beginEdit (tool == breathTool ? "Pitch: breath level" : "Pitch: sibilant level");
            repaint(); return;
        }
        if (tool == sibilantTool || tool == breathTool) { if (! e.mods.isShiftDown()) marksSel().clear(); repaint(); return; }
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
        beginEdit (tool == pitchTool ? "Pitch: move notes" : tool == vibratoTool ? "Pitch: vibrato" : tool == driftTool ? "Pitch: drift" : tool == formantTool ? "Pitch: formant" : "Pitch: gain");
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
        if (drag == Drag::sibilant && dragNote >= 0)
        {   // up = louder, down = quieter (0.1 dB per pixel, Option = 0.02), -60 .. +24 dB
            const double dy = (double) (dragStart.y - e.getPosition().y);
            edits = dragFrom;
            const auto& sel = marksSel();
            for (int i : sel)
            {
                const double g0 = markGain (dragFrom, i);
                setMarkGain (edits, i, std::round ((g0 + dy * (e.mods.isAltDown() ? 0.02 : 0.1)) * 10.0) / 10.0);
            }
            const double gv = markGain (edits, dragNote);
            dragLabel = String (tool == breathTool ? "Breath " : "Sibilant ") + String (gv >= 0 ? "+" : "") + String (gv, 1) + " dB"
                      + (tool == breathTool && gv <= mspitch::NoteEdits::breathFloorDb + 0.05 ? "  (floor)" : "")
                      + (sel.size() > 1 ? "  (" + String ((int) sel.size()) + ")" : String());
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
                if (tool == vibratoTool)      ne.ornamentPreserve = jlimit (0.0, 2.0, ne.ornamentPreserve + v);
                else if (tool == driftTool)   ne.driftPreserve = jlimit (0.0, 1.0, ne.driftPreserve + v);
                else if (tool == formantTool) ne.formantCents = jlimit (-1200.0, 1200.0, std::round (ne.formantCents + dy * (e.mods.isAltDown() ? 0.5 : 4.0)));
                else                          ne.gainDb = jlimit (-24.0, 24.0, std::round ((ne.gainDb + dy * (e.mods.isAltDown() ? 0.01 : 0.1)) * 10.0) / 10.0);
                edits.set (ne);
            }
            const auto ne = edits.get (job->notes[(size_t) dragNote]);
            if (tool == formantTool)   dragLabel = "Formant " + String ((ne.formantCents >= 0 ? "+" : "")) + String (roundToInt (ne.formantCents)) + " c";
            else if (tool == gainTool) dragLabel = "Gain " + String ((ne.gainDb >= 0 ? "+" : "")) + String (ne.gainDb, 1) + " dB";
            else dragLabel = (tool == vibratoTool ? "Vibrato " : "Drift ") + String (roundToInt ((tool == vibratoTool ? ne.ornamentPreserve : ne.driftPreserve) * 100)) + "%";
        }
        recomputeCurve();
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (drag == Drag::note || drag == Drag::inspector || drag == Drag::transition || drag == Drag::sibilant) commitEdits();
        if (drag == Drag::pan) setMouseCursor (MouseCursor::NormalCursor);
        drag = Drag::none; dragNote = -1; dragSlider = -1; marquee = {}; dragLabel = {};
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        const int kc = k.getKeyCode();
        for (int i = 0; i < 12; ++i)
            if (kc == KeyPress::F1Key + i) { setTool (i); return true; }
        if (k == KeyPress ('a', ModifierKeys::commandModifier, 0) && job != nullptr && job->done && (tool == sibilantTool || tool == breathTool))
        { auto& sel = marksSel(); sel.clear(); for (int i = 0; i < markCount (tool == breathTool); ++i) sel.insert (i); repaint(); return true; }
        // F7 / F8: the selected marks up / down 1 dB (Shift: 3 dB) - quick, without the mouse
        if ((k.getKeyCode() == KeyPress::upKey || k.getKeyCode() == KeyPress::downKey) && job != nullptr && job->done
             && (tool == sibilantTool || tool == breathTool) && ! marksSel().empty())
        {
            const double step = (k.getKeyCode() == KeyPress::upKey ? 1.0 : -1.0) * (k.getModifiers().isShiftDown() ? 3.0 : 1.0);
            beginEdit (tool == breathTool ? "Pitch: breath level" : "Pitch: sibilant level");
            for (int i : marksSel()) if (i < markCount (tool == breathTool)) setMarkGain (edits, i, markGain (edits, i) + step);
            commitEdits();
            return true;
        }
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
    int sibilantCount() const { return job != nullptr && job->done ? (int) job->sibilants.segments.size() : 0; }
    void sibilantsForTest (double gainDb)
    {
        if (sibilantCount() == 0) return;
        beginEdit ("Pitch: test sibilants");
        for (auto& sb : job->sibilants.segments) edits.setSibilantGain (sb, gainDb);
        commitEdits(); tool = sibilantTool; hoverSib = 0; selSib = { 0 }; repaint();
    }
    int breathCount() const { return markCount (true); }
    void breathsForTest (double gainDb)
    {
        if (breathCount() == 0) return;
        beginEdit ("Pitch: test breaths");
        for (auto& b : job->breaths) edits.setBreathGain (b, gainDb);
        commitEdits(); tool = breathTool; hoverSib = 0; selBr = { 0 }; repaint();
    }
    te::WaveAudioClip* clipForTest() const { return clip.get(); }
    bool renderIdle() const { return renders.empty() && pending.empty(); }
    String renderState() const { return renderStatus; }
    void listenForTest (bool original) { setListenOriginal (original); }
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
    enum class Drag { none, marquee, note, inspector, mini, pan, transition, sibilant } drag = Drag::none;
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

    double duration() const { return job != nullptr && job->duration.load() > 0 ? job->duration.load() : (clip != nullptr ? clip->getSourceLength().inSeconds() : 5.0); }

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
        // the analysis changes: nothing may point into the old one's notes / sibilants / joins any more
        selection.clear(); selSib.clear(); selBr.clear(); hoverNote = hoverSib = hoverJoin = -1; joins.clear(); curve = {};
        drag = Drag::none; dragNote = -1;
        if (job != nullptr && ! job->done && job.use_count() <= 2) cancelJob (job);   // (nobody else waits for it)
        job = nullptr;
        fittedOnce = false;
        if (clip == nullptr) { repaint(); return; }
        const int channel = chanBox.getSelectedId() <= 1 ? -1 : chanBox.getSelectedId() - 2;
        job = analysisFor (originalFile(), channel, &jobKey);
        resized();
        repaint();
    }

    // a cancelled analysis leaves the cache, so the next request starts a fresh one
    static void cancelJob (const std::shared_ptr<Job>& j)
    {
        j->cancel = true;
        for (auto it = cache().begin(); it != cache().end(); ++it) if (it->second == j) { cache().erase (it); break; }
    }

    // the analysis of a file (one channel or the mix): from this session's cache, or started in the background
    static std::shared_ptr<Job> analysisFor (const File& file, int channel, String* keyOut)
    {
        const bool useModel = useMaxF0();
        const String key = file.getFullPathName() + "|" + String (file.getLastModificationTime().toMilliseconds()) + "|" + String (file.getSize()) + "|" + String (channel)
                         + (useModel ? "|maxf0" : "");
        if (keyOut != nullptr) *keyOut = key;
        if (auto it = cache().find (key); it != cache().end() && ! it->second->failed && ! it->second->cancel) return it->second;
        auto j = std::make_shared<Job>();
        cache()[key] = j;
        j->maxf0 = useModel;
        std::thread ([j, file, channel, useModel]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (file));
            if (reader == nullptr || reader->lengthInSamples <= 0) { j->failed = true; j->done = true; return; }
            auto stop = [&j] { j->failed = true; j->done = true; };          // cancelled: finished, not usable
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
            if (j->cancel) { stop(); return; }
            j->duration = sig.durationSeconds();
            const auto t0 = Time::getMillisecondCounterHiRes();
            const double pyShare = useModel ? 0.5 : 0.9;
            auto track = mspitch::PYin().analyse (sig, [j, pyShare] (double p) { j->progress = 0.1 + pyShare * p; return ! j->cancel.load(); });
            if (j->cancel) { stop(); return; }
            if (useModel)
                track = mspitch::neuralTrack (sig, track, maxf0Net(), mspitch::NeuralMode::model, maxf0Net().voicingAssist,
                                              [j] (double p) { j->progress = 0.6 + 0.4 * p; return ! j->cancel.load(); });
            if (j->cancel) { stop(); return; }
            j->analyseSeconds = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            j->histogram.assign (1200, 0.0f);
            for (auto& f : track.frames)
                if (f.voiced && f.confidence > 0.3)
                {
                    const int b = (int) std::floor (f.cents / 10.0);
                    if (b >= 0 && b < 1200) j->histogram[(size_t) b] += 1.0f;
                }
            j->notes = mspitch::splitNotes (track);
            j->sibilants = mspitch::detectSibilants (sig, track);
            j->breaths = mspitch::detectBreaths (sig, track, j->sibilants, {}, breathModel());
            j->track = std::move (track);
            j->done = true;
        }).detach();
        return j;
    }

    void timerCallback() override
    {
        watchEdit();
        renderTick();
        if (! breathBatch.empty()) breathBatchTick();
        if (job != nullptr && ! job->done) { repaint(); return; }
        if (job != nullptr && job->done && ! fittedOnce) { fittedOnce = true; recomputeCurve(); resized(); fitToClip(); scheduleRender (0); }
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
                g.setColour (std::abs (m.deviation) > 25.0 ? Colour (0xffff7a6e) : Colour (0xffff7a2e));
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
        drawSibilants (g, plot);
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
        bar.removeFromRight (64 + abWidth + 8 + 130);
        drawListen (g);
        g.setFont (FontOptions (UI::fs (11.0f)));
        String s;
        if (scale.placeholder) { g.setColour (Colour (0xffff7a2e)); g.drawText (String (CharPointer_UTF8 ("example \xe2\x80\x94 unconfirmed values")), bar.removeFromLeft (220), Justification::centredLeft, false); }
        if (job != nullptr && job->done && ! job->failed)
            s << (job->maxf0 ? "F0: pYIN + MaxF0  " : "F0: pYIN  ") << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String (job->track.hopSeconds * 1000.0, 0) << " ms  "
              << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String ((int) job->track.frames.size()) << " frames  "
              << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String (roundToInt (job->duration.load() / jmax (1e-3, job->analyseSeconds))) << String (CharPointer_UTF8 ("\xc3\x97")) << " real time";
        else if (job != nullptr && ! job->failed) s << "Analysing  " << roundToInt (job->progress.load() * 100) << "%";
        g.setColour (dim()); g.drawText (s, bar, Justification::centredRight, true);
    }

    // ---- the scale is kept with the clip (project file)
    void storeScale()
    {
        recomputeCurve();                       // centre correction aims at the new scale's centres
        scheduleRender();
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
        return String ("Transition ") + String (roundToInt (j.factor * 100)) + "%  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (roundToInt (j.seconds * 1000)) + " ms";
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
        scheduleRender();
        repaint();
    }
    bool ignoreTreeChange = false;
    // every clip's edits (undo / redo reaches clips that are not shown too): the sound follows the edits
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override
    {
        if (ignoreTreeChange || id != Identifier ("mspitchEdits")) return;
        if (clip != nullptr && v == clip->state) { loadEdits(); scheduleRender(); repaint(); return; }
        for (auto* t : te::getAudioTracks (project.getEdit()))
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && w->state == v) { requestRender (w, 50); return; }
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
        static const char* names[] = { "Select", "Pitch", "Vibrato", "Drift", "Formant", "Gain", "Breath", "Sibilant", "Timing", "Attack", "Split", "AI" };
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
        static const char* names[] = { "Select", "Pitch", "Vibrato", "Drift", "Formant", "Gain", "Breath", "Sibilant", "Timing", "Attack", "Split", "AI" };
        for (auto& c : toolChips())
        {
            auto r = c.r.toFloat();
            if (c.id < 12)
            {
                const bool on = c.id == tool, ready = c.id <= gainTool || c.id == sibilantTool || c.id == breathTool;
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
                g.setColour (showOriginal ? Colour (0xffb48cff) : dim()); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (String (showOriginal ? CharPointer_UTF8 ("Original curve \xe2\x98\x91") : CharPointer_UTF8 ("Original curve \xe2\x98\x90")), r, Justification::centred, false);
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
                if ((c.id == sibilantTool || c.id == breathTool) && tool == c.id) showMarksMenu (c.r);
                else if (c.id <= gainTool || c.id == sibilantTool || c.id == breathTool) setTool (c.id);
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
        m.addItem (String (id == aiTool ? "AI: stage 2c" : "Comes in a later stage"), false, false, [] {});
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition().withDeletionCheck (*this));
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
            if (job == nullptr || ! job->done) return;
            beginEdit ("Pitch: back to the original");
            if (selection.empty()) edits.clear(); else for (int i : selection) { mspitch::NoteEdit id; id.firstFrame = job->notes[(size_t) i].firstFrame; edits.set (id); }
            commitEdits();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (r)).withDeletionCheck (*this));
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
                "Drag up or down: the slow drift inside the note is kept or flattened (0 - 100%).",
                "Drag up or down: the voice's formants (its colour) move up or down, the pitch stays (Option = fine).",
                "Drag up or down: the note gets louder or quieter (Option = fine).",
                "The breath marks at the bottom: drag up / down = that breath's level (never removed: -24 dB at most), Shift = several, double-click = back. Click F7 again: all at once.",
                "The \"s\" / \"sh\" marks at the bottom: drag up / down = that sibilant's level, Shift = several, double-click = back. Click F8 again: all at once. They are never pitch-shifted." };
            g.setColour (Colour (0xff9db8ff)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            static const char* titles[] = { "F1 \xc2\xb7 SELECT", "F2 \xc2\xb7 PITCH", "F3 \xc2\xb7 VIBRATO", "F4 \xc2\xb7 DRIFT", "F5 \xc2\xb7 FORMANT", "F6 \xc2\xb7 GAIN", "F7 \xc2\xb7 BREATH", "F8 \xc2\xb7 SIBILANT" };
            g.drawText (String (CharPointer_UTF8 (titles[jlimit (0, 7, tool)])), c.reduced (12, 8).removeFromTop (14), Justification::centredLeft, false);
            g.setColour (text().withAlpha (0.8f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText (hints[jlimit (0, 7, tool)], c.reduced (12, 8).withTrimmedTop (18), Justification::topLeft, 4);
        }
        // the selected note
        auto c = Rectangle<int> (r.getX(), r.getY(), r.getWidth(), jmin (r.getHeight(), resetButton (insp).getBottom() + 12 - r.getY()));
        card (c, lineC());
        auto t = c.reduced (12, 10);
        g.setColour (dim()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        const int n = job != nullptr && job->done && ! selection.empty() ? *selection.begin() : -1;
        g.drawText (n < 0 ? String ("NO NOTE SELECTED") : selection.size() > 1 ? String ((int) selection.size()) + " NOTES SELECTED" : String ("SELECTED NOTE"),
                    t.removeFromTop (16), Justification::centredLeft, false);
        if (n < 0)
        {
            g.setColour (text().withAlpha (0.6f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText ("Click a note (F1 / F2), or drag on an empty spot to select several. Cmd+A = all.", t.removeFromTop (60), Justification::topLeft, 3);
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
        kv ("Original centre", String (mspitch::centsToName (note.centreCents)) + " c", text());
        kv ("Now", String (mspitch::centsToName (now)) + " c", Colours::white);
        if (m.degree >= 0) kv ("Target", String (mspitch::centsToName (m.targetCents)) + (scale.system == "12tet" ? String() : " (" + String (scale.degrees[(size_t) m.degree].name) + ")"), text());
        kv ("Off by", (m.deviation >= 0 ? "+" : "") + String (roundToInt (m.deviation)) + " c", std::abs (m.deviation) <= 8 ? Colour (0xffa99bf3) : std::abs (m.deviation) <= 25 ? Colour (0xffff7a2e) : Colour (0xffff7a6e));
        kv ("Start / length", String (note.start, 2) + " s  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (note.end - note.start, 2) + " s", text());
        kv ("Confidence", String (note.confidence, 2) + (note.confidence < 0.35 ? "  (uncertain)" : ""), note.confidence < 0.35 ? Colour (0xffff7a2e) : text());
        // the sliders
        for (int i = 0; i < (int) rows().size(); ++i)
        {
            const auto& rw = rows()[(size_t) i];
            auto bar = rowBar (insp, i);
            const double v = fieldOf (ne, rw.field);
            String vt = rw.field <= 2 || rw.field == 5 ? String (roundToInt (v * 100)) + "%" : rw.field == 3 ? String (roundToInt (v)) + " c" : String (v, 1) + " dB";
            g.setColour (text().withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (String (rw.label), bar.withY (bar.getY() - 18).withHeight (16), Justification::centredLeft, false);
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
        g.drawText ("Back to original", rb, Justification::centred, false);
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

    // ---- the edited sound: rendered (path B, PSOLA) to a cached file per clip; the clip then plays that file.
    // The original file never changes; its path is kept in the clip ("mspitchOriginal"), so Original / Edited (A/B)
    // only switches which file the clip plays. The switch is not an undo step (the edits are; the sound follows them).
    struct RenderJob
    {
        std::atomic<bool> cancel { false }, done { false }, failed { false };
        std::atomic<float> progress { 0.0f };
        File out; String key; double seconds = 0;
        te::WaveAudioClip::Ptr target;
    };
    std::vector<std::shared_ptr<RenderJob>> renders;       // running (several clips can render at once)
    struct Pending { te::WaveAudioClip::Ptr clip; uint32 due = 0; };
    std::vector<Pending> pending;                          // clips waiting for a render (debounce / their analysis)
    std::map<String, String> wanted;                       // clip id -> the render key it should play now
    String renderStatus;
    static constexpr int abWidth = 150;

    // ---- per clip: the original file, the listening choice, the analysed channel (all kept on the clip)
    static File originalOf (const te::WaveAudioClip& c)
    {
        const auto p = c.state.getProperty ("mspitchOriginal").toString();
        return p.isNotEmpty() ? File (p) : c.getOriginalFile();
    }
    File originalFile() const { return clip != nullptr ? originalOf (*clip) : File(); }
    static bool listenOriginalOf (const te::WaveAudioClip& c) { return c.state.getProperty ("mspitchListen").toString() == "original"; }
    bool listenOriginal() const { return clip != nullptr && listenOriginalOf (*clip); }
    static int channelOf (const te::WaveAudioClip& c) { return (int) c.state.getProperty ("mspitchChannel", -1); }
    File renderDir() const
    {
        auto d = project.hasFile() ? project.getFile().getParentDirectory().getChildFile (File::createLegalFileName (project.getFile().getFileNameWithoutExtension()) + " Pitch Renders")
                                   : Settings::appDataDir().getChildFile ("Pitch Renders");
        d.createDirectory();
        return d;
    }
    static bool isRenderFile (const File& f) { return f.getFileName().contains (" pitch ") && f.getParentDirectory().getFileName().endsWith ("Pitch Renders"); }

    void requestRender (te::WaveAudioClip* c, int delayMs)
    {
        if (c == nullptr) return;
        const uint32 due = Time::getMillisecondCounter() + (uint32) jmax (1, delayMs);
        for (auto& p : pending) if (p.clip.get() == c) { p.due = due; return; }
        pending.push_back ({ c, due });
    }
    void scheduleRender (int delayMs = 150) { if (clip != nullptr) requestRender (clip.get(), delayMs); }

    // the clip plays `f` (no undo step: the sound follows the edits, which are the undo steps)
    void playFileFor (te::WaveAudioClip& c, const File& f)
    {
        if (f == File()) return;
        if (c.state.getProperty ("mspitchOriginal").toString().isEmpty())
        {
            if (f == c.getOriginalFile()) return;                  // still the original: nothing to remember yet
            c.state.setProperty ("mspitchOriginal", c.getOriginalFile().getFullPathName(), nullptr);
        }
        if (c.getOriginalFile() == f) return;
        c.state.setProperty (te::IDs::source, f.getFullPathName(), nullptr);
        c.sourceMediaChanged();
        project.getEdit().restartPlayback();
    }
    void playFile (const File& f) { if (clip != nullptr) playFileFor (*clip, f); }
    void playEditedFor (te::WaveAudioClip& c, const File& out)
    {
        c.state.setProperty ("mspitchRender", out.getFullPathName(), nullptr);      // this clip's latest render
        playFileFor (c, listenOriginalOf (c) ? originalOf (c) : out);
    }
    // another feature replaced the clip's audio (not with a render of ours): that file is the new original
    static void adoptReplacedSource (te::WaveAudioClip& c)
    {
        const auto cur = c.getOriginalFile();
        const auto orig = c.state.getProperty ("mspitchOriginal").toString();
        if (orig.isNotEmpty() && cur != File (orig) && ! isRenderFile (cur)) c.state.setProperty ("mspitchOriginal", cur.getFullPathName(), nullptr);
    }

    void setListenOriginal (bool original)
    {
        if (clip == nullptr) return;
        clip->state.setProperty ("mspitchListen", original ? "original" : "edited", nullptr);
        const File last (clip->state.getProperty ("mspitchRender").toString());
        if (original) playFile (originalFile());
        else if (! edits.empty() && last.existsAsFile()) playFile (last);        // this clip's own latest render
        else scheduleRender (0);
        repaint();
    }

    // ---- a session: renders never deleted while it runs (undo may want them back); when a saved project is
    // opened, its render folder keeps only what its clips use (no undo history exists yet)
    ValueTree watched;
    void watchEdit()
    {
        auto* e = project.getEditPtr();
        const ValueTree now = e != nullptr ? e->state : ValueTree();
        if (now == watched) return;
        watched.removeListener (this);
        for (auto& r : renders) r->cancel = true;
        renders.clear(); pending.clear(); wanted.clear();
        watched = now;
        watched.addListener (this);
        if (e != nullptr && project.hasFile()) cleanRenderFolder();
    }
    void cleanRenderFolder()
    {
        const auto dir = project.getFile().getParentDirectory().getChildFile (File::createLegalFileName (project.getFile().getFileNameWithoutExtension()) + " Pitch Renders");
        if (! dir.isDirectory()) return;
        std::set<String> used;
        for (auto* t : te::getAudioTracks (project.getEdit()))
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    used.insert (w->getOriginalFile().getFullPathName());
                    used.insert (w->state.getProperty ("mspitchOriginal").toString());
                    used.insert (w->state.getProperty ("mspitchRender").toString());
                }
        for (auto& f : dir.findChildFiles (File::findFiles, false, "*"))
            if (f.getFileName().contains (" pitch ") && (f.hasFileExtension ("wav") || f.hasFileExtension ("part")) && ! used.count (f.getFullPathName()))
                f.deleteFile();
    }

    static String renderName (const String& key) { return " pitch " + String::toHexString (key.hashCode64()); }

    void renderTick()
    {
        // finished renders: played if they are still what their clip wants
        for (size_t i = 0; i < renders.size();)
        {
            auto r = renders[i];
            if (! r->done) { ++i; continue; }
            renders.erase (renders.begin() + (long) i);
            const bool current = r->target != nullptr && wanted[r->target->itemID.toString()] == r->key;
            if (current && ! r->failed && ! r->cancel) playEditedFor (*r->target, r->out);
            if (r->target.get() == clip.get() && current)
                renderStatus = r->failed ? String ("Render failed")
                             : String (CharPointer_UTF8 ("Edited \xc2\xb7 ")) + (r->seconds < 1.0 ? String (jmax (1, roundToInt (r->seconds * 1000))) + " ms" : String (r->seconds, 1) + " s");
            repaint();
        }
        for (auto& r : renders)
            if (r->target.get() == clip.get()) { renderStatus = "Rendering " + String (roundToInt (r->progress.load() * 100)) + "%"; repaint (layout().bar); }
        // waiting clips whose time has come (and whose analysis is ready)
        const auto now = Time::getMillisecondCounter();
        for (size_t i = 0; i < pending.size();)
        {
            auto p = pending[i];
            if (now < p.due) { ++i; continue; }
            auto& c = *p.clip;
            std::shared_ptr<Job> jb = p.clip.get() == clip.get() ? job : analysisFor (originalOf (c), channelOf (c), nullptr);
            if (jb == nullptr) { pending.erase (pending.begin() + (long) i); continue; }
            if (! jb->done) { ++i; continue; }                                        // waits for the analysis
            pending.erase (pending.begin() + (long) i);
            if (jb->failed) { playFileFor (c, originalOf (c)); continue; }
            startRenderFor (c, jb);
        }
    }

    // the edits of a clip (the shown one: what is on screen; another: from its state)
    // ---- breaths of whole tracks (the track menu): each clip analysed (in the background, cached), then every breath
    // set `under` dB under that clip's singing (under < 0: back to as recorded); the clips render as usual
    struct BreathBatch { te::WaveAudioClip::Ptr clip; std::shared_ptr<Job> job; double under = 20.0; };
    std::vector<BreathBatch> breathBatch;
public:
    std::function<void (const String&)> onStatus;
    void levelBreathsOn (te::AudioTrack& t, double under)
    {
        int n = 0;
        project.getEdit().getUndoManager().beginNewTransaction (under < 0 ? "Breaths back" : "Breaths " + String (under, 0) + " dB under the voice");
        for (auto* c : t.getClips())
            if (auto* w = dynamic_cast<te::WaveAudioClip*> (c))
            {
                breathBatch.push_back ({ w, analysisFor (originalOf (*w), channelOf (*w), nullptr), under });
                ++n;
            }
        if (onStatus) onStatus (n == 0 ? String ("No audio clips on " + t.getName())
                                        : "Breaths on " + t.getName() + ": " + String (n) + (n == 1 ? " clip" : " clips") + " being analysed");
    }
    int breathBatchPending() const { return (int) breathBatch.size(); }
private:
    void breathBatchTick()
    {
        int changedClips = 0, total = 0;
        for (size_t i = 0; i < breathBatch.size();)
        {
            auto& b = breathBatch[i];
            if (b.clip == nullptr || ! b.clip->state.getParent().isValid()) { breathBatch.erase (breathBatch.begin() + (long) i); continue; }
            if (b.job == nullptr || ! b.job->done) { ++i; continue; }
            if (! b.job->failed)
            {
                mspitch::NoteEdits ed; mspitch::Scale sc;
                editsOf (*b.clip, ed, sc);
                for (auto& br : b.job->breaths)
                {
                    ed.setBreathGain (br, b.under < 0 ? 0.0 : jmin (0.0, br.features.levelBelowVoiceDb - b.under));
                    ++total;
                }
                const String j = ed.empty() ? String() : String (ed.toJson());
                auto& st = b.clip->state;
                if (j != st.getProperty ("mspitchEdits").toString())
                {
                    if (j.isEmpty()) st.removeProperty ("mspitchEdits", &project.getEdit().getUndoManager());
                    else st.setProperty ("mspitchEdits", j, &project.getEdit().getUndoManager());
                    ++changedClips;
                }
            }
            breathBatch.erase (breathBatch.begin() + (long) i);
        }
        if (total > 0 && onStatus) onStatus (String (total) + " breaths set" + (breathBatch.empty() ? String() : ", " + String ((int) breathBatch.size()) + " clips still being analysed"));
    }
public:
    void editsOf (te::WaveAudioClip& c, mspitch::NoteEdits& ed, mspitch::Scale& sc) const
    {
        if (&c == clip.get()) { ed = edits; sc = scale; return; }
        ed.clear();
        if (auto j = c.state.getProperty ("mspitchEdits").toString(); j.isNotEmpty())
            if (auto e = mspitch::NoteEdits::fromJson (j.toStdString())) ed = *e;
        sc = mspitch::Scale::twelveTet (6000.0);
        if (auto j = c.state.getProperty ("mspitchScale").toString(); j.isNotEmpty())
            if (auto s2 = mspitch::scaleFromJson (j.toStdString())) sc = *s2;
    }

    void startRenderFor (te::WaveAudioClip& c, const std::shared_ptr<Job>& jb)
    {
        adoptReplacedSource (c);
        const File orig = originalOf (c);
        const String id = c.itemID.toString();
        mspitch::NoteEdits ed; mspitch::Scale sc;
        editsOf (c, ed, sc);
        for (auto& r : renders) if (r->target.get() == &c) r->cancel = true;          // an older render of this clip
        if (ed.empty())
        {   // nothing edited: the clip plays its original
            wanted[id] = {};
            c.state.removeProperty ("mspitchRender", nullptr);
            playFileFor (c, orig);
            if (&c == clip.get()) renderStatus = {};
            repaint(); return;
        }
        // the per-hop edit for the shifter
        auto rc = ed.apply (jb->track, jb->notes, sc);
        ed.applySibilants (rc, jb->sibilants, jb->track.hopSeconds);
        ed.applyBreaths (rc, jb->breaths, jb->track.hopSeconds);
        mspitch::PitchEdit pe;
        pe.hopSeconds = jb->track.hopSeconds;
        const auto& fr = jb->track.frames;
        pe.protect = mspitch::NoteEdits::protectedFrames (jb->sibilants, fr.size(), jb->track.hopSeconds);
        for (size_t f = 0; f < fr.size(); ++f)
        {
            pe.sourceHz.push_back (fr[f].voiced ? fr[f].hz : 0.0);
            pe.shiftCents.push_back (f < rc.shift.size() ? rc.shift[f] : 0.0);
            pe.formantCents.push_back (f < rc.formant.size() ? rc.formant[f] : 0.0);
            pe.gainDb.push_back (f < rc.gainDb.size() ? rc.gainDb[f] : 0.0);
        }
        const String key = orig.getFullPathName() + "|" + String (orig.getLastModificationTime().toMilliseconds()) + "|" + String (orig.getSize())
                         + "|" + String (channelOf (c)) + "|" + String (ed.toJson()) + "|" + String (mspitch::scaleToJson (sc)) + (useEngineA() ? "|world-a1" : "|psola-b3");
        const bool engineA = useEngineA();
        wanted[id] = key;
        const File out = renderDir().getChildFile (File::createLegalFileName (orig.getFileNameWithoutExtension()) + renderName (key) + ".wav");
        if (out.existsAsFile()) { if (&c == clip.get()) renderStatus = "Edited"; playEditedFor (c, out); repaint(); return; }
        auto r = std::make_shared<RenderJob>();
        r->out = out; r->key = key; r->target = &c;
        renders.push_back (r);
        if (&c == clip.get()) renderStatus = "Rendering";
        std::thread ([r, orig, pe, engineA]
        {
            const auto t0 = Time::getMillisecondCounterHiRes();
            auto fail = [&r] { r->failed = true; r->done = true; };
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (orig));
            if (reader == nullptr || reader->lengthInSamples <= 0) { fail(); return; }
            const int nch = jmax (1, (int) reader->numChannels);
            const auto len = (int64) reader->lengthInSamples;
            std::vector<mspitch::Signal> ch ((size_t) nch);
            mspitch::Signal guide;
            guide.sampleRate = reader->sampleRate;
            guide.samples.assign ((size_t) len, 0.0f);
            for (auto& c2 : ch) { c2.sampleRate = reader->sampleRate; c2.samples.assign ((size_t) len, 0.0f); }
            AudioBuffer<float> buf (nch, 65536);
            for (int64 pos = 0; pos < len && ! r->cancel; pos += 65536)
            {
                const int n = (int) std::min<int64> (65536, len - pos);
                reader->read (&buf, 0, n, pos, true, true);
                for (int c2 = 0; c2 < nch; ++c2)
                    for (int i = 0; i < n; ++i)
                    {
                        const float v = buf.getSample (c2, i);
                        ch[(size_t) c2].samples[(size_t) (pos + i)] = v;
                        guide.samples[(size_t) (pos + i)] += v / (float) nch;
                    }
                r->progress = 0.2f * (float) (pos + n) / (float) len;
            }
            if (r->cancel) { r->done = true; return; }
            // the sound engine: A (WORLD-type, chosen by the blind listening test) or B (PSOLA)
            std::unique_ptr<mspitch::PitchShifter> shifter;
            if (engineA) shifter = std::make_unique<mspitch::WorldShifter>(); else shifter = std::make_unique<mspitch::PsolaShifter>();
            auto res = shifter->renderChannels (guide, ch, pe);
            r->progress = 0.85f;
            if (r->cancel) { r->done = true; return; }
            // written to a file of its own first, then moved, so a half-written file is never played and two
            // renders never share one. 32-bit float: peaks the rebuilt voice gains over 0 dBFS are kept (24-bit integer
            // clipped them hard - up to 144 samples a phrase), the fader after it decides the level
            const File tmp = r->out.getSiblingFile (r->out.getFileNameWithoutExtension() + "." + String::toHexString (Random().nextInt64()) + ".part");
            {
                WavAudioFormat wav;
                std::unique_ptr<OutputStream> os (tmp.createOutputStream());
                std::unique_ptr<AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os.get(), reader->sampleRate, (unsigned int) nch, 32, {}, 0) : nullptr);
                if (w == nullptr) { tmp.deleteFile(); fail(); return; }
                os.release();
                AudioBuffer<float> ob (nch, 65536);
                for (int64 pos = 0; pos < len && ! r->cancel; pos += 65536)
                {
                    const int n = (int) std::min<int64> (65536, len - pos);
                    for (int c2 = 0; c2 < nch; ++c2)
                        for (int i = 0; i < n; ++i) { const float v = res[(size_t) c2].samples[(size_t) (pos + i)]; ob.setSample (c2, i, std::isfinite (v) ? jlimit (-8.0f, 8.0f, v) : 0.0f); }
                    w->writeFromAudioSampleBuffer (ob, 0, n);
                }
            }
            if (r->cancel) { tmp.deleteFile(); r->done = true; return; }
            if (! (r->out.existsAsFile() ? tmp.deleteFile() : tmp.moveFileTo (r->out))) { tmp.deleteFile(); fail(); return; }
            r->seconds = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            r->progress = 1.0f;
            r->done = true;
        }).detach();
        repaint (layout().bar);
    }

    // Original | Edited (A/B) in the top bar, and the render state
    Rectangle<int> abRect() const { auto b = layout().bar.reduced (8, 5); b.removeFromRight (56 + 8); return b.removeFromRight (abWidth); }
    void drawListen (Graphics& g)
    {
        using namespace PitchLook;
        auto r = abRect().toFloat();
        const bool orig = listenOriginal(), any = ! edits.empty();
        g.setColour (P().bg3); g.fillRoundedRectangle (r, 6.0f);
        auto left = r.withWidth (r.getWidth() / 2), right = left.withX (left.getRight());
        g.setColour (accent()); g.fillRoundedRectangle ((orig ? left : right).reduced (2.0f), 5.0f);
        g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.setColour (orig ? Colours::white : dim()); g.drawText ("Original", left, Justification::centred, false);
        g.setColour (! orig ? Colours::white : (any ? dim() : dim().withAlpha (0.5f))); g.drawText ("Edited", right, Justification::centred, false);
        for (auto& rj : renders)
            if (rj->target.get() == clip.get())
            {   // a thin progress line under the switch
                g.setColour (violet()); g.fillRect (r.getX(), r.getBottom() + 1.0f, r.getWidth() * rj->progress.load(), 2.0f);
            }
        if (renderStatus.isNotEmpty())
        {
            g.setColour (renderStatus.startsWith ("Rendering") ? Colour (0xffff7a2e) : dim()); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (renderStatus, Rectangle<float> (r.getX() - 130.0f, r.getY(), 124.0f, r.getHeight()), Justification::centredRight, false);
        }
    }
    void listenClick (Point<int> p)
    {
        auto r = abRect();
        if (! r.contains (p)) return;
        setListenOriginal (p.x < r.getCentreX());
    }

    // ---- F7 Breath and F8 Sibilant: the detected breaths and "s" / "sh" as small marks on the bottom of the canvas;
    // each has its own level (breaths: -24 dB at most, never removed). The tool in use says which kind is edited.
    std::set<int> selSib, selBr;
    int hoverSib = -1;                          // (the hovered mark of the kind in use)
    std::set<int>& marksSel() { return tool == breathTool ? selBr : selSib; }
    int markCount (bool br) const { return job == nullptr || ! job->done ? 0 : br ? (int) job->breaths.size() : (int) job->sibilants.segments.size(); }
    double markStart (bool br, int i) const { return br ? job->breaths[(size_t) i].start : job->sibilants.segments[(size_t) i].start; }
    double markEnd (bool br, int i) const { return br ? job->breaths[(size_t) i].end : job->sibilants.segments[(size_t) i].end; }
    double markGain (const mspitch::NoteEdits& ed, int i) const
    { return tool == breathTool ? ed.breathGain (job->breaths[(size_t) i]) : ed.sibilantGain (job->sibilants.segments[(size_t) i]); }
    void setMarkGain (mspitch::NoteEdits& ed, int i, double g) const
    {
        if (tool == breathTool) ed.setBreathGain (job->breaths[(size_t) i], g);
        else ed.setSibilantGain (job->sibilants.segments[(size_t) i], jlimit (-60.0, 24.0, g));
    }
    Rectangle<float> markRect (bool br, int i, Rectangle<int> plot) const
    {
        const float x0 = (float) timeToX (markStart (br, i), plot), x1 = (float) timeToX (markEnd (br, i), plot);
        const bool on = tool == (br ? breathTool : sibilantTool);
        const float h = on ? 22.0f : 12.0f;
        return { x0, (float) plot.getBottom() - h - 4.0f, jmax (4.0f, x1 - x0), h };
    }
    int sibilantAt (Point<float> p) const       // the mark under p, of the kind the tool edits
    {
        if (job == nullptr || ! job->done || (tool != sibilantTool && tool != breathTool)) return -1;
        const bool br = tool == breathTool;
        auto plot = plotArea();
        for (int i = 0; i < markCount (br); ++i)
            if (markRect (br, i, plot).expanded (2.0f, 4.0f).contains (p)) return i;
        return -1;
    }
    String sibilantLabel (int i) const
    {
        const bool br = tool == breathTool;
        const double gv = markGain (edits, i);
        const String kind = br ? String ("breath") : String (job->sibilants.segments[(size_t) i].centroidHz > 5000 ? "s" : "sh");
        return kind + "  " + String (roundToInt ((markEnd (br, i) - markStart (br, i)) * 1000)) + " ms  "
             + String (CharPointer_UTF8 ("\xc2\xb7  ")) + (std::abs (gv) < 0.05 ? String ("0 dB") : String (gv >= 0 ? "+" : "") + String (gv, 1) + " dB");
    }
    void drawSibilants (Graphics& g, Rectangle<int> plot)
    {
        using namespace PitchLook;
        for (const bool br : { true, false })
        {
            const Colour sc (br ? 0xffa9bcd6 : 0xff7fd1c7);          // breaths: a soft blue-grey; sibilants: soft teal
            const bool on = tool == (br ? breathTool : sibilantTool);
            const auto& sel = br ? selBr : selSib;
            for (int i = 0; i < markCount (br); ++i)
            {
                if (markEnd (br, i) < viewStart || markStart (br, i) > viewEnd) continue;
                auto r = markRect (br, i, plot);
                const bool s2 = on && sel.count (i) > 0, hot = on && i == hoverSib;
                const double gv = br ? edits.breathGain (job->breaths[(size_t) i]) : edits.sibilantGain (job->sibilants.segments[(size_t) i]);
                g.setColour (sc.withAlpha (on ? (hot || s2 ? 0.55f : 0.32f) : 0.14f)); g.fillRoundedRectangle (r, 4.0f);
                // the level: a bar inside (0 dB = half height, -24 dB = empty, +24 dB = full)
                if (on && std::abs (gv) > 0.05)
                {
                    const float frac = (float) jlimit (0.0, 1.0, 0.5 + gv / 48.0);
                    g.setColour (sc.withAlpha (0.85f)); g.fillRect (r.withTop (r.getBottom() - r.getHeight() * frac).reduced (2.0f, 0.0f).withTrimmedBottom (2.0f));
                }
                g.setColour (s2 ? Colours::white : sc.withAlpha (on ? 0.9f : 0.35f)); g.drawRoundedRectangle (r, 4.0f, s2 ? 1.6f : 1.0f);
                if (on && r.getWidth() > 16.0f)
                {
                    g.setColour (Colours::white.withAlpha (0.9f)); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                    g.drawText (br ? "br" : (job->sibilants.segments[(size_t) i].centroidHz > 5000 ? "s" : "sh"), r.withTrimmedTop (1.0f), Justification::centred, false);
                }
            }
        }
    }
    void showMarksMenu (Rectangle<int> r)
    {
        if (job == nullptr || ! job->done) return;
        const bool br = tool == breathTool;
        PopupMenu m;
        m.addSectionHeader (String (markCount (br)) + (br ? " breaths found (never removed: -24 dB at most)" : " sibilants found"));
        const std::vector<double> steps = br ? std::vector<double> { -6.0, -10.0, -15.0, -24.0 } : std::vector<double> { -3.0, -6.0, -9.0, -12.0 };
        for (double gdb : steps)
            m.addItem (String (br ? "All breaths " : "All sibilants ") + String (gdb, 0) + " dB", [this, gdb, br]
            {
                if (job == nullptr || ! job->done || (tool == breathTool) != br) return;
                beginEdit (br ? "Pitch: all breaths" : "Pitch: all sibilants");
                for (int i = 0; i < markCount (br); ++i) setMarkGain (edits, i, gdb);
                commitEdits();
            });
        if (br)
        {
            // even: every breath brought to the same distance under the singing (a loud breath goes down more, a
            // quiet one less or not at all) - sounds more natural than one fixed cut for all
            m.addSeparator();
            for (double under : { 15.0, 20.0, 25.0, 30.0 })
                m.addItem ("Every breath " + String (under, 0) + " dB under the voice", [this, under]
                {
                    if (job == nullptr || ! job->done || tool != breathTool) return;
                    beginEdit ("Pitch: breaths even");
                    for (int i = 0; i < markCount (true); ++i)
                        setMarkGain (edits, i, jmin (0.0, job->breaths[(size_t) i].features.levelBelowVoiceDb - under));
                    commitEdits();
                });
        }
        m.addSeparator();
        m.addItem (String (br ? "All breaths" : "All sibilants") + " back to 0 dB", [this, br]
        {
            if (job == nullptr || ! job->done || (tool == breathTool) != br) return;
            beginEdit (br ? "Pitch: all breaths back" : "Pitch: all sibilants back");
            for (int i = 0; i < markCount (br); ++i) setMarkGain (edits, i, 0.0);
            commitEdits();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (r)).withDeletionCheck (*this));
    }

    // the breath model trained on the user's own vocals (mspitch_breaths), if there is one next to the app's data;
    // until then the rules decide
    static const mspitch::BreathModel* breathModel()
    {
        static const mspitch::BreathModel m = []
        {
            // only a model file in the app's data folder (a training checked by ear). The built-in model learned from
            // rule-made labels and failed the user's listening test (40 hard cases: 35 % right, the rules 50 %, the
            // rules with the duration / level limits 82 %), so the rules decide for now.
            mspitch::BreathModel x;
            x.load (Settings::appDataDir().getChildFile ("breath-model.json").getFullPathName().toStdString());
            return x;
        }();
        return m.valid() ? &m : nullptr;
    }

    // ---- the pitch detector: pYIN alone, or pYIN's voicing with MaxF0 (our own model, trained on our synthetic
    // voices) choosing the pitch; a setting of the app (a changed choice re-analyses)
    static bool useMaxF0() { return Settings::get().getBoolValue ("pitch.maxf0", true); }
    static const mspitch::HarmonicNet& maxf0Net()
    {
        static const mspitch::HarmonicNet net = [] { mspitch::HarmonicNet n; n.loadBuiltIn(); return n; }();
        return net;
    }
    void showTrackerMenu()
    {
        PopupMenu m;
        m.addSectionHeader ("Pitch detection");
        m.addItem ("pYIN + MaxF0 (our model)", true, useMaxF0(), [this] { setMaxF0 (true); });
        m.addItem ("pYIN only", true, ! useMaxF0(), [this] { setMaxF0 (false); });
        m.addSectionHeader ("Sound engine (moved notes)");
        m.addItem ("A: WORLD-type (chosen by the blind test)", true, useEngineA(), [this] { setEngineA (true); });
        m.addItem ("B: PSOLA", true, ! useEngineA(), [this] { setEngineA (false); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition().withDeletionCheck (*this));
    }
    static bool useEngineA() { return Settings::get().getValue ("pitch.engine", "A") == "A"; }      // A won the blind test (2026-11-07: 12 A, 1 B, 5 same)
    void setEngineA (bool on)
    {
        if (on == useEngineA()) return;
        Settings::get().setValue ("pitch.engine", on ? "A" : "B");
        scheduleRender (0);
    }
    void setMaxF0 (bool on)
    {
        if (on == useMaxF0()) return;
        Settings::get().setValue ("pitch.maxf0", on);
        startAnalysis(); loadEdits(); scheduleRender (0);
    }
};
