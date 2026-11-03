#pragma once
#include "Session.h"

//==============================================================================
// Owns the engine and the current Edit (project). Handles new/open/save,
// templates, backups and crash recovery.
class Project : public ChangeBroadcaster,
                private Timer
{
public:
    Project()
    {
        engine.getPluginManager().createBuiltInType<MonitorPlugin>();
        engine.getPluginManager().createBuiltInType<TransientPlugin>();
        auto& dm = engine.getDeviceManager();
        dm.deviceManager.addChangeListener (&deviceListener);
        enableAllMidiInputs();

        lockFile.create();
        startTimer (30 * 1000);   // backup tick (checks interval)
    }

    ~Project() override
    {
        stopTimer();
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

        auto newEdit = loadLive (f);
        if (newEdit == nullptr) return false;

        setEdit (std::move (newEdit), f);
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

    bool save()
    {
        if (! hasFile()) return false;
        return writeTo (file, true);
    }

    bool saveAs (const File& f)
    {
        auto target = f.withFileExtension ("maxs");
        target.getParentDirectory().createDirectory();
        if (! writeTo (target, true)) return false;
        file = target;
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
        writeTo (f, false);
        writeTo (recoveryFile(), false);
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
            if (onEditAboutToChange) onEditAboutToChange();
            engine.getExternalControllerManager().detachFromEdit (edit.get());
            if (selection) engine.getExternalControllerManager().detachFromSelectionManager (selection.get());
        }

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

        // make every track hear the inputs it is armed to
        sendChangeMessage();

        auto tracks = te::getAudioTracks (*edit);
        selectTrack (tracks.isEmpty() ? nullptr : tracks.getFirst());
    }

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
                writeTo (recoveryFile(), false);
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
