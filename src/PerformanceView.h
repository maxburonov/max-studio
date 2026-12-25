#pragma once
#include "Project.h"
#include <sys/resource.h>
#include <deque>

//==============================================================================
// (302) Window > Performance: what the audio engine is doing now, and per track what it costs.
// Design: design/302_performance.png. Tiles: audio callback load (and its peak over the last 5 s), Max Studio's
// own CPU (getrusage, % of one core), the buffer and the device latencies, dropouts since the window opened, tracks
// by state. Table: every track with its state, plug-ins, FX CPU (the engine's per-plug-in measurement: share of
// one buffer's time), latency of its plug-ins and the delay added so it lines up ("waits for"). Sorted by FX CPU.
// States: Off (switched off by the user), Sleeping (nothing it could play), Resting (stopped: its plug-ins are
// not run, silence gate), Running.
class PerformanceView : public Component, private Timer
{
public:
    explicit PerformanceView (Project& p) : project (p)
    {
        if (auto* dev = project.engine.getDeviceManager().deviceManager.getCurrentAudioDevice()) xrun0 = dev->getXRunCount();
        cpu0 = procMs(); wall0 = Time::getMillisecondCounterHiRes();
        setSize (900, 560);
        refresh();
        startTimerHz (4);
    }

    struct Row
    {
        String name; Colour colour; String state; int plugins = 0; double cpu = 0; double latency = 0, waits = 0; bool hasLatency = true;
        String latencyFrom; double latencyMost = 0;          // the plug-in that adds the most of it
        te::Track* track = nullptr;                          // (used only while the rows are made)
    };
    std::vector<Row> rows;                                   // (tests read it)
    double load = 0, loadPeak = 0, procPct = 0;
    int dropouts = 0, running = 0, resting = 0;

