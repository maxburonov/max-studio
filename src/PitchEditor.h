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
#include "mspitch/core/Units.h"
#include "mspitch/tuning/Scale.h"

namespace PitchLook
{
    inline Colour bg()        { return Colour (0xff0d0e15); }
    inline Colour band()      { return Colour (0xff10111a); }
    inline Colour panel()     { return Colour (0xff11121a); }
    inline Colour line()      { return Colour (0xff1c1e2a); }
    inline Colour lineC()     { return Colour (0xff2a2c3d); }
    inline Colour lavender()  { return Colour (0xffa99bf3); }
    inline Colour violet()    { return Colour (0xff7c5cff); }
    inline Colour accent()    { return Colour (0xff6a57e8); }
    inline Colour label()     { return Colour (0xffb9a8ff); }
    inline Colour text()      { return Colour (0xffd6d6de); }
    inline Colour dim()       { return Colour (0xff8a8aa0); }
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

class PitchCanvas : public Component, private Timer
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
        startTimerHz (30);
    }
    ~PitchCanvas() override { if (job != nullptr) job->cancel = true; }

    void setClip (te::WaveAudioClip* c)
    {
        if (c == clip.get()) return;
        clip = c;
        restoreScale();
        startAnalysis();
        fitToClip();
    }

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
        auto r = getLocalBounds();
        g.setColour (panel()); g.fillRect (r.removeFromTop (barH));
        auto mini = r.removeFromTop (miniH);
        auto timeRuler = r.removeFromTop (rulerH);
        auto ruler = r.removeFromLeft (rulerW);
        auto plot = r;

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
            g.setColour (panel()); g.fillRect (timeRuler);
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
        hoverNote = noteAt (e.position);
        repaint();
    }
    void mouseExit (const MouseEvent&) override  { hover = false; repaint(); }
    void mouseDoubleClick (const MouseEvent&) override { fitToClip(); }
    void mouseDown (const MouseEvent& e) override
    {
        auto r = getLocalBounds().withTrimmedTop (barH);
        auto mini = r.removeFromTop (miniH);
        auto timeRuler = r.removeFromTop (rulerH).withTrimmedLeft (rulerW);
        if (mini.contains (e.getPosition())) { draggingMini = true; moveMiniTo (e.position.x); return; }
        if (timeRuler.contains (e.getPosition())) { setPlayhead (xToTime (e.position.x, plotArea())); return; }
        panStart = e.getPosition(); panView = { viewStart, viewEnd, centsLo, centsHi };
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (draggingMini) { moveMiniTo (e.position.x); return; }
        // dragging the empty canvas pans (the note tools take over in stage 2)
        auto plot = plotArea();
        const double dt = (double) (e.getPosition().x - panStart.x) / jmax (1, plot.getWidth()) * (panView[1] - panView[0]);
        const double dc = (double) (e.getPosition().y - panStart.y) / jmax (1, plot.getHeight()) * (panView[3] - panView[2]);
        viewStart = panView[0] - dt; viewEnd = panView[1] - dt; centsLo = panView[2] + dc; centsHi = panView[3] + dc;
        clampView(); repaint();
    }
    void mouseUp (const MouseEvent&) override { draggingMini = false; }

    // the view (for tests and the editor)
    void setView (double t0, double t1, double c0, double c1) { viewStart = t0; viewEnd = t1; centsLo = c0; centsHi = c1; clampView(); repaint(); }
    const mspitch::Scale& getScale() const { return scale; }
    void chooseScale (int index) { scaleBox.setSelectedId (index + 1, sendNotificationSync); }

private:
    static constexpr int barH = 32, miniH = 22, rulerH = 18, rulerW = 72;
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

    Rectangle<int> plotArea() const { return getLocalBounds().withTrimmedTop (barH + miniH + rulerH).withTrimmedLeft (rulerW); }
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
        if (auto it = cache().find (jobKey); it != cache().end() && ! it->second->failed) { job = it->second; resized(); repaint(); return; }
        auto j = std::make_shared<Job>();
        job = j;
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
        if (job != nullptr && job->done && ! fittedOnce) { fittedOnce = true; resized(); fitToClip(); }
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
    Rectangle<float> blobRect (const mspitch::Note& n, Rectangle<int> plot) const
    {
        const float x0 = (float) timeToX (n.start, plot), x1 = (float) timeToX (n.end, plot);
        const float h = jlimit (14.0f, 30.0f, (float) jmap (n.rmsDb, -45.0, -10.0, 14.0, 30.0));
        const float y = (float) centsToY (n.centreCents, plot);
        return { x0, y - h / 2, jmax (4.0f, x1 - x0 - 1.0f), h };
    }
    int noteAt (Point<float> p) const
    {
        if (job == nullptr || ! job->done) return -1;
        auto plot = plotArea();
        for (int i = 0; i < (int) job->notes.size(); ++i) if (blobRect (job->notes[(size_t) i], plot).expanded (2).contains (p)) return i;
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
            auto r = blobRect (n, plot);
            const float rad = jmin (r.getHeight() * 0.42f, r.getWidth() * 0.5f);
            const bool hot = i == hoverNote;
            if (hot) { g.setColour (lavender().withAlpha (0.22f)); g.fillRoundedRectangle (r.expanded (4.0f), rad + 4.0f); }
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
                    const float px = (float) timeToX (fr[(size_t) f].time, plot), py = (float) centsToY (fr[(size_t) f].cents, plot);
                    if (first) { under.startNewSubPath (px, r.getBottom()); under.lineTo (px, py); first = false; } else under.lineTo (px, py);
                }
                if (! first)
                {
                    under.lineTo (under.getCurrentPosition().x, r.getBottom()); under.closeSubPath();
                    g.setColour (Colours::white.withAlpha (0.16f)); g.fillPath (under);
                }
            }
            g.setColour (Colours::white.withAlpha (hot ? 0.55f : 0.22f)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
            // the handle dot on top
            if (r.getWidth() > 10)
            {
                auto d = Rectangle<float> (7.0f, 7.0f).withCentre ({ r.getCentreX(), r.getY() });
                g.setColour (bg()); g.fillEllipse (d);
                g.setColour (Colours::white.withAlpha (0.9f)); g.drawEllipse (d, 1.3f);
            }
            // off the scale centre: a dot and the cents
            auto m = scale.nearest (n.centreCents);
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
                const bool ok = x.voiced && std::abs (x.cents - lastC) < 300.0;
                const bool confident = x.confidence >= 0.35;
                const float px = (float) timeToX (x.time, plot), py = (float) centsToY (x.cents, plot);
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
                lastC = x.cents;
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
        auto m = getLocalBounds().withTrimmedTop (barH).removeFromTop (miniH).withTrimmedLeft (rulerW);
        const double t = ((double) x - m.getX()) / jmax (1, m.getWidth()) * duration(), span = viewEnd - viewStart;
        viewStart = t - span / 2; viewEnd = viewStart + span;
        clampView(); repaint();
    }

    void drawStatus (Graphics& g)
    {
        using namespace PitchLook;
        auto bar = getLocalBounds().removeFromTop (barH).reduced (10, 0);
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
};
