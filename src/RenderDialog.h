#pragma once
// included from Main.cpp

//==============================================================================
// Render window (File > Render, ⇧⌘R).
//  Source : master mix / stems of every track / stems of the selected tracks /
//           the selected tracks as one mix
//  Range  : whole song / cycle / time selection / each marker region / each selected clip
//  Format : WAV · AIFF · FLAC · OGG · MP3 (LAME) · M4A-AAC (macOS); 16 / 24 / 32-bit float;
//           44.1 / 48 / 88.2 / 96 kHz; stereo or mono; dither
//  Level  : off, peak -0.1 / -1 dB, loudness -14 / -16 / -9 / -23 LUFS (true peak -1 dB)
//  Extras : master FX on/off, tail (reverb / delay), tail wrapped to the start (seamless loop),
//           file name with $project $track $region $bpm $key $date, folder, add the
//           result to the project, reveal when done. Settings are remembered.
//==============================================================================
// Rendering with a live waveform (like Reaper): the mix is drawn as it is written,
// with progress, speed (x realtime) and time left. Errors are shown, never swallowed,
// and every render is written to render.log in the app-data folder.
namespace RenderView
{
    inline void log (const String& line)
    {
        auto f = Settings::appDataDir().getChildFile ("render.log");
        if (f.getSize() > 512 * 1024) f.deleteFile();
        f.appendText (Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + line + "\n");
    }

    // receives every block the renderer writes and keeps min / max per column
    struct Wave : public AudioFormatWriter::ThreadedWriter::IncomingDataReceiver
    {
        static constexpr int bins = 900;
        std::atomic<float> lo[2][bins], hi[2][bins];          // per channel (left / right; mono uses 0)
        std::atomic<int> channels { 2 };
        std::atomic<bool> mono { false };                     // both channels the same = a mono signal
        std::atomic<int64> total { 0 }, written { 0 }, differing { 0 };
        std::atomic<double> rate { 44100.0 };
        std::atomic<float> peak { 0.0f };

        Wave() { clear(); }
        void clear() { for (int c = 0; c < 2; ++c) for (int i = 0; i < bins; ++i) { lo[c][i] = 0.0f; hi[c][i] = 0.0f; } written = 0; differing = 0; peak = 0.0f; }

        void reset (int numChannels, double sampleRate, int64 totalSamples) override
        {
            clear();
            channels = jlimit (1, 2, numChannels);
            rate = sampleRate;
            total = jmax ((int64) 1, totalSamples);
        }

        void addBlock (int64 start, const AudioBuffer<float>& b, int off, int num) override
        {
            auto tot = total.load();
            auto nch = jmin (2, b.getNumChannels());
            for (int i = 0; i < num; ++i)
            {
                auto bin = (int) jlimit ((int64) 0, (int64) bins - 1, (start + i) * bins / tot);
                for (int ch = 0; ch < nch; ++ch)
                {
                    auto v = b.getSample (ch, off + i);
                    if (v < lo[ch][bin]) lo[ch][bin] = v;
                    if (v > hi[ch][bin]) hi[ch][bin] = v;
                    if (std::abs (v) > peak) peak = std::abs (v);
                }
                if (nch == 2 && std::abs (b.getSample (0, off + i) - b.getSample (1, off + i)) > 1.0e-4f) ++differing;
            }
            mono = nch < 2 || differing.load() == 0;
            written = start + num;
        }
    };

    class View : public Component, private Timer
    {
    public:
        View (Wave& w, const String& name) : wave (w), fileName (name) { setSize (620, 190); startTimerHz (30); start = Time::getMillisecondCounterHiRes(); }

