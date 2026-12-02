#pragma once
#include "Project.h"
#include "RenderDialog.h"

//==============================================================================
// Render queue: pieces of projects (a cycle, a cut clip, a selection ... with their own start / end and the
// format chosen in the Render window) wait here and are rendered together. Saved in the settings, survives restarts.
class RenderQueue : public Component, private ListBoxModel
{
public:
    // start / end < 0: an old entry - the whole song, or the project's cycle range when cycleOnly
    struct Job { File project, output; bool cycleOnly = false; String status; double start = -1.0, end = -1.0; int fmt = 0, bits = 24; String label; };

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
        }
        Settings::get().setValue ("renderQueue", x.toString());
        Settings::get().saveIfNeeded();
    }

    static int count() { return load().size(); }

    // the whole song or the cycle range, as before (File menu items)
    static void add (const File& projectFile, bool cycleOnly)
    {
        auto out = Settings::userDir().getChildFile ("Renders").getChildFile (projectFile.getFileNameWithoutExtension() + (cycleOnly ? "_cycle" : "") + ".wav");
        addPiece (projectFile, cycleOnly ? "cycle" : String(), -1.0, -1.0, out, 0, 24, cycleOnly);
    }

    // one piece with its own range; the output name never takes the place of a file that exists or waits in the queue
    static void addPiece (const File& projectFile, const String& label, double start, double end, File out, int fmt, int bits, bool cycleOnly = false)
    {
        auto jobs = load();
        auto taken = [&] (const File& f) { if (f.exists()) return true; for (auto& j : jobs) if (j.output == f) return true; return false; };
        const auto dir = out.getParentDirectory(); const auto stem = out.getFileNameWithoutExtension(); const auto ext = out.getFileExtension();
        for (int n = 1; taken (out); ) out = dir.getChildFile (stem + " " + String (++n) + ext);
        Job j; j.project = projectFile; j.output = out; j.cycleOnly = cycleOnly; j.start = start; j.end = end; j.fmt = fmt; j.bits = bits; j.label = label;
        jobs.add (j);
        save (jobs);
    }

    RenderQueue (Project& p) : project (p)
    {
        jobs = load();
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (30);
        for (auto* b : { &renderAll, &removeB, &clearB }) addAndMakeVisible (b);
        renderAll.onClick = [this] { runAll(); };
        removeB.onClick = [this] { auto r = list.getSelectedRow(); if (isPositiveAndBelow (r, jobs.size())) { jobs.remove (r); save (jobs); list.updateContent(); repaint(); } };
        clearB.onClick = [this] { jobs.clear(); save (jobs); list.updateContent(); repaint(); };
        setSize (720, 420);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg1);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (jobs.isEmpty() ? "Empty. In the Render window press Add to Queue (cycle, cut clip or selection)."
                                   : "Render all writes each piece next to the name shown.",
                    getLocalBounds().reduced (14, 10).removeFromBottom (18), Justification::centredLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        auto bar = r.removeFromTop (30);
        renderAll.setBounds (bar.removeFromLeft (140)); bar.removeFromLeft (8);
        removeB.setBounds (bar.removeFromLeft (100)); bar.removeFromLeft (8);
        clearB.setBounds (bar.removeFromLeft (80));
        r.removeFromTop (8);
        r.removeFromBottom (24);
        list.setBounds (r);
    }

    int getNumRows() override { return jobs.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
    {
        if (! isPositiveAndBelow (row, jobs.size())) return;
        auto& j = jobs.getReference (row);
        if (sel) { g.setColour (P().accent.withAlpha (0.25f)); g.fillRect (0, 0, w, h); }
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (j.output.getFileName(), 10, 0, w * 45 / 100, h, Justification::centredLeft, true);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (describe (j), w * 45 / 100 + 14, 0, w * 33 / 100, h, Justification::centredLeft, true);
        g.setColour (j.status.startsWith ("Done") ? P().green : j.status.startsWith ("Fail") ? P().red : P().text2);
        g.drawText (j.status.isEmpty() ? String ("queued") : j.status, w - 120, 0, 110, h, Justification::centredRight, true);
    }

private:
    Project& project;
    Array<Job> jobs;
    ListBox list;
    UI::FlatButton renderAll { "Render all" }, removeB { "Remove" }, clearB { "Clear" };

    static String mmss (double t) { return String::formatted ("%d:%02d.%d", (int) t / 60, (int) t % 60, (int) ((t - std::floor (t)) * 10.0)); }

    static String describe (const Job& j)
    {
        String range = j.start >= 0 && j.end > j.start ? mmss (j.start) + String (CharPointer_UTF8 (" \xe2\x80\x93 ")) + mmss (j.end)
                                                       : (j.cycleOnly ? String ("cycle") : String ("whole song"));
        const char* f[] = { "WAV", "AIFF", "FLAC" };
        return j.project.getFileNameWithoutExtension() + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + range
               + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + f[jlimit (0, 2, j.fmt)] + " " + String (j.bits);
    }

    void runAll()
    {
        auto& afm = project.engine.getAudioFileFormatManager();
        File lastOut;
        for (auto& j : jobs)
        {
            if (j.status.startsWith ("Done")) continue;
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
            p.sampleRateForAudio = jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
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
        if (lastOut != File()) lastOut.revealToUser();
    }
};
