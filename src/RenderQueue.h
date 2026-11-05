#pragma once
#include "Project.h"

//==============================================================================
// Render queue: collect projects (whole song or the cycle range) and render
// them all in one go. Saved in the settings, survives restarts.
class RenderQueue : public Component, private ListBoxModel
{
public:
    struct Job { File project, output; bool cycleOnly = false; String status; };

    static Array<Job> load()
    {
        Array<Job> jobs;
        if (auto xml = parseXML (Settings::get().getValue ("renderQueue")))
            for (auto* j : xml->getChildIterator())
                jobs.add ({ File (j->getStringAttribute ("project")), File (j->getStringAttribute ("output")), j->getBoolAttribute ("cycle"), {} });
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
        }
        Settings::get().setValue ("renderQueue", x.toString());
    }

    static void add (const File& projectFile, bool cycleOnly)
    {
        auto jobs = load();
        auto out = Settings::userDir().getChildFile ("Renders").getChildFile (projectFile.getFileNameWithoutExtension() + (cycleOnly ? "_cycle" : "") + ".wav");
        jobs.add ({ projectFile, out, cycleOnly, {} });
        save (jobs);
    }

    RenderQueue (Project& p) : project (p)
    {
        jobs = load();
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (28);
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
        g.drawText ("Add jobs with File > Add to Render Queue (saved projects only). Each job renders to WAV in Music/Max Studio/Renders.",
                    getLocalBounds().reduced (14, 10).removeFromBottom (18), Justification::centredLeft);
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
        g.drawText (j.project.getFileNameWithoutExtension() + (j.cycleOnly ? "  (cycle)" : ""), 10, 0, w / 2, h, Justification::centredLeft, true);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + j.output.getFileName(), w / 2, 0, w / 3, h, Justification::centredLeft, true);
        g.setColour (j.status.startsWith ("Done") ? P().green : j.status.startsWith ("Fail") ? P().red : P().text2);
        g.drawText (j.status.isEmpty() ? String ("queued") : j.status, w - 120, 0, 110, h, Justification::centredRight);
    }

private:
    Project& project;
    Array<Job> jobs;
    ListBox list;
    UI::FlatButton renderAll { "Render all" }, removeB { "Remove" }, clearB { "Clear" };

    void runAll()
    {
        for (auto& j : jobs)
        {
            j.status = "Rendering";
            list.repaint();
            if (! j.project.existsAsFile()) { j.status = "Failed: missing"; continue; }
            auto edit = te::loadEditFromFile (project.engine, j.project);
            if (edit == nullptr) { j.status = "Failed: can't open"; continue; }
            juce::BigInteger tracks;
            for (int i = 0; i < te::getAllTracks (*edit).size(); ++i) tracks.setBit (i);
            auto& tc = edit->getTransport();
            auto range = j.cycleOnly ? tc.getLoopRange() : te::TimeRange (te::TimePosition(), edit->getLength());
            j.output.getParentDirectory().createDirectory();
            auto ok = te::Renderer::renderToFile ("Render", j.output, *edit, range, tracks, true, true, {}, true);
            j.status = ok ? "Done" : "Failed";
            list.repaint();
        }
        Settings::userDir().getChildFile ("Renders").revealToUser();
    }
};