        void paint (Graphics& g) override
        {
            auto& c = P();
            auto r = getLocalBounds().toFloat();
            g.setColour (c.lcd); g.fillRoundedRectangle (r, 8.0f);
            auto info = r.removeFromBottom (36.0f).reduced (12.0f, 4.0f);
            auto area = r.reduced (10.0f, 10.0f);
            auto tot = (double) wave.total.load(), done = (double) wave.written.load();
            auto frac = tot > 0 ? jlimit (0.0, 1.0, done / tot) : 0.0;

            // the grid: a line every 10 % and the centre
            g.setColour (c.line2.withAlpha (0.5f));
            for (int i = 1; i < 10; ++i) g.fillRect (area.getX() + area.getWidth() * (float) i / 10.0f, area.getY(), 1.0f, area.getHeight());

            // the mix as it is written: one lane for a mono signal, L and R for stereo; in the theme's colour
            auto col = ThemeManager::get().isLogicTheme() ? c.accent2 : c.accent;
            auto doneBins = (int) std::floor (frac * Wave::bins);
            auto bw = area.getWidth() / (float) Wave::bins;
            bool stereo = ! wave.mono.load();
            auto drawLane = [&] (int ch, Rectangle<float> lane)
            {
                g.setColour (c.line2.withAlpha (0.6f)); g.fillRect (lane.getX(), lane.getCentreY(), lane.getWidth(), 1.0f);
                for (int i = 0; i < doneBins && i < Wave::bins; ++i)
                {
                    auto h = lane.getHeight() * 0.5f;
                    auto hi = wave.hi[ch][i].load(), lo = wave.lo[ch][i].load();
                    auto y1 = lane.getCentreY() - jmin (1.0f, hi) * h;
                    auto y2 = lane.getCentreY() - jmax (-1.0f, lo) * h;
                    g.setColour (hi > 0.999f || lo < -0.999f ? c.red : col.withAlpha (0.9f));
                    g.fillRect (lane.getX() + i * bw, y1, jmax (1.0f, bw), jmax (1.0f, y2 - y1));
                }
            };
            if (stereo)
            {
                auto top = area.withHeight (area.getHeight() * 0.5f - 2.0f), bottom = area.withTrimmedTop (area.getHeight() * 0.5f + 2.0f);
                drawLane (0, top); drawLane (1, bottom);
                g.setColour (c.text3); g.setFont (FontOptions (9.0f, Font::bold));
                g.drawText ("L", top.withWidth (14.0f), Justification::topLeft); g.drawText ("R", bottom.withWidth (14.0f), Justification::topLeft);
            }
            else drawLane (0, area);
            // where the render is now
            auto x = area.getX() + area.getWidth() * (float) frac;
            g.setColour (c.text.withAlpha (0.9f)); g.fillRect (x - 0.5f, area.getY() - 4.0f, 1.5f, area.getHeight() + 8.0f);

            // read-outs
            auto rate = jmax (1.0, wave.rate.load());
            auto elapsed = (Time::getMillisecondCounterHiRes() - start) / 1000.0;
            auto renderedSec = done / rate, totalSec = tot / rate;
            auto speed = elapsed > 0.05 ? renderedSec / elapsed : 0.0;
            auto left = speed > 0.01 ? (totalSec - renderedSec) / speed : 0.0;
            auto mmss = [] (double s) { return String::formatted ("%d:%02d", (int) s / 60, (int) s % 60); };
            auto pk = Decibels::gainToDecibels (wave.peak.load(), -100.0f);
            g.setFont (FontOptions (11.5f, Font::bold));
            g.setColour (c.text);
            g.drawText (fileName, info.removeFromTop (14.0f), Justification::centredLeft, true);
            g.setFont (FontOptions (11.0f));
            g.setColour (c.text2);
            String line;
            line << String (roundToInt (frac * 100.0)) << " %    " << mmss (renderedSec) << " / " << mmss (totalSec)
                 << "    " << String (speed, 1) << "x realtime    " << (frac < 1.0 ? "about " + mmss (left) + " left" : String ("finishing")) << "    peak "
                 << (pk > -99.0f ? String (pk, 1) + " dBFS" : String ("-inf"));
            g.drawText (line, info, Justification::centredLeft, true);
            if (pk > -0.01f)
            {
                g.setColour (c.red); g.setFont (FontOptions (11.0f, Font::bold));
                g.drawText ("CLIPPING", info, Justification::centredRight);
            }
        }

    private:
        Wave& wave;
        String fileName;
        double start = 0;
        void timerCallback() override { repaint(); }
    };

    class Window : public ThreadWithProgressWindow
    {
    public:
        Window (te::Renderer::RenderTask& t, Wave& w, const String& name)
            : ThreadWithProgressWindow ("Rendering", true, true, 10000, "Cancel"), task (t), view (w, name)
        {
            getAlertWindow()->addCustomComponent (&view);
        }
        ~Window() override { if (auto* aw = getAlertWindow()) aw->removeCustomComponent (0); }

