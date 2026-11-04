#pragma once
#if defined (__APPLE__)
 #include <sys/xattr.h>
#endif
#include "Session.h"

//==============================================================================
// Owns the engine and the current Edit (project). Handles new/open/save,
// templates, backups and crash recovery.
class Project : public ChangeBroadcaster,
                private Timer,
                private te::RenderManager::Job::Listener
{
public:
    Project()
    {
        StartupLog::stage ("  engine made (audio device, plugin list, controllers)");
        engine.getPluginManager().createBuiltInType<MonitorPlugin>();
        engine.getPluginManager().createBuiltInType<TransientPlugin>();
        auto& dm = engine.getDeviceManager();
        dm.deviceManager.addChangeListener (&deviceListener);
        StartupLog::stage ("  audio device: " + (dm.deviceManager.getCurrentAudioDevice() != nullptr ? dm.deviceManager.getCurrentAudioDevice()->getName() : String ("none"))
                           + ", " + String (engine.getPluginManager().knownPluginList.getNumTypes()) + " plugins known");
        enableAllMidiInputs();
        StartupLog::stage ("  MIDI inputs on");

        lockFile.create();
        startTimer (30 * 1000);   // backup tick (checks interval)
    }

    ~Project() override
    {
        stopTimer();
        waitForWrites();        // a save or backup still being written finishes first
        *aliveFlag = false;
        cancelQuickLook (false);
        soloSends = nullptr;
        engine.getDeviceManager().deviceManager.removeChangeListener (&deviceListener);
        if (edit != nullptr)
        {
            edit->getTransport().stop (false, true);
            engine.getExternalControllerManager().detachFromEdit (edit.get());
        }
        if (selection) engine.getExternalControllerManager().detachFromSelectionManager (selection.get());
        selection = nullptr;
        patterns = nullptr;
        selectedTrack = nullptr;   // must let go of the track before the edit goes (else its clips outlive the edit)
        lockFile.deleteFile();     // a clean quit: never offer recovery for it next time
        MaxUIBehaviour::focusedEdit = nullptr;
        edit = nullptr;     // clean exit
    }

    std::atomic<int> writesPending { 0 };
    std::shared_ptr<bool> aliveFlag = std::make_shared<bool> (true);
    ThreadPool writer { ThreadPoolOptions{}.withThreadName ("Project writer").withNumberOfThreads (1) };

    te::Engine engine { "Max Studio", std::make_unique<MaxUIBehaviour>(), std::make_unique<MaxEngineBehaviour>() };

    te::Edit& getEdit()                     { return *edit; }
    bool hasEdit() const                    { return edit != nullptr; }
    // the MIDI input a control surface (FaderPort) is on: it must not play notes on the instrument
    static String& surfacePort()            { static String s; return s; }
    te::Edit* getEditPtr()                  { return edit.get(); }
    te::SelectionManager& getSelection()    { return *selection; }
    PatternModel& getPatterns()             { return *patterns; }
    File getFile() const                    { return file; }
    bool hasFile() const                    { return file != File(); }

    String getTitle() const
    {
        return hasFile() ? file.getFileNameWithoutExtension() : String ("Untitled");
    }

    //==============================================================================
    // Selected track (null == master)
    te::Track::Ptr selectedTrack;
    bool masterSelected = false;
    ChangeBroadcaster selectionChanged;

    void selectTrack (te::Track* t)
    {
        selectedTrack = t;
        masterSelected = (t == nullptr);
        // MIDI follows the selection: the selected instrument track plays from the keyboard
        if (auto at = dynamic_cast<te::AudioTrack*> (t))
            if (TrackHelpers::findInstrument (at) != nullptr && midiTarget != at->itemID)
                routeMidiTo (at);
        selectionChanged.sendChangeMessage();
    }

    te::AudioTrack* selectedAudioTrack() { return dynamic_cast<te::AudioTrack*> (selectedTrack.get()); }

    // clicking the master strip: Quick FX, Alt+number etc. then work on the master
    // (the left panel keeps showing the last track)
    void selectMaster()
    {
        masterSelected = true;
        selectionChanged.sendChangeMessage();
    }

    //==============================================================================
    // Edits are made without proxy files: stretched / pitched / Melodyne clips are processed
    // live, so editing a clip (fade, cut, tempo) never silences playback or redraws a render.
    static constexpr auto liveRole = (te::Edit::EditRole) te::Edit::proxiesDisabled;

    std::unique_ptr<te::Edit> makeEdit (const ValueTree& state, const File& f)
    {
        if (! state.isValid()) return {};
        auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);
        if (! id.isValid()) id = te::ProjectItemID::createNewID (te::ProjectID {});
        return te::Edit::createEdit (te::Edit::Options { engine, state, id, liveRole, nullptr,
                                                          te::Edit::getDefaultNumUndoLevels(), [f] { return f; }, {} });
    }

    std::unique_ptr<te::Edit> loadLive (const File& f)
    {
        waitForWrites();     // a file just saved in the background is complete before it is read
        return makeEdit (te::loadEditFromFile (engine, f, te::ProjectItemID {}), f);
    }

    void newProject (bool withDefaultContent = true)
    {
        auto tmp = engine.getTemporaryFileManager().getTempDirectory().getChildFile ("untitled.maxs");
        if (! tmp.existsAsFile()) tmp.create();   // relative audio paths are made from an existing file, else they resolve one folder off
        {
            auto id = te::ProjectItemID::createNewID (te::ProjectID {});
            setEdit (te::Edit::createEdit (te::Edit::Options { engine, te::loadEditFromFile (engine, File(), id), id, liveRole, nullptr,
                                                               te::Edit::getDefaultNumUndoLevels(), [tmp] { return tmp; }, {} }), {});
        }
        {
            // the defaults for new projects (Settings > General)
            auto& ts = edit->tempoSequence;
            if (auto* t = ts.getTempo (0)) t->setBpm (Prefs::number ("new.tempo"));
            const int sigs[][2] = { { 4, 4 }, { 3, 4 }, { 6, 8 }, { 2, 4 }, { 5, 4 }, { 7, 8 }, { 12, 8 } };
            auto& sig = sigs[jlimit (0, 6, Prefs::choice ("new.timeSig"))];
            if (auto* ss = ts.getTimeSig (0)) { ss->numerator = sig[0]; ss->denominator = sig[1]; }
            edit->clickTrackGain = (float) (Prefs::number ("metronome.volume") / 100.0);
            if (auto k = Prefs::choice ("new.key"); k > 0)                      // 0 = not set; 1.. = C, C#... then Cm, C#m...
            {
                const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
                edit->state.setProperty ("maxKey", String (names[(k - 1) % 12]) + (k > 12 ? "m" : ""), nullptr);
            }
            edit->clickTrackEmphasiseBars = Prefs::flag ("metronome.accent");
        }
        if (withDefaultContent)
            buildDefaultProject();
        else
            for (auto t : te::getAudioTracks (*edit)) { t->setName ("Audio 1"); t->setColour (TrackPalette::forNewTrack ({}, 0)); }
        edit->getUndoManager().clearUndoHistory();
        {
            auto tracks = te::getAudioTracks (*edit);
            selectTrack (tracks.isEmpty() ? nullptr : tracks.getFirst());
        }
        sendChangeMessage();
        markSaved();
    }

    bool openProject (const File& f)
    {
        if (! f.existsAsFile()) return false;

        StartupLog::stage ("open " + f.getFileName() + ": reading + plugins");
        auto newEdit = loadLive (f);
        if (newEdit == nullptr) return false;
        StartupLog::stage ("edit loaded (" + String (te::getAudioTracks (*newEdit).size()) + " tracks), building the views");
        setEdit (std::move (newEdit), f);
        StartupLog::stage ("views built");
        addRecent (f);
        markSaved();
        return true;
    }

    //==============================================================================
    // Safe mode: opens a project with every third-party plugin taken out (kept in the
    // track's state), for when a plugin crashes the app. Bring them back one track at a
    // time or all together with restoreSafeModePlugins().
    static inline const Identifier safeID { "maxSafePlugins" };

    static int stripExternalPlugins (ValueTree v)
    {
        int n = 0;
        for (int i = v.getNumChildren(); --i >= 0;)
        {
            auto c = v.getChild (i);
            if (c.hasType (te::IDs::PLUGIN) && c[te::IDs::type].toString() == te::ExternalPlugin::xmlTypeName)
            {
                // the owner (track, rack, master list) keeps it with its slot
                auto saved = c.createCopy();
                saved.setProperty ("maxSafeIndex", i, nullptr);
                auto store = v.getOrCreateChildWithName (safeID, nullptr);
                v.removeChild (c, nullptr);
                store.addChild (saved, 0, nullptr);
                ++n;
            }
            else n += stripExternalPlugins (c);
        }
        return n;
    }

    int openProjectSafe (const File& f, const File& keepAs)
    {
        if (! f.existsAsFile()) return -1;
        auto state = te::loadEditFromFile (engine, f, te::ProjectItemID{});
        if (! state.isValid()) return -1;
        auto removed = stripExternalPlugins (state);
        auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);
        if (! id.isValid()) id = te::ProjectItemID::createNewID (te::ProjectID{});
        auto newEdit = te::Edit::createEdit (te::Edit::Options { engine, state, id, liveRole, nullptr,
                                                                  te::Edit::getDefaultNumUndoLevels(), [f] { return f; }, {} });
        if (newEdit == nullptr) return -1;
        setEdit (std::move (newEdit), keepAs);
        edit->markAsChanged();
        sendChangeMessage();
        return removed;
    }

    int countSafeModePlugins() const
    {
        int n = 0;
        std::function<void (const ValueTree&)> walk = [&] (const ValueTree& v)
        {
            for (auto c : v)
                if (c.hasType (safeID)) n += c.getNumChildren();
                else walk (c);
        };
        if (edit) walk (edit->state);
        return n;
    }

    // puts the plugins back where they were (they may crash again)
    int restoreSafeModePlugins()
    {
        if (! edit) return 0;
        int n = 0;
        Array<ValueTree> stores;
        std::function<void (const ValueTree&)> walk = [&] (const ValueTree& v)
        {
            for (auto c : v)
                if (c.hasType (safeID)) stores.add (c);
                else walk (c);
        };
        walk (edit->state);
        auto& um = edit->getUndoManager();
        um.beginNewTransaction ("Restore plugins");
        for (auto store : stores)
        {
            auto parent = store.getParent();
            Array<ValueTree> items;
            for (auto c : store) items.add (c.createCopy());
            std::sort (items.begin(), items.end(), [] (const ValueTree& a, const ValueTree& b)
                       { return (int) a["maxSafeIndex"] < (int) b["maxSafeIndex"]; });
            parent.removeChild (store, nullptr);
            for (auto item : items)
            {
                auto index = jmin ((int) item["maxSafeIndex"], parent.getNumChildren());
                item.removeProperty ("maxSafeIndex", nullptr);
                parent.addChild (item, index, &um);
                ++n;
            }
        }
        return n;
    }

    // opens a backup but keeps the project's own file name, so ⌘S saves over the project (not into Backups)
    bool restoreBackup (const File& backup)
    {
        auto original = file;
        auto newEdit = loadLive (backup);
        if (newEdit == nullptr) return false;
        setEdit (std::move (newEdit), original);
        edit->markAsChanged();
        sendChangeMessage();
        return true;
    }

    //==============================================================================
    // Background writing: the state is flushed and copied on the message thread (fast), turned into XML and
    // written on one writer thread (the slow part). Writes happen in order. Quitting and opening wait for them.
    bool writeInBackground (const File& f, bool markAsSaved, std::function<void (bool)> done = {})
    {
        if (edit == nullptr) return false;
        const auto t0 = Time::getMillisecondCounterHiRes();
        edit->flushState();
        auto copy = edit->state.createCopy();
        if (markAsSaved) markSaved();
        lastMessageThreadSaveMs = Time::getMillisecondCounterHiRes() - t0;
        ++writesPending;
        auto alive = aliveFlag;
        writer.addJob ([copy, f, done, alive, this]
        {
            bool ok = false;
            if (auto xml = copy.createXml()) ok = xml->writeTo (f);
            --writesPending;
            if (done) MessageManager::callAsync ([done, ok, alive] { if (*alive) done (ok); });
        });
        return true;
    }

    void waitForWrites (int timeoutMs = 20000)
    {
        auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;
        while (writesPending.load() > 0 && Time::getMillisecondCounter() < end) Thread::sleep (2);
    }

    double lastMessageThreadSaveMs = 0;   // (self-test: how long a save holds the screen)

    // the old way, all on the message thread (save as / templates; and the self-test compares)
    bool writeNow (const File& f, bool markAsSaved) { return writeTo (f, markAsSaved); }

    // ⌘S: the project's state is copied right away (and marked saved), the file is written on a background
    // thread, so a big project doesn't stop the screen or the playback. Quick Look follows once the file is there.
    bool save()
    {
        if (! hasFile()) return false;
        auto target = file;
        return writeInBackground (target, true, [this, target] (bool ok)
        {
            if (ok) { if (target == file) queueQuickLook (target); }
            else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save failed",
                                                   "The project could not be written to\n" + target.getFullPathName() + "\n\nCheck the drive, then save again (or Save As).");
        });
    }

    //==============================================================================
    // Finder Quick Look (Space on a project, like Logic): a short mix of the song and a picture of the arrangement
    // are kept with the project file (in its extended attributes, so the project itself stays the same file);
    // Max Studio's Quick Look extension shows the picture and plays the sound. Thumbnails in Finder use the picture.
    static constexpr const char* qlAudioAttr = "uz.max.maxstudio.preview-audio";
    static constexpr const char* qlImageAttr = "uz.max.maxstudio.preview-image";
    std::function<Image()> snapshotForPreview;              // set by the main window: the arrangement as it looks
    MemoryBlock lastPreviewAudio, lastPreviewImage;          // kept to put back when a save can't make a new one

    static bool setAttr (const File& f, const char* name, const MemoryBlock& data)
    {
       #if JUCE_MAC
        return data.getSize() > 0 && ::setxattr (f.getFullPathName().toRawUTF8(), name, data.getData(), data.getSize(), 0, 0) == 0;
       #else
        ignoreUnused (f, name, data); return false;
       #endif
    }
    static MemoryBlock getAttr (const File& f, const char* name)
    {
        MemoryBlock mb;
       #if JUCE_MAC
        auto n = ::getxattr (f.getFullPathName().toRawUTF8(), name, nullptr, 0, 0, 0);
        if (n > 0) { mb.setSize ((size_t) n); if (::getxattr (f.getFullPathName().toRawUTF8(), name, mb.getData(), (size_t) n, 0, 0) != n) mb.reset(); }
       #else
        ignoreUnused (f, name);
       #endif
        return mb;
    }

    // the mix (up to 30 s from the start, mono 32 kHz FLAC: small) and the picture (PNG); false = nothing made
    bool makeQuickLookData (MemoryBlock& audio, MemoryBlock& image)
    {
        if (edit == nullptr) return false;
        if (snapshotForPreview)
            if (auto img = snapshotForPreview(); img.isValid())
            {
                MemoryOutputStream o (image, false);
                PNGImageFormat png; png.writeImageToStream (img, o);
            }
        auto len = edit->getLength().inSeconds();
        if (len < 0.5 || edit->getTransport().isPlaying() || edit->getTransport().isRecording()) return image.getSize() > 0;
        auto tmp = engine.getTemporaryFileManager().getTempFile ("quicklook-preview.flac");
        tmp.deleteFile();
        te::Renderer::Parameters p (*edit);
        p.destFile = tmp;
        p.audioFormat = engine.getAudioFileFormatManager().getFlacFormat();
        p.bitDepth = 16;
        p.sampleRateForAudio = 32000.0;
        p.mustRenderInMono = true;
        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (jmin (30.0, len)) };
        p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        if (te::Renderer::renderToFile ("Quick Look preview", p).existsAsFile()) tmp.loadFileAsData (audio);
        tmp.deleteFile();
        return audio.getSize() > 0 || image.getSize() > 0;
    }

    void writeQuickLook (const File& f)
    {
        if (! Prefs::flag ("project.quicklook")) return;
        MemoryBlock audio, image;
        makeQuickLookData (audio, image);
        if (audio.getSize() > 0) lastPreviewAudio = audio; else audio = lastPreviewAudio;     // (while playing: the last one)
        if (image.getSize() > 0) lastPreviewImage = image; else image = lastPreviewImage;
        setAttr (f, qlAudioAttr, audio);
        setAttr (f, qlImageAttr, image);
    }

    //==============================================================================
    // Quick Look in the background: ⌘S writes the project at once; the preview (picture + 30 s of the mix) is made
    // a moment later while nothing plays, the mix on a render thread. Play / record cancels it (it is made again
    // after the next save). It never marks the project as changed.
    struct QLTimer : Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } } qlTimer;
    File qlTarget, qlTmp;
    bool qlPending = false;
    double qlQueuedAt = 0;
    te::RenderManager::Job::Ptr qlJob;

    bool quickLookBusy() const { return qlJob != nullptr; }

    void queueQuickLook (const File& f)
    {
        if (! Prefs::flag ("project.quicklook") || (Settings::isTestRun() && SystemStats::getEnvironmentVariable ("MAXSTUDIO_QLTEST", {}).isEmpty())) return;
        cancelQuickLook (false);
        qlTarget = f;
        qlPending = true;
        qlQueuedAt = Time::getMillisecondCounterHiRes();
        qlTimer.f = [this] { quickLookTick(); };
        qlTimer.startTimer (250);
    }

    void quickLookTick()
    {
        if (! qlPending || edit == nullptr) { qlTimer.stopTimer(); return; }
        auto& tr = edit->getTransport();
        if (tr.isPlaying() || tr.isRecording() || Time::getMillisecondCounterHiRes() - qlQueuedAt < 700.0) return;
        if (Component::isMouseButtonDownAnywhere()) return;
        qlTimer.stopTimer();
        qlPending = false;
        startQuickLook();
    }

    void startQuickLook()
    {
        const bool wasClean = ! edit->hasChangedSinceSaved();
        // the picture (quick, here)
        MemoryBlock image;
        if (snapshotForPreview)
            if (auto img = snapshotForPreview(); img.isValid())
            {
                MemoryOutputStream o (image, false);
                PNGImageFormat png; png.writeImageToStream (img, o);
            }
        if (wasClean) edit->resetChangedStatus();              // (fitting the picture touched the view, nothing else)
        if (image.getSize() > 0) lastPreviewImage = image;
        setAttr (qlTarget, qlImageAttr, lastPreviewImage);
        if (lastPreviewAudio.getSize() > 0) setAttr (qlTarget, qlAudioAttr, lastPreviewAudio);

        // the mix, on a render thread
        auto len = edit->getLength().inSeconds();
        if (len < 0.5) return;
        qlTmp = engine.getTemporaryFileManager().getTempFile ("quicklook-" + String (Random::getSystemRandom().nextInt (1 << 30)) + ".flac");
        te::Renderer::Parameters p (*edit);
        p.destFile = qlTmp;
        p.audioFormat = engine.getAudioFileFormatManager().getFlacFormat();
        p.bitDepth = 16;
        p.sampleRateForAudio = 32000.0;
        p.blockSizeForAudio = 1024;
        p.mustRenderInMono = true;
        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (jmin (30.0, len)) };
        p.tracksToDo = te::toBitSet (te::getAllTracks (*edit));
        p.usePlugins = true;
        p.useMasterPlugins = true;
        qlJob = te::EditRenderJob::getOrCreateRenderJob (engine, p, false, false, false);
        if (qlJob != nullptr) qlJob->addListener (this);
    }

    void jobFinished (te::RenderManager::Job& j, bool ok) override
    {
        if (qlJob == nullptr || &j != qlJob.get()) return;
        qlJob->removeListener (this);
        qlJob = nullptr;
        if (ok && qlTmp.existsAsFile())
        {
            MemoryBlock audio;
            qlTmp.loadFileAsData (audio);
            if (audio.getSize() > 0) { lastPreviewAudio = audio; setAttr (qlTarget, qlAudioAttr, audio); }
        }
        qlTmp.deleteFile();
        if (edit != nullptr && edit->shouldPlay()) edit->getTransport().ensureContextAllocated();   // (the render took it)
    }

    // play / record / closing: stop making the preview (it is made again after the next save)
    void cancelQuickLook (bool makeAgainLater = true)
    {
        if (qlJob != nullptr)
        {
            qlJob->removeListener (this);
            qlJob->cancelJob();
            qlJob = nullptr;
            qlTmp.deleteFile();
            if (makeAgainLater && qlTarget.existsAsFile()) qlPending = false;
        }
        if (! makeAgainLater) { qlPending = false; qlTimer.stopTimer(); }
        if (edit != nullptr && edit->shouldPlay() && ! edit->isRendering()) edit->getTransport().ensureContextAllocated();
    }

    bool saveAs (const File& f)
    {
        auto target = f.withFileExtension ("maxs");
        target.getParentDirectory().createDirectory();
        if (! writeTo (target, true)) return false;
        file = target;
        queueQuickLook (file);
        addRecent (file);
        sendChangeMessage();
        return true;
    }

    // ⌘↵ : save a new numbered version next to the current file
    bool saveNewVersion()
    {
        if (! hasFile()) return false;
        auto name = file.getFileNameWithoutExtension();
        int n = 1;
        auto base = name;
        auto m = name.fromLastOccurrenceOf ("-v", false, false);
        if (m.containsOnly ("0123456789") && m.isNotEmpty())
        {
            n = m.getIntValue();
            base = name.upToLastOccurrenceOf ("-v", false, false);
        }
        File f;
        do { f = file.getSiblingFile (base + "-v" + String (++n).paddedLeft ('0', 2) + ".maxs"); } while (f.exists());
        return saveAs (f);
    }

    bool saveAsTemplate (const String& name)
    {
        auto f = Settings::templatesDir().getChildFile (File::createLegalFileName (name) + ".maxs");
        return writeTo (f, false);
    }

    bool newFromTemplate (const File& tmpl)
    {
        auto newEdit = loadLive (tmpl);
        if (newEdit == nullptr) return false;
        setEdit (std::move (newEdit), {});
        markSaved();
        return true;
    }

    bool hasChanged() const
    {
        return edit != nullptr && edit->hasChangedSinceSaved();
    }

    StringArray getRecent() const
    {
        StringArray a; a.addTokens (Settings::get().getValue ("recent"), "\n", {}); a.removeEmptyStrings();
        return a;
    }

    //==============================================================================
    // Backups
    int backupMinutes() const           { return Settings::get().getIntValue ("backupMinutes", 5); }
    void setBackupMinutes (int m)       { Settings::get().setValue ("backupMinutes", m); }

    File backupDirForProject() const
    {
        if (hasFile()) { auto d = file.getParentDirectory().getChildFile ("Backups"); d.createDirectory(); return d; }
        return Settings::unsavedBackupDir();
    }

    void backupNow()
    {
        if (edit == nullptr) return;
        auto stamp = Time::getCurrentTime().formatted ("%d.%m.%Y_%H-%M-%S");
        auto f = backupDirForProject().getChildFile (getTitle() + "_" + stamp + ".maxs");
        writeInBackground (f, false);
        writeInBackground (recoveryFile(), false);
        pruneBackups (backupDirForProject(), jlimit (1, 500, Settings::get().getIntValue ("backups.keep", 50)));
    }

    // Recovery: a lock file that survives only when the app crashed
    File recoveryFile() const           { return Settings::appDataDir().getChildFile ("recovery.maxs"); }
    bool crashedLastTime() const        { return previousSessionCrashed; }

    //==============================================================================
    // Audio / MIDI devices: everything plug-and-play
    void enableAllMidiInputs()
    {
        auto& dm = engine.getDeviceManager();
        for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
            if (auto mi = dm.getMidiInDevice (i))
            {
                mi->setEnabled (true);
                mi->setMonitorMode (te::InputDevice::MonitorMode::on);   // keyboard is always heard on the selected instrument
            }
    }

    // Route all MIDI inputs to the given track (so playing the keyboard plays the selected instrument)
    void routeMidiTo (te::AudioTrack* t)
    {
        if (edit == nullptr || t == nullptr) return;
        midiTarget = t->itemID;
        edit->getTransport().ensureContextAllocated();
        for (auto instance : edit->getAllInputDevices())
        {
            if (instance->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice)
            {
                if (surfacePort().isNotEmpty() && instance->getInputDevice().getName() == surfacePort())
                {
                    for (auto id : instance->getTargets()) [[maybe_unused]] auto r = instance->removeTarget (id, &edit->getUndoManager());
                    continue;
                }
                [[maybe_unused]] auto res = instance->setTarget (t->itemID, true, &edit->getUndoManager(), 0);
            }
        }
        edit->restartPlayback();
    }

    std::function<void (const String&)> onDevicesChanged;
    // called synchronously before the current Edit is destroyed: every view must drop
    // its track / clip / plugin / parameter references, or they would dangle (crash)
    std::function<void()> onEditAboutToChange;
    te::EditItemID midiTarget;