    void refresh()
    {
        auto& dm = project.engine.getDeviceManager();
        auto* dev = dm.deviceManager.getCurrentAudioDevice();
        const double now = Time::getMillisecondCounterHiRes();

        load = dm.getCpuUsage();
        history.push_back ({ now, load });
        while (! history.empty() && now - history.front().first > 5000.0) history.pop_front();
        loadPeak = 0; for (auto& h : history) loadPeak = jmax (loadPeak, h.second);

        const double c = procMs();
        if (now - wall0 > 100.0) { procPct = 100.0 * (c - cpu0) / (now - wall0); cpu0 = c; wall0 = now; }
        dropouts = dev != nullptr ? jmax (0, dev->getXRunCount() - xrun0) : 0;

        rows.clear(); running = resting = 0;
        auto& edit = project.getEdit();
        const bool stopped = ! edit.getTransport().isPlaying() && ! edit.getTransport().isRecording();
        const double sr = dev != nullptr ? dev->getCurrentSampleRate() : 48000.0;
        // what a chain costs: its plug-ins, their load and their delay
        auto readChain = [] (Row& r, te::PluginList& list, int& restable, int& restingNow)
        {
            for (auto* pl : list)
            {
                const bool helper = dynamic_cast<te::VolumeAndPanPlugin*> (pl) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr
                                    || dynamic_cast<MonitorPlugin*> (pl) != nullptr;
                if (! helper && pl->isEnabled()) ++r.plugins;
                if (! pl->isEnabled()) continue;
                r.cpu += pl->getCpuUsage();
                r.latency += pl->getLatencySeconds();
                if (pl->getLatencySeconds() > r.latencyMost) { r.latencyMost = pl->getLatencySeconds(); r.latencyFrom = pl->getName(); }
                if (const int st = pl->restState.load(); st >= 0) { ++restable; if (st == 1) ++restingNow; }
            }
        };
        // (2026-12-26, mixer-29) the folder buses too, and the master
        for (auto* t : te::getAllTracks (edit))
        {
            auto* folder = dynamic_cast<te::FolderTrack*> (t);
            if (folder != nullptr ? ! folder->isSubmixFolder() : dynamic_cast<te::AudioTrack*> (t) == nullptr) continue;
            Row r; r.track = t;
            r.name = t->getName(); r.colour = t->getColour().isTransparent() ? Colour (0xff6f6f6f) : t->getColour();
            int restable = 0, restingNow = 0;
            readChain (r, t->pluginList, restable, restingNow);
            const bool off = (bool) t->state.getProperty ("maxTrackOff", false);
            const bool asleep = (bool) t->state.getProperty ("maxIdleSleep", false);
            if (off)                                   r.state = "Off";
            else if (asleep || ! t->isProcessing (false)) r.state = "Sleeping";
            else if (stopped && restable > 0 && restingNow == restable) { r.state = "Resting"; ++resting; }
            else                                       { r.state = "Running"; ++running; }
            r.hasLatency = ! off;
            if (r.state == "Resting" || r.state == "Sleeping" || r.state == "Off") r.cpu = 0;
            rows.push_back (r);
        }
        // "waits for": signals are lined up where they meet - in the folder bus or the track they play into, or in the master.
        // What arrives there is late by the track's own plug-ins and by what plays into it
        std::map<te::Track*, te::Track*> into;
        std::map<te::Track*, double> own, late;
        for (auto& r : rows)
        {
            te::Track* dst = nullptr;
            for (auto* f = r.track->getParentFolderTrack(); f != nullptr && dst == nullptr; f = f->getParentFolderTrack()) if (f->isSubmixFolder()) dst = f;
            if (dst == nullptr) if (auto* at = dynamic_cast<te::AudioTrack*> (r.track)) dst = at->getOutput().getDestinationTrack();
            into[r.track] = dst; own[r.track] = late[r.track] = r.latency;
        }
        for (int pass = 0; pass < 32; ++pass)          // (as deep as buses are nested)
        {
            bool changed = false;
            std::map<te::Track*, double> in;
            for (auto& [t, dst] : into) if (dst != nullptr) in[dst] = jmax (in[dst], late[t]);
            for (auto& [t, x] : in) if (const double v = own[t] + x; v > late[t] + 1.0e-9) { late[t] = v; changed = true; }
            if (! changed) break;
        }
        std::map<te::Track*, double> most;             // (nullptr: the master)
        for (auto& [t, dst] : into) most[dst] = jmax (most[dst], late[t]);
        for (auto& r : rows) { r.waits = jmax (0.0, most[into[r.track]] - late[r.track]); r.track = nullptr; }
        {
            Row r;
            r.name = "Master"; r.colour = Colour (0xff6f6f6f);
            int restable = 0, restingNow = 0;
            readChain (r, edit.getMasterPluginList(), restable, restingNow);
            r.state = stopped && restable > 0 && restingNow == restable ? "Resting" : "Running";
            if (r.state == "Resting") r.cpu = 0;
            rows.push_back (r);
        }
        std::stable_sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.cpu > b.cpu; });
        ignoreUnused (sr);
        setSize (getWidth(), jmax (560, 190 + (int) rows.size() * 31 + 50));
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1.darker (0.15f));
        auto& dm = project.engine.getDeviceManager();
        auto* dev = dm.deviceManager.getCurrentAudioDevice();
        const auto txt = Colour (0xffe4e4e4), dim = c.text3;
        const auto acc = UI::vivid (Colour (0xff1f6bff)), green = UI::vivid (Colour (0xff00c853)), red = UI::vivid (Colour (0xffff3d2e));
        const auto cyan = UI::vivid (Colour (0xff1fc8f0));

        // tiles
        struct Tile { String name, value, sub; double frac; Colour valueCol; };
        const double sr = dev != nullptr ? dev->getCurrentSampleRate() : 0.0;
        const int cores = jmax (1, SystemStats::getNumCpus());
        const int buf = dev != nullptr ? dev->getCurrentBufferSizeSamples() : 0;
        auto ms = [&] (int samples) { return sr > 0 ? String (1000.0 * samples / sr, 1) + " ms" : String ("-"); };
        std::vector<Tile> tiles {
            { "AUDIO LOAD", String (load * 100.0, 1) + " %", "peak " + String (loadPeak * 100.0, 1) + " %", load, txt },
            { "MAX STUDIO CPU", String (procPct / cores, 1) + " %", "of " + String (cores) + " cores  ·  " + String (procPct, 0) + " % of one", procPct / 100.0 / cores, txt },
            { "BUFFER", dev != nullptr ? String (buf) + " @ " + String (sr / 1000.0, sr == std::floor (sr / 1000.0) * 1000.0 ? 0 : 1) + " kHz" : String ("no device"),
              dev != nullptr ? ms (dev->getInputLatencyInSamples() + buf) + " in  ·  " + ms (dev->getOutputLatencyInSamples() + buf) + " out" : String(), -1.0, txt },
            { "DROPOUTS", String (dropouts), "since this window opened", -1.0, dropouts > 0 ? red : green },
            { "TRACKS", String (jmax (0, (int) rows.size() - 1)),String (running) + " running  ·  " + String (resting) + " resting", -1.0, txt } };
        const float tw = (getWidth() - 32.0f - 4 * 10.0f) / 5.0f;
        float x = 16.0f;
        for (auto& t : tiles)
        {
            Rectangle<float> r (x, 16.0f, tw, 86.0f);
            g.setColour (c.bg2); g.fillRoundedRectangle (r, 8.0f);
            g.setColour (dim); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText (t.name, r.reduced (12, 0).withY (r.getY() + 9).withHeight (14), Justification::centredLeft);
            g.setColour (t.valueCol); g.setFont (FontOptions (UI::fs (20.0f), Font::bold));
            g.drawText (t.value, r.reduced (12, 0).withY (r.getY() + 25).withHeight (26), Justification::centredLeft, true);
            if (t.frac >= 0.0)
            {
                auto bar = Rectangle<float> (r.getX() + 12, r.getY() + 58, r.getWidth() - 24, 5);
                g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (bar, 2.0f);
                g.setColour (t.frac > 0.7 ? red : acc); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) jlimit (0.0, 1.0, t.frac)), 2.0f);
            }
            g.setColour (dim); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (t.sub, r.reduced (12, 0).withY (r.getY() + 66).withHeight (14), Justification::centredLeft, true);
            x += tw + 10.0f;
        }

        // table
        const int cols[] = { 16, 230, 340, 430, 640, 760 };
        const char* names[] = { "TRACK", "STATE", "PLUG-INS", "FX CPU  \xe2\x96\xbc", "LATENCY", "WAITS FOR" };
        float y = 118.0f;
        g.setColour (c.bg2); g.fillRoundedRectangle (16.0f, y, getWidth() - 32.0f, 26.0f, 6.0f);
        g.setColour (dim); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        for (int i = 0; i < 6; ++i) g.drawText (String (CharPointer_UTF8 (names[i])), cols[i] + 10, (int) y + 6, 200, 14, Justification::centredLeft);
        y += 32.0f;
        auto msOf = [] (double s) { return s < 0.00005 ? String ("0") : String (s * 1000.0, 1) + " ms"; };
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto& r = rows[i];
            if (i % 2 == 0) { g.setColour (c.bg1); g.fillRoundedRectangle (16.0f, y - 3, getWidth() - 32.0f, 30.0f, 5.0f); }
            g.setColour (UI::vivid (r.colour)); g.fillRoundedRectangle (26.0f, y + 3, 4.0f, 18.0f, 2.0f);
            g.setColour (txt); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (r.name, 38, (int) y + 4, cols[1] - 38, 16, Justification::centredLeft, true);
            const auto sc = r.state == "Running" ? green : r.state == "Resting" ? cyan : r.state == "Sleeping" ? Colour (0xff808080) : Colour (0xff5f5f5f);
            g.setColour (sc); g.fillEllipse ((float) cols[1] + 10, y + 9, 7, 7);
            g.setColour (r.state == "Off" ? dim : sc); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (r.state, cols[1] + 24, (int) y + 4, 100, 16, Justification::centredLeft);
            g.setColour (txt); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (String (r.plugins), cols[2] + 10, (int) y + 4, 60, 16, Justification::centredLeft);
            auto bar = Rectangle<float> ((float) cols[3] + 10, y + 8, 140, 8);
            g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (bar, 3.0f);
            if (r.cpu > 0.0)
            {
                g.setColour (r.cpu > 0.25 ? red : acc);
                g.fillRoundedRectangle (bar.withWidth (jmax (3.0f, bar.getWidth() * (float) jlimit (0.0, 1.0, r.cpu / 0.10))), 3.0f);   // full bar = 10 % of a buffer
                g.setColour (txt); g.drawText (String (r.cpu * 100.0, 1) + " %", cols[3] + 160, (int) y + 3, 70, 16, Justification::centredLeft);
            }
            else { g.setColour (dim); g.drawText (String (CharPointer_UTF8 ("\xe2\x80\x94")), cols[3] + 160, (int) y + 3, 70, 16, Justification::centredLeft); }
            g.setColour (r.hasLatency && r.latency >= 0.00005 ? txt : dim);
            g.drawText (r.hasLatency ? msOf (r.latency) : String ("-"), cols[4] + 10, (int) y + 4, 70, 16, Justification::centredLeft);
            if (r.hasLatency && r.latencyMost >= 0.0005)       // which plug-in adds it
            {
                g.setColour (dim); g.setFont (FontOptions (UI::fs (10.0f)));
                g.drawText (r.latencyFrom, cols[4] + 72, (int) y + 4, cols[5] - cols[4] - 70, 16, Justification::centredLeft, true);
                g.setFont (FontOptions (UI::fs (12.0f)));
            }
            g.setColour (dim);
            g.drawText (r.hasLatency ? msOf (r.waits) : String ("-"), cols[5] + 10, (int) y + 4, 100, 16, Justification::centredLeft);
            y += 31.0f;
        }
        g.setColour (dim); g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText ("Resting: stopped, its plug-ins are not run until sound or Play.  Sleeping: nothing it could play.  "
                    "Latency: the track's plug-ins;  waits for: delay added so it lines up.", 16, (int) y + 10, getWidth() - 32, 16, Justification::centredLeft, true);
    }

private:
    Project& project;
    std::deque<std::pair<double, double>> history;
    int xrun0 = 0;
    double cpu0 = 0, wall0 = 0;

    static double procMs()
    {
        rusage ru {}; getrusage (RUSAGE_SELF, &ru);
        return (ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000.0 + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000.0;
    }
    void timerCallback() override { refresh(); }
};

// the window: scrolls when there are many tracks
class PerformanceWindowContent : public Component
{
public:
    explicit PerformanceWindowContent (Project& p) : view (p)
    {
        vp.setViewedComponent (&view, false);
        vp.setScrollBarsShown (true, false);
        addAndMakeVisible (vp);
        setSize (900, 560);
    }
    void resized() override { vp.setBounds (getLocalBounds()); view.setSize (getWidth() - (vp.isVerticalScrollBarShown() ? vp.getScrollBarThickness() : 0), view.getHeight()); }
    PerformanceView view;
private:
    Viewport vp;
};