        void run() override
        {
            while (! threadShouldExit())
            {
                if (task.runJob() != ThreadPoolJob::jobNeedsRunningAgain) break;
                setProgress (jlimit (0.0, 1.0, (double) task.getCurrentTaskProgress()));
                setStatusMessage (task.getJobName());
            }
            if (threadShouldExit()) { task.signalJobShouldExit(); cancelled = true; }
        }
        bool cancelled = false;

    private:
        te::Renderer::RenderTask& task;
        View view;
    };

    // renders like te::Renderer::renderToFile, but with the waveform window; the reason is put into `error` when no file comes out
    inline File render (const te::Renderer::Parameters& r, String& error)
    {
        error.clear();
        log ("start  " + r.destFile.getFullPathName() + "  " + String (r.time.getStart().inSeconds(), 2) + "-" + String (r.time.getEnd().inSeconds(), 2) + " s  "
             + String (r.sampleRateForAudio) + " Hz  " + String (r.bitDepth) + " bit  tracks " + String (r.tracksToDo.countNumberOfSetBits()));
        if (r.time.getLength().inSeconds() <= 0.001) { error = "The range to render is empty (is there anything in the song / cycle?)"; log ("fail   " + error); return {}; }
        if (r.tracksToDo.countNumberOfSetBits() == 0) { error = "No tracks to render"; log ("fail   " + error); return {}; }
        auto dir = r.destFile.getParentDirectory();
        if (! dir.createDirectory() || ! dir.hasWriteAccess()) { error = "Can't write into the folder " + dir.getFullPathName(); log ("fail   " + error); return {}; }

        const te::Edit::ScopedRenderStatus srs (*r.edit, true);
        te::TransportControl::stopAllTransports (*r.engine, false, true);
        Wave wave;
        auto task = te::render_utils::createRenderTask (r, "Rendering", nullptr, &wave);
        if (task == nullptr) { error = "Couldn't start the render (the selected range was empty)"; log ("fail   " + error); return {}; }
        bool cancelled = false;
        {
            Window w (*task, wave, r.destFile.getFileName());
           #if JUCE_MODAL_LOOPS_PERMITTED
            w.runThread();
           #else
            while (task->runJob() == ThreadPoolJob::jobNeedsRunningAgain) {}
           #endif
            cancelled = w.cancelled;
        }
        if (cancelled) { r.destFile.deleteFile(); error = "Render cancelled"; log ("cancel"); return {}; }
        if (task->errorMessage.isNotEmpty())
        {
            r.destFile.deleteFile();
            error = task->errorMessage;
            log ("fail   " + error);
            return {};
        }
        if (! r.destFile.existsAsFile() || r.destFile.getSize() == 0)
        {
            error = "The render finished but no file was written to " + r.destFile.getFullPathName();
            log ("fail   " + error);
            return {};
        }
        log ("done   " + String (r.destFile.getSize() / 1024) + " KB");
        return r.destFile;
    }
}

