#pragma once
#include "Project.h"
#include "RenderDialog.h"

//==============================================================================
// Render queue: pieces of projects (a cycle, a cut clip, a selection ... with their own start / end and the
// format chosen in the Render window) wait here and are rendered together. Saved in the settings, survives restarts.
class RenderQueue : public Component, private ListBoxModel, private Timer
{
public:
    // start / end < 0: an old entry - the whole song, or the project's cycle range when cycleOnly
    struct Job { File project, output; bool cycleOnly = false; String status; double start = -1.0, end = -1.0; int fmt = 0, bits = 24; double rate = 0.0; String label; juce::int64 added = 0; };

    static Array<Job> load()
    {
        Array<Job> jobs;
        if (auto xml = parseXML (Settings::get().getValue ("renderQueue")))
            for (auto* j : xml->getChildIterator())
            {
                Job job;
                job.project = File (j->getStringAttribute ("project"));
                job.output = File (j->getStringAttribute ("output"));
                job.cycleOnly = j->getBoolAttribute ("cycle");
                job.start = j->getDoubleAttribute ("start", -1.0);
                job.end = j->getDoubleAttribute ("end", -1.0);
                job.fmt = j->getIntAttribute ("fmt", 0);
                job.bits = j->getIntAttribute ("bits", 24);
                job.label = j->getStringAttribute ("label");
                job.rate = j->getDoubleAttribute ("rate", 0.0);
                job.added = j->getStringAttribute ("added").getLargeIntValue();
                jobs.add (job);
            }
        return jobs;
    }

    static void save (const Array<Job>& jobs)
    {
        XmlElement x ("RENDERQUEUE");
        for (auto& j : jobs)
        {
            auto* e = x.createNewChildElement ("JOB");
            e->setAttribute ("project", j.project.getFullPathName());
            e->setAttribute ("output", j.output.getFullPathName());
            e->setAttribute ("cycle", j.cycleOnly);
            e->setAttribute ("start", j.start);
            e->setAttribute ("end", j.end);
            e->setAttribute ("fmt", j.fmt);
            e->setAttribute ("bits", j.bits);
            e->setAttribute ("label", j.label);
            e->setAttribute ("rate", j.rate);
            e->setAttribute ("added", String (j.added));
        }
        Settings::get().setValue ("renderQueue", x.toString());
        Settings::get().saveIfNeeded();
    }

    static int count() { return load().size(); }

    // the whole song or the cycle range, as before (File menu items)
    static void add (const File& projectFile, bool cycleOnly)
    {
        auto out = Settings::userDir().getChildFile ("Renders").getChildFile (projectFile.getFileNameWithoutExtension() + (cycleOnly ? "_cycle" : "") + ".wav");
        addPiece (projectFile, cycleOnly ? "cycle" : String(), -1.0, -1.0, out, 0, 24, 0.0, cycleOnly);
    }

    // one piece with its own range; the output name never takes the place of a file that exists or waits in the queue
    static void addPiece (const File& projectFile, const String& label, double start, double end, File out, int fmt, int bits, double rate, bool cycleOnly = false)
    {
        auto jobs = load();
        auto taken = [&] (const File& f) { if (f.exists()) return true; for (auto& j : jobs) if (j.output == f) return true; return false; };
        const auto dir = out.getParentDirectory(); const auto stem = out.getFileNameWithoutExtension(); const auto ext = out.getFileExtension();
        for (int n = 1; taken (out); ) out = dir.getChildFile (stem + " " + String (++n) + ext);
        Job j; j.project = projectFile; j.output = out; j.cycleOnly = cycleOnly; j.start = start; j.end = end; j.fmt = fmt; j.bits = bits; j.rate = rate; j.label = label; j.added = Time::currentTimeMillis();
        jobs.add (j);
        save (jobs);
    }

    RenderQueue (Project& p) : project (p)
    {
        jobs = load();
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (26);
        list.setMultipleSelectionEnabled (true);
        for (auto* b : { &removeB, &closeB, &renderSel, &renderAll }) addAndMakeVisible (b);
        renderAll.setToggleState (true, dontSendNotification);          // (the main button: drawn in the accent colour)
        renderAll.onClick = [this] { Array<int> all; for (int i = 0; i < jobs.size(); ++i) all.add (i); runJobs (all); };
        renderSel.onClick = [this] { Array<int> sel; auto rows = list.getSelectedRows(); for (int i = 0; i < rows.size(); ++i) sel.add (rows[i]); runJobs (sel); };
        removeB.onClick = [this]
        {
            auto rows = list.getSelectedRows();
            for (int i = rows.size(); --i >= 0;) if (isPositiveAndBelow (rows[i], jobs.size())) jobs.remove (rows[i]);
            save (jobs); list.deselectAllRows(); list.updateContent(); repaint();
        };
        closeB.onClick = [this] { if (auto* d = findParentComponentOfClass<DocumentWindow>()) d->closeButtonPressed(); };
        setSize (900, 360);
        lastXml = Settings::get().getValue ("renderQueue");
        startTimer (700);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg1);
        auto h = headerArea();
        g.setColour (P().bg2); g.fillRect (h);
        g.setColour (P().line); g.fillRect (h.removeFromBottom (1));
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        const char* names[] = { "Added", "Project", "Range", "Format", "Target", "Status" };
        for (int c = 0; c < 6; ++c) g.drawText (names[c], colX (c, h.getWidth()) + 10, h.getY(), colW (c, h.getWidth()) - 12, h.getHeight(), Justification::centredLeft, true);
        if (jobs.isEmpty())
        {
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Empty. In the Render window mark a place, then Queue > Add to queue.", list.getBounds(), Justification::centred, true);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto foot = r.removeFromBottom (48).reduced (12, 9);
        renderAll.setBounds (foot.removeFromRight (100)); foot.removeFromRight (8);
        renderSel.setBounds (foot.removeFromRight (120)); foot.removeFromRight (8);
        closeB.setBounds (foot.removeFromRight (80));
        removeB.setBounds (foot.removeFromLeft (130));
        r.removeFromTop (28);
        list.setBounds (r);
    }