private:
    std::unique_ptr<te::Edit> edit;
    std::unique_ptr<te::SelectionManager> selection;
    std::unique_ptr<PatternModel> patterns;
    File file;
    Time lastBackup = Time::getCurrentTime();
    File lockFile { Settings::appDataDir().getChildFile ("session.lock") };
    bool previousSessionCrashed = Settings::appDataDir().getChildFile ("session.lock").existsAsFile();

    struct DeviceListener : public ChangeListener
    {
        DeviceListener (Project& p) : owner (p) {}
        void changeListenerCallback (ChangeBroadcaster*) override
        {
            owner.enableAllMidiInputs();
            if (owner.edit != nullptr)
                if (auto t = owner.selectedAudioTrack()) { owner.midiTarget = {}; owner.selectTrack (t); }
            if (owner.onDevicesChanged)
            {
                auto& dm = owner.engine.getDeviceManager().deviceManager;
                owner.onDevicesChanged (dm.getCurrentAudioDevice() != nullptr ? dm.getCurrentAudioDevice()->getName() : String());
            }
        }
        Project& owner;
    } deviceListener { *this };

    void setEdit (std::unique_ptr<te::Edit> newEdit, const File& f)
    {
        if (edit != nullptr)
        {
            edit->getTransport().stop (false, true);
            cancelQuickLook (false);
            if (onEditAboutToChange) onEditAboutToChange();
            engine.getExternalControllerManager().detachFromEdit (edit.get());
            if (selection) engine.getExternalControllerManager().detachFromSelectionManager (selection.get());
        }

        soloSends = nullptr;
        autoFades = nullptr;
        selectedTrack = nullptr;
        midiTarget = {};
        patterns = nullptr;
        selection = nullptr;
        MaxUIBehaviour::focusedEdit = nullptr;
        edit = std::move (newEdit);
        MaxUIBehaviour::focusedEdit = edit.get();
        Prefs::S().setProjectState (edit->state);         // this project's own settings (pan law, metronome...)
        file = f;
        selection = std::make_unique<te::SelectionManager> (engine);
        selection->editViewID = 1;
        patterns = std::make_unique<PatternModel> (*edit);

        // master metering / monitoring utility always sits at the very end of the master chain
        {
            auto& ml = edit->getMasterPluginList();
            if (ml.findFirstPluginOfType<MonitorPlugin>() == nullptr)
                if (auto mp = edit->getPluginCache().createNewPlugin (MonitorPlugin::xmlTypeName, {}))
                    ml.insertPlugin (mp, -1, nullptr);
        }
        TrackHelpers::fixReturnOrder (*edit);     // bus effects after the bus's return
        LoudnessMeter::get().reset();
        engine.getExternalControllerManager().setCurrentEdit (edit.get(), selection.get());   // FaderPort / MCU follow this project
        edit->playInStopEnabled = true;
        edit->getTransport().ensureContextAllocated();
        soloSends = std::make_unique<SoloSends> (*edit);
        autoFades = std::make_unique<AutoFades> (*edit);

        // make every track hear the inputs it is armed to
        sendChangeMessage();

        auto tracks = te::getAudioTracks (*edit);
        selectTrack (tracks.isEmpty() ? nullptr : tracks.getFirst());
    }

    //==============================================================================
    // Click-free edits: an audio clip that appears (dropped, recorded, cut, pasted, glued) with hard edges gets a
    // 5 ms fade in and out, so its start / end never clicks. Clips made by undo / redo, or that already have
    // fades, are left as they are. Settings > Editing > "Short fades on new audio clips".
    struct AutoFades : private ValueTree::Listener
    {
        explicit AutoFades (te::Edit& e) : edit (e) { edit.state.addListener (this); }
        ~AutoFades() override { edit.state.removeListener (this); masterReference.clear(); }

        te::Edit& edit;
        WeakReference<AutoFades>::Master masterReference;
        friend class WeakReference<AutoFades>;

        void valueTreeChildAdded (ValueTree&, ValueTree& c) override
        {
            if (! c.hasType (te::IDs::AUDIOCLIP) || ! Prefs::flag ("edit.autoFades")) return;
            if (edit.getUndoManager().isPerformingUndoRedo() || edit.isLoading()) return;
            // after the clip has its final state (a split / paste sets its properties after adding it)
            WeakReference<AutoFades> self (this);
            ValueTree clip (c);
            MessageManager::callAsync ([self, clip]
            {
                if (self == nullptr || ! clip.getParent().isValid()) return;
                for (auto id : { te::IDs::fadeIn, te::IDs::fadeOut })
                    if ((double) clip.getProperty (id, 0.0) <= 0.0)
                        const_cast<ValueTree&> (clip).setProperty (id, 0.005, nullptr);
            });
        }
    };
    std::unique_ptr<AutoFades> autoFades;

    //==============================================================================
    // Solo takes its sends along (as in Logic): a soloed track's sends keep sounding - the buses they go to (and the
    // folders those sit in) are solo-safe while it is soloed. Marked "maxAutoIsolate" so only our own are undone.
    struct SoloSends : private ValueTree::Listener, private AsyncUpdater
    {
        explicit SoloSends (te::Edit& e) : edit (e) { edit.state.addListener (this); triggerAsyncUpdate(); }
        ~SoloSends() override { edit.state.removeListener (this); }

        te::Edit& edit;
        static inline const Identifier autoID { "maxAutoIsolate" };

        void valueTreePropertyChanged (ValueTree&, const Identifier& i) override
        {
            if (i == te::IDs::solo || i == te::IDs::busNum || i == te::IDs::enabled) triggerAsyncUpdate();
        }
        void valueTreeChildAdded (ValueTree&, ValueTree&) override { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { triggerAsyncUpdate(); }

        static void setIsolate (te::Track& t, bool on)
        {
            const bool mine = t.state.getProperty (autoID);
            if (on && ! t.isSoloIsolate (false)) { t.state.setProperty (te::IDs::soloIsolate, true, nullptr); t.state.setProperty (autoID, true, nullptr); }
            else if (! on && mine) { t.state.setProperty (te::IDs::soloIsolate, false, nullptr); t.state.removeProperty (autoID, nullptr); }
        }

        void handleAsyncUpdate() override
        {
            auto tracks = te::getAudioTracks (edit);
            std::set<te::Track*> keep;
            bool any = false;
            for (auto* t : te::getAllTracks (edit)) if (t->isSolo (false)) any = true;
            if (any)
            {
                std::set<int> buses;
                auto addSendsOf = [&buses] (te::Track& t)
                {
                    for (auto* p : t.pluginList)
                        if (auto s = dynamic_cast<te::AuxSendPlugin*> (p); s != nullptr && s->isEnabled()) buses.insert (s->getBusNumber());
                };
                for (auto* t : tracks) if (t->isSolo (true)) addSendsOf (*t);
                // follow bus -> bus chains too (a reverb bus sending to another bus)
                for (bool grew = true; grew;)
                {
                    grew = false;
                    for (auto* t : tracks)
                    {
                        if (keep.count (t) > 0 || t->isSolo (true)) continue;
                        for (auto* p : t->pluginList)
                            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && buses.count (r->busNumber.get()) > 0)
                            {
                                keep.insert (t);
                                for (auto f = t->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack()) keep.insert (f);
                                addSendsOf (*t);
                                grew = true;
                                break;
                            }
                    }
                }
            }
            for (auto* t : te::getAllTracks (edit))
                if (dynamic_cast<te::AudioTrack*> (t) != nullptr || dynamic_cast<te::FolderTrack*> (t) != nullptr)
                    setIsolate (*t, keep.count (t) > 0);
        }
    };
    std::unique_ptr<SoloSends> soloSends;

    bool writeTo (const File& f, bool markAsSaved)
    {
        if (edit == nullptr) return false;
        edit->flushState();
        te::EditFileOperations ops (*edit);
        auto ok = ops.writeToFile (f, false);
        if (ok && markAsSaved) markSaved();
        return ok;
    }


    void markSaved()
    {
        if (edit != nullptr) edit->resetChangedStatus();
        sendChangeMessage();
    }

    void addRecent (const File& f)
    {
        auto a = getRecent();
        a.removeString (f.getFullPathName());
        a.insert (0, f.getFullPathName());
        while (a.size() > jmax (0, Prefs::choice ("recent.count"))) a.remove (a.size() - 1);
        Settings::get().setValue ("recent", a.joinIntoString ("\n"));
        Settings::get().saveIfNeeded();
    }

    static void pruneBackups (const File& dir, int keep)
    {
        auto files = dir.findChildFiles (File::findFiles, false, "*.maxs");
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = keep; i < files.size(); ++i)
            files.getReference (i).deleteFile();
    }

    void timerCallback() override
    {
        if (edit == nullptr) return;
        if (Time::getCurrentTime() - lastBackup >= RelativeTime::minutes (backupMinutes()))
        {
            lastBackup = Time::getCurrentTime();
            if (edit->hasChangedSinceSaved())
                backupNow();
        }
        else
        {
            // keep the crash-recovery copy fresh
            if (edit->hasChangedSinceSaved())
                writeInBackground (recoveryFile(), false);
        }
    }

    //==============================================================================
    void buildDefaultProject()
    {
        auto& e = *edit;
        for (auto t : te::getAudioTracks (e)) e.deleteTrack (t);
        if (Prefs::S().isDefault ("new.tempo")) e.tempoSequence.getTempo (0)->setBpm (140.0);     // the demo groove (unless a default tempo is set)
        auto& pm = *patterns;

        // Drums folder (acts as drum bus)
        auto drums = e.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr, true);
        drums->setName ("Drums");
        drums->setColour (TrackPalette::forFolder (TrackPalette::forCategory ("drums")));
        drums->state.setProperty (IDs::maxRole, "drumFolder", nullptr);

        auto kit = Factory::defaultKit();
        te::Track* prev = nullptr;
        for (auto& k : kit)
        {
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint (drums.get(), prev), nullptr);
            prev = t.get();
            t->setName (k.name);
            t->setColour (TrackPalette::forCategory (TrackPalette::categoryOf (k.name)));
            t->state.setProperty (IDs::maxRole, "rackChannel", nullptr);
            auto sampleFile = Factory::writeSample (k.res, k.file);
            setRackSample (*t, sampleFile);
        }

        auto beatA = pm.addPattern ("Beat A", 32);
        auto chans = pm.getChannelTracks();
        for (int i = 0; i < chans.size() && i < (int) kit.size(); ++i)
            pm.setPatternString (beatA, chans[i]->itemID, kit[i].defaultSteps, 110);

        auto barLen = e.tempoSequence.toTime (te::BeatPosition::fromBeats (8.0));
        pm.placePattern (beatA, te::TimePosition());
        pm.placePattern (beatA, barLen);
        pm.select (beatA[IDs::patternId].toString());

        // 808 instrument track
        auto bass = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        bass->setName ("808");
        bass->setColour (TrackPalette::forCategory ("bass"));
        bass->state.setProperty (IDs::trackIcon, "bass", nullptr);
        if (auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get()))
        {
            bass->pluginList.insertPlugin (*s, 0, nullptr);
            s->addSound (Factory::writeSample ("Bass808_wav", "808.wav").getFullPathName(), "808", 0.0, 0.0, 1.0f);
            s->setSoundParams (0, 29, 0, 127);
        }

        // Synth track
        auto synth = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        synth->setName ("Synth");
        synth->setColour (TrackPalette::forCategory ("synth"));
        if (auto p = e.getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
            synth->pluginList.insertPlugin (p, 0, nullptr);

        // a starter chord progression (Cm - Ab - Eb - Bb), editable in the piano roll (F7)
        {
            auto& ts = e.tempoSequence;
            auto clipRange = te::TimeRange (ts.toTime (tracktion::core::BeatPosition::fromBeats (0.0)),
                                            ts.toTime (tracktion::core::BeatPosition::fromBeats (16.0)));
            if (auto mc = synth->insertMIDIClip (clipRange, nullptr))
            {
                mc->setName ("Chords");
                const int chords[4][3] = { { 60, 63, 67 }, { 56, 60, 63 }, { 63, 67, 70 }, { 58, 62, 65 } };
                for (int c = 0; c < 4; ++c)
                    for (auto n : chords[c])
                        mc->getSequence().addNote (n, tracktion::core::BeatPosition::fromBeats (c * 4.0),
                                                   tracktion::core::BeatDuration::fromBeats (3.5), 92, 0, nullptr);
            }
        }

        // Audio tracks for vocals
        for (auto n : { "Vocals", "Vocal Ad-libs" })
        {
            auto v = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            v->setName (n);
            v->setColour (TrackPalette::forCategory (TrackPalette::categoryOf (v->getName())));
            v->state.setProperty (IDs::trackIcon, "vocal", nullptr);
        }

        // Reverb + delay buses fed by sends
        makeBus ("Reverb Bus", 0, te::ReverbPlugin::xmlTypeName, TrackPalette::named ("Slate"));
        makeBus ("Delay Bus",  1, te::DelayPlugin::xmlTypeName,  TrackPalette::named ("Slate"));

        auto& tr = e.getTransport();
        tr.setLoopRange ({ te::TimePosition(), e.tempoSequence.toTime (te::BeatPosition::fromBeats (16.0)) });
        tr.looping = true;
    }