class RenderDialog : public Component
{
public:
    RenderDialog (Project& p, std::function<void (const String&)> statusFn, std::function<void (const File&, bool)> queueFn)
        : project (p), status (std::move (statusFn)), addToQueue (std::move (queueFn))
    {
        auto combo = [this] (ComboBox& c, const StringArray& items, const String& key, int def)
        {
            c.addItemList (items, 1);
            c.setSelectedItemIndex (jlimit (0, items.size() - 1, Settings::get().getIntValue ("render." + key, def)), dontSendNotification);
            c.onChange = [this, &c, key] { Settings::get().setValue ("render." + key, c.getSelectedItemIndex()); updateSummary(); };
            addAndMakeVisible (c);
        };
        combo (sourceBox, { "Master mix", "Stems: every track", "Stems: selected tracks", "Selected tracks as one mix" }, "source", 0);
        combo (rangeBox, { "Whole song", "Cycle range", "Time selection", "Each marker region", "Each selected clip" }, "range", 0);
        combo (formatBox, formatNames(), "format", 0);
        combo (bitsBox, { "16-bit", "24-bit", "32-bit float" }, "bits", 1);
        combo (rateBox, { "Project / device rate", "44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz" }, "rate", 0);
        combo (chanBox, { "Stereo", "Mono" }, "channels", 0);
        combo (levelBox, { "No normalising", "Peak -0.1 dB", "Peak -1 dB", "Loudness -14 LUFS (streaming)", "Loudness -16 LUFS (Apple)",
                           "Loudness -9 LUFS (club)", "Loudness -23 LUFS (broadcast)" }, "level", 0);
        combo (tailBox, { "No tail", "Tail 1 s", "Tail 2 s", "Tail 4 s", "Tail 8 s" }, "tail", 0);
        combo (qualityBox, { "320 kbps", "256 kbps", "192 kbps", "128 kbps" }, "quality", 0);

        auto toggle = [this] (ToggleButton& t, const String& text, const String& key, bool def)
        {
            t.setButtonText (text);
            t.setToggleState (Settings::get().getBoolValue ("render." + key, def), dontSendNotification);
            t.onClick = [this, &t, key] { Settings::get().setValue ("render." + key, t.getToggleState()); updateSummary(); };
            addAndMakeVisible (t);
        };
        toggle (masterFxT, "Master effects", "masterFx", true);
        toggle (ditherT, "Dither (16-bit)", "dither", true);
        toggle (wrapT, "Wrap the tail to the start (seamless loop)", "wrap", false);
        toggle (trimT, "Trim silence at both ends", "trim", false);
        toggle (addT, "Add the result to the project", "addToProject", false);
        toggle (revealT, "Show in Finder when done", "reveal", true);

        addAndMakeVisible (nameEd);
        nameEd.setText (Settings::get().getValue ("render.pattern", "$project $region"), dontSendNotification);
        nameEd.onTextChange = [this] { Settings::get().setValue ("render.pattern", nameEd.getText()); updateSummary(); };
        folder = File (Settings::get().getValue ("render.folder"));
        if (! folder.isDirectory()) folder = Settings::userDir().getChildFile ("Renders");
        addAndMakeVisible (folderB);
        folderB.onClick = [this] { chooseFolder(); };
        addAndMakeVisible (renderB); addAndMakeVisible (queueB); addAndMakeVisible (cancelB);
        renderB.onClick = [this] { run(); };
        queueB.onClick = [this]
        {
            project.save();
            if (project.hasFile() && addToQueue) addToQueue (project.getFile(), rangeBox.getSelectedItemIndex() == 1);
            close();
        };
        cancelB.onClick = [this] { close(); };
        queueB.setEnabled (project.hasFile());
        updateSummary();
        setSize (620, 560);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg2);
        g.setFont (FontOptions (11.0f, Font::bold));
        for (auto& l : labels)
        {
            g.setColour (c.text3);
            g.drawText (l.first, l.second, Justification::centredRight);
        }
        g.setColour (c.bg1); g.fillRoundedRectangle (summaryArea.toFloat(), 6.0f);
        g.setColour (c.text2); g.setFont (FontOptions (11.5f));
        g.drawFittedText (summary, summaryArea.reduced (10, 6), Justification::topLeft, 4);
    }

    void resized() override
    {
        labels.clear();
        auto r = getLocalBounds().reduced (16);
        auto row = [&] (const String& label, int h = 26) { auto rr = r.removeFromTop (h); r.removeFromTop (6); labels.push_back ({ label, rr.removeFromLeft (110).withTrimmedRight (10) }); return rr; };
        sourceBox.setBounds (row ("SOURCE"));
        rangeBox.setBounds (row ("RANGE"));
        {
            auto rr = row ("FORMAT");
            formatBox.setBounds (rr.removeFromLeft (rr.getWidth() / 3).withTrimmedRight (4));
            bitsBox.setBounds (rr.removeFromLeft (rr.getWidth() / 2).withTrimmedRight (4));
            auto isLossy = formatIsLossy();
            bitsBox.setVisible (! isLossy); qualityBox.setVisible (isLossy);
            qualityBox.setBounds (bitsBox.getBounds());
            rateBox.setBounds (rr);
        }
        {
            auto rr = row ("CHANNELS");
            chanBox.setBounds (rr.removeFromLeft (rr.getWidth() / 3).withTrimmedRight (4));
            masterFxT.setBounds (rr.removeFromLeft (rr.getWidth() / 2));
            ditherT.setBounds (rr);
        }
        levelBox.setBounds (row ("LEVEL"));
        {
            auto rr = row ("TAIL");
            tailBox.setBounds (rr.removeFromLeft (140).withTrimmedRight (6));
            wrapT.setBounds (rr);
        }
        trimT.setBounds (row (""));
        nameEd.setBounds (row ("FILE NAME"));
        folderB.setBounds (row ("FOLDER"));
        addT.setBounds (row ("", 22));
        revealT.setBounds (row ("", 22));
        auto bottom = r.removeFromBottom (32);
        cancelB.setBounds (bottom.removeFromRight (90)); bottom.removeFromRight (6);
        queueB.setBounds (bottom.removeFromRight (150)); bottom.removeFromRight (6);
        renderB.setBounds (bottom.removeFromRight (120));
        r.removeFromBottom (8);
        summaryArea = r;
    }

    // UI test: name + render
    void debugRun (const String& name) { nameEd.setText (name, true); renderB.triggerClick(); }