    int getNumRows() override { return jobs.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
    {
        if (! isPositiveAndBelow (row, jobs.size())) return;
        auto& j = jobs.getReference (row);
        if (sel) { g.setColour (P().accent.withAlpha (0.25f)); g.fillRect (0, 0, w, h); }
        g.setFont (FontOptions (UI::fs (12.0f)));
        auto cell = [&] (int c, const String& t, Colour col)
        {
            g.setColour (col);
            g.drawText (t, colX (c, w) + 10, 0, colW (c, w) - 12, h, Justification::centredLeft, true);
        };
        cell (0, j.added > 0 ? Time (j.added).formatted ("%y-%m-%d %H:%M:%S") : String ("-"), P().text2);
        cell (1, j.project.getFileNameWithoutExtension(), P().text);
        cell (2, rangeText (j), P().text);
        cell (3, formatText (j), P().text2);
        cell (4, j.output.getFullPathName(), P().text2);
        cell (5, j.status.isEmpty() ? String ("queued") : j.status, j.status.startsWith ("Done") ? P().green : j.status.startsWith ("Fail") ? P().red : P().text2);
    }

private:
    // pieces added from the Render window while this window is open show up here (the statuses stay)
    void timerCallback() override
    {
        if (running) return;
        auto now = Settings::get().getValue ("renderQueue");
        if (now == lastXml) return;
        lastXml = now;
        auto fresh = load();
        for (auto& n : fresh) for (auto& o : jobs) if (o.output == n.output) n.status = o.status;
        jobs = fresh;
        list.updateContent(); repaint();
    }

    String lastXml;
    bool running = false;
    Project& project;
    Array<Job> jobs;
    ListBox list;
    UI::FlatButton removeB { "Remove selected" }, closeB { "Close" }, renderSel { "Render selected" }, renderAll { "Render all" };

    Rectangle<int> headerArea() const { return getLocalBounds().removeFromTop (28); }
    // the columns: Added | Project | Range | Format | Target | Status
    static int colX (int c, int w) { const int fr[] = { 0, 15, 27, 39, 53, 90 }; return w * fr[c] / 100; }
    static int colW (int c, int w) { return (c == 5 ? w : colX (c + 1, w)) - colX (c, w); }

    static String mmss (double t) { return String::formatted ("%d:%02d", (int) t / 60, (int) t % 60); }

    static String rangeText (const Job& j)
    {
        if (j.start >= 0 && j.end > j.start) return mmss (j.start) + String (CharPointer_UTF8 (" \xe2\x80\x93 ")) + mmss (j.end);
        return j.cycleOnly ? String ("cycle") : String ("whole song");
    }

    static String formatText (const Job& j)
    {
        const char* f[] = { "WAV", "AIFF", "FLAC" };
        return String (f[jlimit (0, 2, j.fmt)]) + " " + String (j.bits) + "-bit" + (j.rate > 0 ? "  " + String (j.rate / 1000.0, 1) + " kHz" : String());
    }

    void runJobs (const Array<int>& which)
    {
        auto& afm = project.engine.getAudioFileFormatManager();
        File lastOut;
        running = true;
        for (auto idx : which)
        {
            if (! isPositiveAndBelow (idx, jobs.size())) continue;
            auto& j = jobs.getReference (idx);
            j.status = "Rendering";
            list.repaint();
            if (! j.project.existsAsFile()) { j.status = "Failed: missing"; continue; }
            auto edit = te::loadEditFromFile (project.engine, j.project);
            if (edit == nullptr) { j.status = "Failed: can't open"; continue; }
            auto& tc = edit->getTransport();
            const auto range = j.start >= 0 && j.end > j.start
                ? te::TimeRange (te::TimePosition::fromSeconds (j.start), te::TimePosition::fromSeconds (j.end))
                : j.cycleOnly ? tc.getLoopRange() : te::TimeRange (te::TimePosition(), edit->getLength());
            j.output.getParentDirectory().createDirectory();
            te::Renderer::Parameters p (*edit);
            p.destFile = j.output;
            p.audioFormat = j.fmt == 1 ? afm.getAiffFormat() : j.fmt == 2 ? afm.getFlacFormat() : afm.getWavFormat();
            p.bitDepth = j.bits;
            p.sampleRateForAudio = j.rate > 0 ? j.rate : jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
            p.time = range;
            for (int i = 0; i < te::getAllTracks (*edit).size(); ++i) p.tracksToDo.setBit (i);
            p.usePlugins = true;
            p.useMasterPlugins = true;
            String err;
            auto out = RenderView::render (p, err, false);
            j.status = out.existsAsFile() ? "Done" : (err.isNotEmpty() ? "Failed: " + err : String ("Failed"));
            if (out.existsAsFile()) lastOut = out;
            list.repaint();
        }
        running = false;
        lastXml = Settings::get().getValue ("renderQueue");
        if (lastOut != File()) lastOut.revealToUser();
    }
};