public:
    te::AudioTrack* makeBus (const String& name, int busNum, const String& fxType, Colour c)
    {
        auto& e = *edit;
        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        t->setName (name);
        t->setColour (c);
        t->state.setProperty (IDs::maxRole, "bus", nullptr);
        e.setAuxBusName (busNum, name);
        if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (e.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
        {
            ret->busNumber = busNum;
            t->pluginList.insertPlugin (*ret, 0, nullptr);
        }
        if (fxType.isNotEmpty())
            if (auto fx = e.getPluginCache().createNewPlugin (fxType, {}))
                TrackHelpers::insertAtSlot (e, t.get(), fx, 1);
        return t.get();
    }

    void setRackSample (te::AudioTrack& t, const File& sampleFile)
    {
        auto& e = *edit;
        auto sampler = t.pluginList.findFirstPluginOfType<te::SamplerPlugin>();
        if (sampler == nullptr)
        {
            if (auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get()))
            {
                t.pluginList.insertPlugin (*s, 0, nullptr);
                sampler = s;
            }
        }
        if (sampler == nullptr) return;

        if (sampler->getNumSounds() == 0)
        {
            sampler->addSound (sampleFile.getFullPathName(), sampleFile.getFileNameWithoutExtension(), 0.0, 0.0, 1.0f);
            sampler->setSoundParams (0, PatternModel::note, PatternModel::note, PatternModel::note);
        }
        else
        {
            sampler->setSoundMedia (0, sampleFile.getFullPathName());
        }
        t.state.setProperty (IDs::sample, sampleFile.getFullPathName(), nullptr);
    }

    // Next / previous sample in the same folder (for the channel rack arrows)
    void stepRackSample (te::AudioTrack& t, int delta)
    {
        File current (t.state[IDs::sample].toString());
        if (! current.existsAsFile()) return;
        auto files = current.getParentDirectory().findChildFiles (File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        files.sort();
        int idx = files.indexOf (current);
        if (idx < 0 || files.isEmpty()) return;
        idx = (idx + delta + files.size()) % files.size();
        setRackSample (t, files[idx]);
    }

    te::AudioTrack* addRackChannel (const File& sample)
    {
        auto& e = *edit;
        auto folder = patterns->getDrumFolder();
        auto chans = patterns->getChannelTracks();
        te::Track* after = chans.isEmpty() ? nullptr : chans.getLast();
        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (folder, after), nullptr);
        t->setName (sample.getFileNameWithoutExtension());
        t->setColour (TrackPalette::forNewTrack (sample.getFileNameWithoutExtension(), chans.size()));
        t->state.setProperty (IDs::maxRole, "rackChannel", nullptr);
        setRackSample (*t, sample);
        TrackHelpers::addDefaultEq (e, t.get());
        return t.get();
    }
};