private:
    Project& project;
    std::function<void (const String&)> status;
    std::function<void (const File&, bool)> addToQueue;
    ComboBox sourceBox, rangeBox, formatBox, bitsBox, rateBox, chanBox, levelBox, tailBox, qualityBox;
    ToggleButton masterFxT, ditherT, wrapT, trimT, addT, revealT;
    TextEditor nameEd;
    UI::FlatButton folderB { "" }, renderB { "Render" }, queueB { "Add to Render Queue" }, cancelB { "Cancel" };
    File folder;
    String summary;
    Rectangle<int> summaryArea;
    std::vector<std::pair<String, Rectangle<int>>> labels;
    std::unique_ptr<FileChooser> chooser;
    String lastError;

    enum Fmt { wav, aiff, flac, ogg, mp3, m4a };

    static File lameBinary()
    {
        for (auto p : { "/opt/homebrew/bin/lame", "/usr/local/bin/lame", "/usr/bin/lame" })
            if (File (p).existsAsFile()) return File (p);
        return {};
    }

    static StringArray formatNames()
    {
        StringArray s { "WAV", "AIFF", "FLAC", "OGG Vorbis" };
        s.add (lameBinary().existsAsFile() ? "MP3" : "MP3 (install lame)");
        s.add ("M4A (AAC)");
        return s;
    }

    Fmt fmt() const { return (Fmt) jlimit (0, 5, formatBox.getSelectedItemIndex()); }
    bool formatIsLossy() const { auto f = fmt(); return f == ogg || f == mp3 || f == m4a; }
    static String extOf (Fmt f) { const char* e[] = { ".wav", ".aif", ".flac", ".ogg", ".mp3", ".m4a" }; return e[f]; }

    void chooseFolder()
    {
        chooser = std::make_unique<FileChooser> ("Render into this folder", folder);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            if (fc.getResult().isDirectory()) { folder = fc.getResult(); Settings::get().setValue ("render.folder", folder.getFullPathName()); updateSummary(); }
        });
    }

    void close() { if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0); }

    //==============================================================================
    struct Job { String trackName, regionName; te::TimeRange range; juce::BigInteger tracks; bool master = true; };

    Array<te::Track*> sourceTracks (int mode)
    {
        auto& edit = project.getEdit();
        Array<te::Track*> out;
        if (mode == 1)
        {
            for (auto t : te::getAudioTracks (edit))
                if (! t->getClips().isEmpty() || TrackHelpers::roleOf (*t) == "bus") out.add (t);
        }
        else if (mode == 2 || mode == 3)
        {
            for (auto t : project.getSelection().getItemsOfType<te::Track>()) out.add (t);
            if (out.isEmpty() && project.selectedTrack != nullptr) out.add (project.selectedTrack.get());
        }
        return out;
    }

    juce::BigInteger bitsFor (const Array<te::Track*>& ts)
    {
        auto all = te::getAllTracks (project.getEdit());
        juce::BigInteger b;
        for (auto* t : ts)
        {
            if (auto i = all.indexOf (t); i >= 0) b.setBit (i);
            if (auto f = dynamic_cast<te::FolderTrack*> (t))
                for (auto sub : f->getAllSubTracks (true)) if (auto i = all.indexOf (sub); i >= 0) b.setBit (i);
            for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
                if (auto i = all.indexOf (p); i >= 0) b.setBit (i);
        }
        return b;
    }

    Array<std::pair<String, te::TimeRange>> ranges()
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        Array<std::pair<String, te::TimeRange>> out;
        auto song = te::TimeRange (te::TimePosition(), edit.getLength());
        switch (rangeBox.getSelectedItemIndex())
        {
            case 1: out.add ({ "cycle", tr.getLoopRange() }); break;
            case 2:
            {
                auto s = (double) edit.state.getProperty ("maxMarqueeStart", -1.0);
                auto loop = tr.getLoopRange();
                if (s >= 0) out.add ({ "selection", te::TimeRange (te::TimePosition::fromSeconds (s), loop.getEnd() > te::TimePosition::fromSeconds (s) ? loop.getEnd() : song.getEnd()) });
                else out.add ({ "cycle", loop });
                break;
            }
            case 3:
            {
                // a marker starts a region that runs to the next marker (or the end of the song)
                auto markers = edit.getMarkerManager().getMarkers();
                std::sort (markers.begin(), markers.end(), [] (auto& a, auto& b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
                for (int i = 0; i < markers.size(); ++i)
                {
                    auto s = markers[i]->getPosition().getStart();
                    auto e = i + 1 < markers.size() ? markers[i + 1]->getPosition().getStart() : song.getEnd();
                    if (e > s) out.add ({ markers[i]->getName(), te::TimeRange (s, e) });
                }
                if (out.isEmpty()) out.add ({ "song", song });
                break;
            }
            case 4:
                for (auto c : project.getSelection().getItemsOfType<te::Clip>()) out.add ({ c->getName(), c->getPosition().time });
                if (out.isEmpty()) out.add ({ "song", song });
                break;
            default: out.add ({ "song", song }); break;
        }
        return out;
    }

    String fileNameFor (const String& track, const String& region) const
    {
        auto& edit = project.getEdit();
        auto n = nameEd.getText().trim();
        if (n.isEmpty()) n = "$project $region";
        n = n.replace ("$project", project.getTitle())
             .replace ("$track", track)
             .replace ("$region", region == "song" ? String() : region)
             .replace ("$bpm", String (edit.tempoSequence.getTempo (0)->getBpm(), 0) + "bpm")
             .replace ("$key", edit.state.getProperty ("maxKey").toString())
             .replace ("$date", Time::getCurrentTime().formatted ("%Y-%m-%d"));
        if (track.isNotEmpty() && ! nameEd.getText().contains ("$track")) n << " " << track;
        n = File::createLegalFileName (n.trim().replace ("  ", " "));
        return n.isEmpty() ? String ("Render") : n;
    }

    std::vector<Job> jobs()
    {
        std::vector<Job> out;
        auto& edit = project.getEdit();
        auto mode = sourceBox.getSelectedItemIndex();
        auto rs = ranges();
        for (auto& r : rs)
        {
            if (mode == 0)
            {
                juce::BigInteger all;
                for (int i = 0; i < te::getAllTracks (edit).size(); ++i) all.setBit (i);
                out.push_back ({ {}, r.first, r.second, all, true });
            }
            else if (mode == 3)
                out.push_back ({ "selection", r.first, r.second, bitsFor (sourceTracks (3)), false });
            else
                for (auto* t : sourceTracks (mode))
                    out.push_back ({ t->getName(), r.first, r.second, bitsFor ({ t }), false });
        }
        return out;
    }

    void updateSummary()
    {
        folderB.setButtonText (folder.getFullPathName());
        auto js = jobs();
        summary = String ((int) js.size()) + " file" + (js.size() == 1 ? "" : "s") + " will be rendered";
        if (! js.empty()) summary << ", e.g.  " << fileNameFor (js[0].trackName, js[0].regionName) << extOf (fmt());
        if (fmt() == mp3 && ! lameBinary().existsAsFile()) summary << "\nMP3 needs the LAME encoder: in Terminal  brew install lame";
        if (fmt() == m4a) summary << "\nAAC uses the encoder built into macOS.";
        if (levelBox.getSelectedItemIndex() >= 3) summary << "\nLoudness normalising keeps the true peak under -1 dBTP.";
        resized();
        repaint();
    }

    //==============================================================================
    void run()
    {
        auto& edit = project.getEdit();
        folder.createDirectory();
        auto js = jobs();
        if (js.empty()) { if (status) status ("Nothing to render"); return; }
        auto& afm = project.engine.getAudioFileFormatManager();
        auto f = fmt();
        int done = 0;
        lastError.clear();
        File last;
        for (auto& j : js)
        {
            auto base = fileNameFor (j.trackName, j.regionName);
            auto finalFile = folder.getNonexistentChildFile (base, extOf (f), false);
            bool convert = f == mp3 || f == m4a;
            auto renderFile = convert ? File::createTempFile (".wav") : finalFile;

            te::Renderer::Parameters p (edit);
            p.destFile = renderFile;
            p.audioFormat = f == aiff ? afm.getAiffFormat() : f == flac ? afm.getFlacFormat() : f == ogg ? afm.getOggFormat() : afm.getWavFormat();
            const int bits[] = { 16, 24, 32 };
            p.bitDepth = convert ? 24 : (f == ogg ? 16 : bits[jlimit (0, 2, bitsBox.getSelectedItemIndex())]);
            if (f == flac && p.bitDepth == 32) p.bitDepth = 24;
            const double rates[] = { 0, 44100, 48000, 88200, 96000 };
            auto rate = rates[jlimit (0, 4, rateBox.getSelectedItemIndex())];
            if (rate <= 0) rate = jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
            p.sampleRateForAudio = rate;
            p.time = j.range;
            const double tails[] = { 0, 1, 2, 4, 8 };
            p.endAllowance = te::TimeDuration::fromSeconds (tails[jlimit (0, 4, tailBox.getSelectedItemIndex())]);
            p.wrapRemainder = wrapT.getToggleState() && p.endAllowance.inSeconds() > 0;
            p.trimSilenceAtEnds = trimT.getToggleState();
            p.tracksToDo = j.tracks;
            p.usePlugins = true;
            p.useMasterPlugins = j.master && masterFxT.getToggleState();
            p.mustRenderInMono = chanBox.getSelectedItemIndex() == 1;
            p.canRenderInMono = p.mustRenderInMono;
            p.ditheringEnabled = ditherT.getToggleState() && p.bitDepth == 16;
            p.quality = f == ogg ? 8 : 0;
            switch (levelBox.getSelectedItemIndex())
            {
                case 1: p.shouldNormalise = true; p.normaliseToLevelDb = -0.1f; break;
                case 2: p.shouldNormalise = true; p.normaliseToLevelDb = -1.0f; break;
                case 3: case 4: case 5: case 6:
                {
                    const float lufs[] = { -14, -16, -9, -23 };
                    p.shouldNormaliseByLUFS = true; p.normaliseToLevelDb = lufs[levelBox.getSelectedItemIndex() - 3];
                    p.limitTruePeak = true; p.truePeakCeilingDb = -1.0f;
                    break;
                }
                default: break;
            }
            p.metadata.set ("bpm", String (edit.tempoSequence.getTempo (0)->getBpm()));
            if (status) status ("Rendering " + finalFile.getFileName() + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
            String err;
            auto out = RenderView::render (p, err);
            if (! out.existsAsFile())
            {
                lastError = err;
                if (err == "Render cancelled") break;
                continue;
            }
            if (convert)
            {
                ChildProcess cp;
                const char* kbps[] = { "320", "256", "192", "128" };
                auto q = kbps[jlimit (0, 3, qualityBox.getSelectedItemIndex())];
                StringArray args;
                if (f == mp3) args = { lameBinary().getFullPathName(), "--silent", "-b", q, renderFile.getFullPathName(), finalFile.getFullPathName() };
                else args = { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", "-b", String (String (q).getIntValue() * 1000), renderFile.getFullPathName(), finalFile.getFullPathName() };
                bool ok = args[0].isNotEmpty() && cp.start (args) && cp.waitForProcessToFinish (600000) && finalFile.existsAsFile();
                renderFile.deleteFile();
                if (! ok) { if (status) status ("Could not encode " + finalFile.getFileName() + (f == mp3 ? " (brew install lame)" : String())); continue; }
            }
            ++done;
            last = finalFile;
            if (addT.getToggleState() && ! convert) addToProject (finalFile, j.range.getStart(), j.trackName.isEmpty() ? String ("Bounce") : j.trackName + " (bounce)");
        }
        if (status) status (done > 0 ? "Rendered " + String (done) + " file(s) into " + folder.getFileName() : "Render failed: " + lastError);
        if (done < (int) js.size() && lastError.isNotEmpty() && lastError != "Render cancelled")
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, done > 0 ? "Some files were not rendered" : "Render failed",
                                              lastError + "\n\nDetails: " + Settings::appDataDir().getChildFile ("render.log").getFullPathName());
        if (done > 0 && revealT.getToggleState()) (done == 1 ? last : folder).revealToUser();
        if (done > 0) close();
    }

    void addToProject (const File& f, te::TimePosition at, const String& name)
    {
        auto& edit = project.getEdit();
        auto t = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (t == nullptr) return;
        t->setName (name);
        te::AudioFile af (edit.engine, f);
        t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { at, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);
    }
};
