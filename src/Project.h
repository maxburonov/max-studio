#pragma once
#include <set>
#if defined (__APPLE__)
 #include <sys/xattr.h>
#endif
#include "Session.h"
#include "TempoEdit.h"
#include "PeakFiles.h"
#include "PerfLog.h"

inline StringArray missingAudioFiles (te::Edit&);      // (MissingAudio.h)

//==============================================================================
// (2026-12-26, app-2-1 / app-2-4) "Short fades on new audio clips" at a cut that opens or closes: made before a change (after its splits), settle()
// after it, in the same undo step. Two clips that played on into each other and do not any more (the part between was deleted, one was moved,
// trimmed or muted) get the short fade there; two that do so now lose it. An edge that stood free before is not touched.
struct EdgeFades
{
    explicit EdgeFades (te::Edit& e) : edit (&e) { if (Prefs::flag ("edit.autoFades")) { live = true; joints = find (e); } }

    // the second clip goes on where the first one stops: the same sound, no break
    static bool playsOn (const ValueTree& l, const ValueTree& r)
    {
        auto num = [] (const ValueTree& v, const Identifier& i, double d) { return (double) v.getProperty (i, d); };
        if (! l.hasType (te::IDs::AUDIOCLIP) || ! r.hasType (te::IDs::AUDIOCLIP)) return false;
        const double ls = num (l, te::IDs::start, 0.0), rs = num (r, te::IDs::start, 0.0);
        if (std::abs (ls + num (l, te::IDs::length, 0.0) - rs) >= 1.0e-4) return false;
        if (l.getProperty (te::IDs::source) != r.getProperty (te::IDs::source) || num (l, te::IDs::speed, 1.0) != num (r, te::IDs::speed, 1.0)) return false;
        if ((bool) l.getProperty (te::IDs::mute, false) != (bool) r.getProperty (te::IDs::mute, false)) return false;
        // (the offset is already in edit time, whatever the speed)
        double d = std::abs ((ls - num (l, te::IDs::offset, 0.0)) - (rs - num (r, te::IDs::offset, 0.0)));
        const double loop = num (l, te::IDs::loopLength, 0.0);              // (a split in a later round of a loop: whole rounds are taken off the offset)
        if (loop > 0.02 && loop == num (r, te::IDs::loopLength, 0.0)) { d = std::fmod (d, loop); d = jmin (d, loop - d); }
        return d <= 1.0e-4;
    }

    void settle()
    {
        auto* e = dynamic_cast<te::Edit*> (edit.get());
        if (! live || e == nullptr) return;
        live = false;
        const auto now = find (*e);
        std::set<te::Clip*> onAfter, onBefore;
        for (auto& j : now) { onAfter.insert (j.first.get()); onBefore.insert (j.second.get()); }
        const double fade = Prefs::number ("edit.fadeMs") / 1000.0;
        auto secs = [] (double s) { return te::TimeDuration::fromSeconds (s); };
        auto there = [] (te::AudioClipBase& c) { return c.getTrack() != nullptr && ! c.isMuted(); };
        for (auto& [l, r] : joints)
        {
            if (there (*l) && onAfter.count (l.get()) == 0 && l->getFadeOut().inSeconds() <= 0.0)
                l->setFadeOut (secs (jmin (fade, l->getPosition().getLength().inSeconds() * 0.25)));
            if (there (*r) && onBefore.count (r.get()) == 0 && r->getFadeIn().inSeconds() <= 0.0)
            {
                // a short piece may be a drum hit: 2 ms take the click away and leave the attack (a hit from its file's start gets none)
                const double len = r->getPosition().getLength().inSeconds();
                if (len >= 1.5) r->setFadeIn (secs (fade));
                else if (r->getPosition().getOffset().inSeconds() > 1.0e-4) r->setFadeIn (secs (jmin (fade, 0.002, len * 0.25)));
            }
        }
        std::set<std::pair<te::Clip*, te::Clip*>> before;
        for (auto& j : joints) before.insert ({ j.first.get(), j.second.get() });
        for (auto& [l, r] : now)
        {
            if (before.count ({ l.get(), r.get() }) != 0) continue;
            if (const double f = l->getFadeOut().inSeconds(); f > 0.0 && f <= fade + 1.0e-6) l->setFadeOut ({});
            if (const double f = r->getFadeIn().inSeconds(); f > 0.0 && f <= fade + 1.0e-6) r->setFadeIn ({});
        }
    }

private:
    using Joint = std::pair<te::AudioClipBase::Ptr, te::AudioClipBase::Ptr>;
    static std::vector<Joint> find (te::Edit& e)
    {
        std::vector<Joint> out;
        for (auto* t : te::getClipTracks (e))
        {
            std::multimap<double, te::AudioClipBase*> starts;
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) starts.insert ({ w->getPosition().getStart().inSeconds(), w });
            for (auto& s : starts)
            {
                const double end = s.second->getPosition().getEnd().inSeconds();
                for (auto i = starts.lower_bound (end - 1.0e-4); i != starts.end() && i->first <= end + 1.0e-4; ++i)
                    if (i->second != s.second && playsOn (s.second->state, i->second->state)) out.push_back ({ s.second, i->second });
            }
        }
        return out;
    }
    te::Selectable::WeakRef edit;
    std::vector<Joint> joints;
    bool live = false;
};

//==============================================================================
// Owns the engine and the current Edit (project). Handles new/open/save,
// templates, backups and crash recovery.
class Project : public ChangeBroadcaster,
                private Timer
{
public:
    // the project's facts a save puts at the end of the file (tempo, key, length, tracks - the Startup window's list
    // reads them without opening the project); no picture, no sound (Quick Look taken out, user 2026-11-11)
    static inline const Identifier previewID { "MAXPREVIEW" };
    struct Preview { NamedValueSet info; Image picture; };   // (user 2026-11-12 23:49) + a small picture of the tracks for the Startup window
    std::function<Image()> snapshotForPreview;               // set by the main window: the tracks, the whole song (no Quick Look, no sound)
    Image lastPicture;                                       // (2026-11-13) the last one taken during the work: a quit saves with it

    Project()
    {
        // (2026-11-13 logs: 395 dropped buffers at 2-3 % load, the audio thread waiting for the graph's worker threads)
        // the worker threads join the audio device's workgroup, so macOS schedules them like the audio thread
        // (AUDIOPERF_WORKGROUP=0 in the audioperf test: off, to measure what it costs or saves)
        te::EditPlaybackContext::enableAudioWorkgroup (SystemStats::getEnvironmentVariable ("AUDIOPERF_WORKGROUP", "1") != "0");
        selectionForward.to = &selectionChanged;
        StartupLog::stage ("  engine made (audio device, plug-in list, controllers)");
        engine.getPluginManager().createBuiltInType<MonitorPlugin>();
        engine.getPluginManager().createBuiltInType<TransientPlugin>();
        engine.getPluginManager().createBuiltInType<ChannelEQPlugin>();
        engine.getPluginManager().createBuiltInType<MaxVerbPlugin>();
        engine.getPluginManager().createBuiltInType<MaxCompPlugin>();
        engine.getPluginManager().createBuiltInType<MaxBreathPlugin>();
        engine.getPluginManager().createBuiltInType<MaxGlowPlugin>();
        engine.getPluginManager().createBuiltInType<MaxTapePlugin>();
        engine.getPluginManager().createBuiltInType<MaxRackPlugin>();
        engine.getPluginManager().createBuiltInType<MaxVoicePlugin>();
        engine.getPluginManager().createBuiltInType<MaxGBusPlugin>();
        engine.getPluginManager().createBuiltInType<MaxATypePlugin>();
        engine.getPluginManager().createBuiltInType<MaxRemixPlugin>();
        engine.getPluginManager().createBuiltInType<MaxSamplerPlugin>();
        engine.getPluginManager().createBuiltInType<MaxGuidePlugin>();
        auto& dm = engine.getDeviceManager();
        dm.setCpuLimitBeforeMuting (1000.0);     // (2026-12-26, c9-2) over 98 % CPU the engine threw whole blocks away, the input too: holes in a take
        dm.deviceManager.addChangeListener (&deviceListener);
        StartupLog::stage ("  audio device: " + (dm.deviceManager.getCurrentAudioDevice() != nullptr ? dm.deviceManager.getCurrentAudioDevice()->getName() : String ("none"))
                           + ", " + String (engine.getPluginManager().knownPluginList.getNumTypes()) + " plug-ins known");
        enableAllMidiInputs();
        StartupLog::stage ("  MIDI inputs on");

        keepCrashRecovery();
        lockFile.create();
        startTimer (30 * 1000);   // backup tick (checks interval)
        addChangeListener (&UiPulse::get());
    }

    // (2026-12-26, code-18) quitting while a background job still uses the engine: what a clean quit writes and clears, nothing is taken down
    void leave()
    {
        stopTimer();
        if (edit != nullptr) edit->getTransport().stop (false, true);
        engine.getDeviceManager().closeDevices();
        waitForWrites();
        releaseProjectLock();
        if (! lastSaveFailed.load()) { lockFile.deleteFile(); recoveryFile().deleteFile(); }
    }

    ~Project() override
    {
        releaseProjectLock();
        removeChangeListener (&UiPulse::get());
        UiPulse::get().stop();
        SplitHold::end();       // (it holds the old edit's transport)
        stopTimer();
        waitForWrites();        // a save or backup still being written finishes first
        *aliveFlag = false;
        soloSends = nullptr;
        idleTracks = nullptr;
        autoFades = nullptr;            // (2026-12-26, c2-4: it listens to the edit's state, which goes below)
        engine.getDeviceManager().deviceManager.removeChangeListener (&deviceListener);
        if (edit != nullptr)
        {
            edit->getTransport().stop (false, true);
            engine.getExternalControllerManager().detachFromEdit (edit.get());
        }
        if (selection) { engine.getExternalControllerManager().detachFromSelectionManager (selection.get()); selection->removeChangeListener (&selectionForward); }
        selection = nullptr;
        patterns = nullptr;
        selectedTrack = nullptr;   // must let go of the track before the edit goes (else its clips outlive the edit)
        waitForWrites();
        if (! lastSaveFailed.load())   // a clean quit: never offer recovery for it next time (kept when the last save failed)
        {
            lockFile.deleteFile();
            recoveryFile().deleteFile();
        }
        MaxUIBehaviour::focusedEdit = nullptr; LiveEdit::current = nullptr;
        edit = nullptr;
    }

    std::atomic<int> writesPending { 0 };
    std::shared_ptr<bool> aliveFlag = std::make_shared<bool> (true);
    ThreadPool writer { ThreadPoolOptions{}.withThreadName ("Project writer").withNumberOfThreads (1) };

    te::Engine engine { "Max Studio", std::make_unique<MaxUIBehaviour>(), std::make_unique<MaxEngineBehaviour>() };

    te::Edit& getEdit()                     { return *edit; }
    bool hasEdit() const                    { return edit != nullptr; }
    // the MIDI input a control surface (FaderPort) is on: it must not play notes on the instrument
    static String& surfacePort()            { static String s; return s; }
    // more control-surface ports that never play notes (the Komplete Kontrol keyboard's DAW port)
    static StringArray& surfacePorts()      { static StringArray s; return s; }
    te::Edit* getEditPtr()                  { return edit.get(); }
    te::SelectionManager& getSelection()    { return *selection; }
    // (2026-12-26, app-8-14) after Undo / Redo: a clip that is not in the song any more stayed selected, and the inspector went on showing it
    void dropGoneClips()
    {
        if (edit == nullptr || selection == nullptr) return;
        for (auto c : selection->getItemsOfType<te::Clip>())
            if (! c->state.isAChildOf (edit->state)) selection->deselect (c);
    }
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
    // Finder-style selecting (290): the anchor is the last item clicked (or Cmd-clicked) or moved to without Shift, the
    // cursor the item Shift + click / Shift + arrows got to last; "base" is what else was selected when the anchor was
    // set (Cmd + click keeps it, a plain click / arrow clears it): the selection is base + anchor..cursor
    te::EditItemID clipAnchor, clipCursor, trackAnchor, trackCursor;
    std::vector<te::EditItemID> clipBase, trackBase;
    struct SelectionForward : ChangeListener { ChangeBroadcaster* to = nullptr; void changeListenerCallback (ChangeBroadcaster*) override { if (to) to->sendSynchronousChangeMessage(); } };
    SelectionForward selectionForward;

    void selectTrack (te::Track* t)
    {
        selectedTrack = t;
        masterSelected = false;   // the master is chosen only by clicking its strip (selectMaster)
        // MIDI follows the selection: the selected instrument track plays from the keyboard
        if (auto at = dynamic_cast<te::AudioTrack*> (t))
            if (TrackHelpers::findInstrument (at) != nullptr && midiTarget != at->itemID)
                routeMidiTo (at);
        selectionChanged.sendChangeMessage();
    }

    // (2026-12-26, mixer-26) M / S on one of several selected tracks: all of them (and the groups they are in) take its new
    // state, one undo step. One track alone: as before
    std::vector<te::Track::Ptr> clickedWith (te::Track& t, bool withGroups = true)
    {
        std::vector<te::Track::Ptr> v { &t };
        auto& sel = getSelection();
        if (! sel.isSelected (&t)) return v;
        for (auto* x : sel.getItemsOfType<te::Track>()) if (x != &t && (x->isAudioTrack() || x->isFolderTrack())) v.push_back (x);
        if (v.size() < 2 || ! withGroups) return v;
        std::set<int> groups;
        for (auto& x : v) if (const int g = (int) x->state.getProperty ("maxGroup", 0); g != 0) groups.insert (g);
        for (auto* x : te::getAllTracks (*edit))
            if (groups.count ((int) x->state.getProperty ("maxGroup", 0)) > 0 && std::find (v.begin(), v.end(), te::Track::Ptr (x)) == v.end()) v.push_back (x);
        return v;
    }
    void toggleMute (te::Track& t)
    {
        const bool on = ! t.isMuted (false);
        const auto all = clickedWith (t);
        if (all.size() < 2) { TrackSwitch::mute (t, on); return; }
        auto& um = edit->getUndoManager();
        um.beginNewTransaction (on ? "Mute tracks" : "Unmute tracks");
        for (auto& x : all) x->state.setProperty (te::IDs::mute, on, &um);
    }
    void toggleSolo (te::Track& t)
    {
        const bool on = ! t.isSolo (false);
        const auto all = clickedWith (t);
        if (all.size() < 2) { TrackSwitch::solo (t, on); return; }
        auto& um = edit->getUndoManager();
        um.beginNewTransaction (on ? "Solo tracks" : "Unsolo tracks");
        t.state.setProperty (te::IDs::solo, on, &um);
        const ScopedValueSetter<bool> keep (SoloSends::adding, true);
        for (auto& x : all) x->state.setProperty (te::IDs::solo, on, &um);
    }
    // R on one of several selected tracks was clicked: the others are armed / disarmed like it (a record-safe one stays off)
    static inline std::function<void (te::AudioTrack&)> armToggle;      // (set by the main window: the one arm rule)
    static bool isArmed (te::Track& t)
    {
        for (auto in : t.edit.getAllInputDevices()) if (te::isOnTargetTrack (*in, t, 0) && in->isRecordingEnabled (t.itemID)) return true;
        return false;
    }
    void armLike (te::Track& t)
    {
        const bool on = isArmed (t);
        for (auto& x : clickedWith (t, false))
            if (auto* at = dynamic_cast<te::AudioTrack*> (x.get()); at != nullptr && at != &t && armToggle && isArmed (*at) != on) armToggle (*at);
    }
    static bool& addingSolo() { return SoloSends::adding; }      // (Track Manager's S column)
    // a solo button was clicked (Option = solo safe, of this track)
    void clickSolo (te::Track& t) { if (ModifierKeys::getCurrentModifiers().isAltDown()) SoloSafe::toggle (t); else toggleSolo (t); }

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

    // the project's own ID as stored in the file (the loader otherwise writes the ID it is given - a new one on
    // every open, so anything keyed by it, such as caches, was lost). Read from the file's first lines (the EDIT tag)
    static te::ProjectItemID storedID (const File& f)
    {
        FileInputStream in (f);
        if (! in.openedOk()) return {};
        MemoryBlock head; in.readIntoMemoryBlock (head, 8192);
        const auto text = head.toString();
        const int at = text.indexOf ("projectID=\"");
        if (at < 0) return {};
        const auto v = text.substring (at + 11).upToFirstOccurrenceOf ("\"", false, false);
        auto id = te::ProjectItemID (v);
        return id.isValid() ? id : te::ProjectItemID {};
    }

    // (user 2026-12-23 04:06: every plug-in red with "!" in a project made from a template) projects saved by 0.1.164 and
    // before can hold tracks that are on while their plug-ins are marked "not processing" (so never loaded): the mark is
    // taken off, except on a track that is really off (or inside a folder that is)
    static int wakePlugins (ValueTree v, bool off = false)
    {
        int n = 0;
        if (te::TrackList::isTrack (v))
            off = off || (! (bool) v.getProperty (te::IDs::process, true) && ! (bool) v.getProperty ("maxIdleSleep", false));
        if (! off && v.hasType (te::IDs::PLUGIN) && ! (bool) v.getProperty (te::IDs::process, true)) { v.removeProperty (te::IDs::process, nullptr); ++n; }
        for (auto c : v)
            if (te::TrackList::isTrack (c) || c.hasType (te::IDs::PLUGIN) || c.hasType (te::IDs::MASTERPLUGINS)) n += wakePlugins (c, off);
        return n;
    }

    // (2026-12-26, main-3, main-18) what was only there for a moment when a copy of the project was written: a track muted for a
    // preview is on again, the track of "Learn my sounds" goes. Returns how many
    static inline const Identifier previewMuted { "maxPreviewMute" }, temporaryTrack { "maxTemporary" }, previewCycle { "maxPreviewCycle" };
    static int dropLeftovers (ValueTree v)
    {
        int n = 0;
        for (int i = v.getNumChildren(); --i >= 0;)
        {
            auto c = v.getChild (i);
            if (c.hasType (te::IDs::TRANSPORT) && c.hasProperty (previewCycle)) { c.setProperty (te::IDs::looping, true, nullptr); c.removeProperty (previewCycle, nullptr); ++n; continue; }      // (c10-2)
            if (! te::TrackList::isTrack (c)) continue;
            if ((bool) c.getProperty (temporaryTrack, false)) { v.removeChild (i, nullptr); ++n; continue; }
            if (c.hasProperty (previewMuted)) { c.setProperty (te::IDs::mute, false, nullptr); c.removeProperty (previewMuted, nullptr); ++n; }
            n += dropLeftovers (c);
        }
        return n;
    }

    // the Intel plug-ins a project will ask for, in its order (Bridge.h: Preload)
    int lastLoadedAhead = 0;                     // (tests)
    void preloadBridged (const ValueTree& state)
    {
        const auto known = engine.getPluginManager().knownPluginList.getTypes();
        std::vector<PluginDescription> want;
        std::function<void (const ValueTree&, bool)> walk = [&] (const ValueTree& v, bool off)
        {
            if (te::TrackList::isTrack (v)) off = off || (! (bool) v.getProperty (te::IDs::process, true) && ! (bool) v.getProperty ("maxIdleSleep", false));
            if (! off && v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == te::ExternalPlugin::xmlTypeName && (bool) v.getProperty (te::IDs::process, true))
                for (auto& d : known)
                    if (d.pluginFormatName.contains ("(Intel)") && d.fileOrIdentifier == v[te::IDs::filename].toString() && d.name == v[te::IDs::name].toString())
                    { want.push_back (d); break; }
            for (auto c : v) walk (c, off);
        };
        walk (state, false);
        auto& dm = engine.getDeviceManager();
        if (want.size() > 1) PerfLog::write ("OPEN " + String ((int) want.size()) + " Intel plug-ins load side by side");
        BridgeSupport::Preload::begin (want, dm.getSampleRate(), dm.getBlockSize());
    }

    std::unique_ptr<te::Edit> makeEdit (const ValueTree& state, const File& f)
    {
        if (! state.isValid()) return {};
        dropLeftovers (state);
        TempoEdit::keepOldOffsets (state);       // (2026-12-26, c2-1)
        if (const int n = wakePlugins (state); n > 0) PerfLog::write ("OPEN " + String (n) + " plug-ins were marked off on tracks that are on: marked on again");
        auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);
        if (! id.isValid()) { id = te::ProjectItemID::createNewID (te::ProjectID {}); ValueTree st (state); st.setProperty (te::IDs::projectID, id.toString(), nullptr); }
        const bool hadMaster = state.getChildWithName (te::IDs::MASTERVOLUME).isValid();
        preloadBridged (state);
        auto e = te::Edit::createEdit (te::Edit::Options { engine, state, id, liveRole, nullptr,
                                                           te::Edit::getDefaultNumUndoLevels(), retrieverFor (f), resolverForNext() });
        BridgeSupport::Preload::end();
        if (const int n = std::exchange (BridgeSupport::Preload::handedOut(), 0); n > 0) { PerfLog::write ("OPEN " + String (n) + " Intel plug-ins were loaded ahead"); lastLoadedAhead = n; }
        if (e != nullptr && ! hadMaster) if (auto mv = e->getMasterVolumePlugin()) mv->setVolumeDb (0.0f);   // a new master: 0 dB, not the engine's -3
        return e;
    }
    // older projects stored the engine's Lagrange resampling on every clip: those get the sinc one (not undoable, the edit is new here)
    static void useSincResampling (te::Edit& e)
    {
        for (auto t : te::getAudioTracks (e))
            for (auto c : t->getClips())
                if (auto a = dynamic_cast<te::AudioClipBase*> (c))
                    if (a->state[te::IDs::resamplingQuality].toString().isEmpty() || a->getResamplingQuality() == te::ResamplingQuality::lagrange)
                        a->state.setProperty (te::IDs::resamplingQuality, String ("sincMedium"), nullptr);
    }

    // (2026-12-26, code-5) a project's file opened only to render it (the Render Queue): as openProject does it - live readers,
    // the stored ID (the frozen tracks), the same upgrades - beside the open project, which is not touched
    std::unique_ptr<te::Edit> loadForRender (const File& f)
    {
        const auto ref = nextRef; const auto bases = nextOldBases;
        File base = f;
        waitForWrites();
        // (another file with the open song's ID, a copy made in the Finder: an ID of its own, else opening it would clear away the open
        // song's frozen files; its frozen tracks play through their plug-ins then)
        auto id = storedID (f);
        if (edit != nullptr && f != file && id.isValid() && id.toString() == edit->state[te::IDs::projectID].toString()) id = te::ProjectItemID::createNewID (te::ProjectID {});
        auto state = te::loadEditFromFile (engine, f, id);
        if (state.isValid() && isCopy (f)) if (const auto b = baseOfCopy (f, state); b != File()) base = b;
        auto e = makeEdit (state, base);
        nextRef = ref; nextOldBases = bases;
        if (e == nullptr) return {};
        useSincResampling (*e);
        TrackHelpers::fixReturnOrder (*e);
        relinkSamplerMedia (*e, base);
        return e;
    }

    // The file the edit's relative audio paths (and %projectdir% for recordings) are made from. It is held in a shared
    // cell that Save As moves along, so a new project saved somewhere keeps finding its audio (it used to stay the
    // temporary "untitled" file forever: collected audio was written relative to it and lost on reopening).
    std::function<File()> retrieverFor (const File& f)
    {
        nextRef = std::make_shared<File> (f);
        auto h = nextRef;
        return [h] { return *h; };
    }
    std::shared_ptr<File> nextRef, editRef;
    // (2026-12-26, session-12) the places the project had before Save As: an Undo brings back clips whose paths were
    // written from there, so a file that is not beside the project now is looked for there too
    struct OldBases
    {
        CriticalSection lock; Array<File> files;
        void add (const File& f)   { const ScopedLock sl (lock); files.addIfNotAlreadyThere (f); }
        File find (const String& p) const
        {
            const ScopedLock sl (lock);
            for (int i = files.size(); --i >= 0;) if (auto f = files.getReference (i).getSiblingFile (p); f.existsAsFile()) return f;
            return {};
        }
        bool isEmpty() const       { const ScopedLock sl (lock); return files.isEmpty(); }
    };
    std::shared_ptr<OldBases> nextOldBases, editOldBases;
    std::function<File (const String&)> resolverForNext()        // (after retrieverFor: it uses the same shared cell)
    {
        nextOldBases = std::make_shared<OldBases>();
        return [h = nextRef, old = nextOldBases] (const String& p) -> File
        {
            if (File::isAbsolutePath (p)) return File (p);
            const auto f = h->getSiblingFile (p);
            if (! old->isEmpty() && ! f.existsAsFile()) if (const auto o = old->find (p); o != File()) return o;
            return f;
        };
    }
    // ... and a file written now gets such paths whole (else they were lost at the next opening)
    void wholeOldPaths (ValueTree v) const
    {
        if (editRef == nullptr || editOldBases == nullptr || editOldBases->isEmpty()) return;
        if (v.hasType (te::IDs::AUDIOCLIP) || v.getParent().hasType (te::IDs::TAKES))
            if (const auto src = v[te::IDs::source].toString(); src.isNotEmpty() && ! File::isAbsolutePath (src) && ! te::ProjectItemID (src).isValid()
                                                                && ! editRef->getSiblingFile (src).existsAsFile())
                if (const auto o = editOldBases->find (src); o != File()) v.setProperty (te::IDs::source, o.getFullPathName(), nullptr);
        for (auto c : v) wholeOldPaths (c);
    }
    // the base written into every saved copy, so a backup or the recovery copy can be opened against the right folder
    static inline const Identifier baseFileID { "maxBaseFile" };
    static File baseFileOf (const ValueTree& state)
    {
        const auto b = state[baseFileID].toString();
        return b.isNotEmpty() && File::isAbsolutePath (b) ? File (b) : File();
    }

    // (2026-12-24) a copy the program made itself: its audio paths belong to the project it was made from
    static bool isCopy (const File& f)
    {
        const auto dir = f.getParentDirectory();
        return dir.getFileName() == "Backups" || dir.getFileName() == "Recovered" || dir == Settings::unsavedBackupDir()
                || f == Settings::appDataDir().getChildFile ("recovery.maxs");
    }
    // ... that project. For a Backups folder first the one beside it: the whole folder may have been copied or moved
    static File baseOfCopy (const File& copy, const ValueTree& state)
    {
        const auto base = baseFileOf (state);
        if (base != File() && copy.getParentDirectory().getFileName() == "Backups")
        {
            const auto folder = copy.getParentDirectory().getParentDirectory();
            if (const auto here = folder.getChildFile (base.getFileName()); here.existsAsFile()) return here;
            // (2026-12-26, app7-5) the song was renamed in the Finder: the one file there that has the ID of this backup's song
            if (const auto id = state[te::IDs::projectID].toString(); id.isNotEmpty() && ! base.existsAsFile())
            {
                Array<File> same;
                for (auto& f : folder.findChildFiles (File::findFiles, false, "*.maxs")) if (storedID (f).isValid() && storedID (f).toString() == id) same.add (f);
                if (same.size() == 1) return same.getFirst();
            }
        }
        return base;
    }
    // the stand-in file of an untitled song, or a template: nothing may be saved over it
    bool isNoProject (const File& f) const
    {
        return f.isAChildOf (const_cast<te::Engine&> (engine).getTemporaryFileManager().getTempDirectory()) || f.isAChildOf (Settings::templatesDir());
    }
    // relative paths of clips and takes made whole, as seen from `base`
    static void absoluteSources (ValueTree v, const File& base)
    {
        if (v.hasType (te::IDs::AUDIOCLIP) || v.getParent().hasType (te::IDs::TAKES))
            if (const auto src = v[te::IDs::source].toString(); src.isNotEmpty() && ! File::isAbsolutePath (src) && ! te::ProjectItemID (src).isValid())
                v.setProperty (te::IDs::source, base.getParentDirectory().getChildFile (src).getFullPathName(), nullptr);
        for (auto c : v) absoluteSources (c, base);
    }

    std::unique_ptr<te::Edit> loadLive (const File& f)
    {
        waitForWrites();     // a file just saved in the background is complete before it is read
        const auto state = te::loadEditFromFile (engine, f, storedID (f));
        if (! state.hasType (te::IDs::EDIT)) return {};          // (2026-12-26, app7-8: any other XML opened as an empty song)
        return makeEdit (state, f);
    }

    void newProject (bool withDefaultContent = true)
    {
        if (edit != nullptr && edit->isRendering()) return;    // (2026-11-14: never replace the project under a render)
        auto tmp = engine.getTemporaryFileManager().getTempDirectory().getChildFile ("untitled.maxs");
        if (! tmp.existsAsFile()) tmp.create();   // relative audio paths are made from an existing file, else they resolve one folder off
        waitForWrites();
        if (edit != nullptr) recoveryFile().deleteFile();     // (the project being left; not at the start: a crash's copy)
        {
            auto id = te::ProjectItemID::createNewID (te::ProjectID {});
            setEdit (te::Edit::createEdit (te::Edit::Options { engine, te::loadEditFromFile (engine, File(), id), id, liveRole, nullptr,
                                                               te::Edit::getDefaultNumUndoLevels(), retrieverFor (tmp), resolverForNext() }), {});
        }
        {
            // the defaults for new projects (Settings > General)
            auto& ts = edit->tempoSequence;
            edit->state.setProperty (TempoEdit::offsetsID, 1, nullptr);                  // (c2-1)
            if (auto* t = ts.getTempo (0)) t->setBpm (Prefs::number ("new.tempo"));
            // (user 2026-11-17 22:42) the master fader starts at 0 dB (the engine's own default is -3 dB)
            if (auto mv = edit->getMasterVolumePlugin()) mv->setVolumeDb (0.0f);
            Prefs::S().set ("mix.panLaw", Prefs::choice ("new.panLaw"), true);          // (302) kept in the new project
            Prefs::S().set ("mix.busLaw", true, true);                                  // (2026-12-26, sound-6) older projects keep their buses' level
            const int sigs[][2] = { { 4, 4 }, { 3, 4 }, { 6, 8 }, { 2, 4 }, { 5, 4 }, { 7, 8 }, { 12, 8 } };
            auto& sig = sigs[jlimit (0, 6, Prefs::choice ("new.timeSig"))];
            if (auto* ss = ts.getTimeSig (0)) { ss->numerator = sig[0]; ss->denominator = sig[1]; }
            edit->clickTrackGain = (float) (Prefs::number ("metronome.volume") / 100.0);
            if (auto k = Prefs::choice ("new.key"); k > 0)                      // 0 = not set; 1.. = C, C#... then Cm, C#m...
            {
                const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
                edit->state.setProperty ("maxKey", String (names[(k - 1) % 12]) + (k > 12 ? "m" : ""), nullptr);
            }
            if (Prefs::flag ("new.click")) edit->clickTrackEnabled = true;
            edit->clickTrackEmphasiseBars = Prefs::flag ("metronome.accent");
            const int preRolls[] = { 0, 1, 2, 4 };
            if (auto pr = preRolls[jlimit (0, 3, Prefs::choice ("rec.preRoll"))]; pr > 0) edit->state.setProperty ("maxPreRoll", pr, nullptr);
        }
        if (withDefaultContent)
            buildDefaultProject();
        else
            // (user 2026-12-01 06:11) an empty project is EMPTY: the engine makes one audio track for a new edit, taken away here
            for (auto t : te::getAudioTracks (*edit)) edit->deleteTrack (t);
        edit->getUndoManager().clearUndoHistory();
        {
            auto tracks = te::getAudioTracks (*edit);
            selectTrack (tracks.isEmpty() ? nullptr : tracks.getFirst());
        }
        sendChangeMessage();
        markSaved();
    }

    // a wait that holds the screen: the main window shows its progress panel meanwhile
    std::function<void (const String& what, const String& step)> beginWait;
    std::function<void()> endWait;

    void leaveHeavyProject()
    {
        if (edit == nullptr) return;
        // (2026-12-26, app7-1) looked for first, closed after: the list holds every plug-in, they died after their project and crashed the app
        bool heavy = false;
        for (auto* pl : te::getAllPlugins (*edit, true)) heavy = heavy || dynamic_cast<te::ExternalPlugin*> (pl) != nullptr;
        if (heavy) newProject (false);
    }

    bool openProject (const File& f)
    {
        if (edit != nullptr && edit->isRendering()) return false;     // (2026-11-14: never replace the project under a render)
        PerfLog::Activity act ("open project");
        const auto openT0 = Time::getMillisecondCounterHiRes();
        // (291) with the split: reading the file + loading the plug-ins (the engine) | building the views (ours)
        setEditSplit.clear();
        PerfLog::PluginLoads::get().begin();      // (292) each plug-in's load time
        struct OpenLog { const File& f; const String& split; double t0, loaded = 0;
                         ~OpenLog() { const auto now = Time::getMillisecondCounterHiRes();
                                      if (auto pl = PerfLog::PluginLoads::get().end(); pl.isNotEmpty()) PerfLog::write ("OPEN " + pl);
                                      PerfLog::write ("OPEN " + f.getFileName() + ": " + String (roundToInt (now - t0)) + " ms"
                                                      + (loaded > 0 ? " (reading + plug-ins " + String (roundToInt (loaded - t0)) + " ms, views " + String (roundToInt (now - loaded)) + " ms" + (split.isNotEmpty() ? ": " + split : String()) + ")" : String())); } } openLog { f, setEditSplit, openT0 };
        if (beginWait) beginWait ("Opening " + f.getFileNameWithoutExtension(), "Reading the project, loading its plug-ins and audio");
        struct End { std::function<void()>& f; ~End() { if (f) f(); } } end { endWait };
        if (! f.existsAsFile() || f.getSize() == 0) return false;     // (2026-12-26, session-28: 0 bytes opened as an empty song)
        // (2026-11-14, review D12) a copy from a Backups folder (File > Open, Finder): opened against the project it was
        // made from - its audio resolves from there and Cmd+S saves the project, not into Backups (where pruning would
        // delete it later)
        if (isCopy (f))
        {
            waitForWrites();
            const auto base = baseOfCopy (f, te::loadEditFromFile (engine, f, storedID (f)));
            // (2026-12-24) "Recovered" and "Unsaved Backups" too; a song never saved, or made from a template, stays untitled
            // (2026-12-26, session-5) ... and one whose project's folder is not there now: its audio is still looked for there
            if (base == File() || isNoProject (base) || ! base.getParentDirectory().isDirectory())
            {
                auto state = te::loadEditFromFile (engine, f, storedID (f));
                auto copyEdit = makeEdit (state, base != File() ? base : f);
                if (copyEdit == nullptr) return false;
                setEdit (std::move (copyEdit), {});
                edit->markAsChanged(); changed.sinceSave = true;      // (2026-12-26: the engine takes its own mark back 0.3 s after a load, and closing did not ask)
                sendChangeMessage();
                warnMissingMedia();
                return true;
            }
            if (! restoreBackup (f, base)) return false;
            addRecent (base);
            return true;
        }

        StartupLog::stage ("open " + f.getFileName() + ": reading + plug-ins");
        const bool hadProject = edit != nullptr;
        // (2026-11-14, review W11) the project being left goes first when it hosts third-party plug-ins: both projects'
        // plug-ins were loaded at once for a moment (memory and CPU peak, the open waited for both). The caller has
        // already asked about unsaved changes; if the new one does not open, an empty project is left.
        if (f != file) leaveHeavyProject();
        auto newEdit = loadLive (f);
        if (newEdit == nullptr) return false;
        openLog.loaded = Time::getMillisecondCounterHiRes();
        StartupLog::stage ("edit loaded (" + String (te::getAudioTracks (*newEdit).size()) + " tracks), building the views");
        setEdit (std::move (newEdit), f);
        if (hadProject) recoveryFile().deleteFile();          // (2026-12-24: it was the project's that has just been left)
        StartupLog::stage ("views built");
        addRecent (f);
        markSaved();
        warnMissingMedia();
        retryUnloadedPlugins();
        return true;
    }

    // (user 2026-11-19 00:26) plug-ins that did not load while the project opened (a red "!" in the strip) but load
    // fine a moment later (switching the channel off and on brought them back): each one gets one more try half a
    // second after the open, and what happened goes to the perf log (the load error of any that still fail)
    void retryUnloadedPlugins()
    {
        auto* e = edit.get();
        if (e == nullptr) return;
        StringArray failed;
        for (auto* pl : te::getAllPlugins (*e, true))
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (pl); ext != nullptr && ext->isProcessingEnabled() && ext->isMissing() && ! ext->isInitialisingAsync())
                failed.add (ext->getName() + (ext->getLoadError().isNotEmpty() ? " (" + ext->getLoadError() + ")" : String()));
        if (failed.isEmpty()) return;
        PerfLog::write ("OPEN not loaded at first: " + String (failed.size()) + " - " + failed.joinIntoString (", "));
        auto* want = e;
        Timer::callAfterDelay (500, [this, want]
        {
            if (edit.get() != want) return;      // another project meanwhile
            int back = 0; StringArray still;
            for (auto* pl : te::getAllPlugins (*want, true))
                if (auto* ext = dynamic_cast<te::ExternalPlugin*> (pl); ext != nullptr && ext->isProcessingEnabled() && ext->isMissing() && ! ext->isInitialisingAsync())
                {
                    ext->forceFullReinitialise();
                    if (ext->isMissing()) still.add (ext->getName() + (ext->getLoadError().isNotEmpty() ? " (" + ext->getLoadError() + ")" : String()));
                    else ++back;
                }
            if (back > 0) want->restartPlayback();
            PerfLog::write ("OPEN second try: " + String (back) + " loaded" + (still.isEmpty() ? String() : ", still not: " + still.joinIntoString (", ")));
            sendChangeMessage();
        });
    }

    // (2026-12-26, midi-8) the sounds of Max Sampler and of the sampler under the Drum Kit: fn (file, point it to another file).
    // Pointing is no undo step, as for the clips' files
    static void eachSamplerFile (te::Edit& e, const std::function<void (const File&, const std::function<void (const File&)>&)>& fn)
    {
        for (auto p : te::getAllPlugins (e, false))
        {
            if (auto* ms = dynamic_cast<MaxSamplerPlugin*> (p))
            {
                for (int i = 0; i < MaxSamp::numLayers; ++i)
                    if (const auto path = ms->get (i, "file", String()).toString(); path.isNotEmpty())
                        fn (File (path), [ms, i] (const File& to) { ms->state.setProperty (MaxSamplerPlugin::key (i, "file"), to.getFullPathName(), nullptr); });
            }
            else if (auto* sp = dynamic_cast<te::SamplerPlugin*> (p))
            {
                int i = 0;
                for (auto v : sp->state)
                {
                    if (! v.hasType (te::IDs::SOUND)) continue;
                    const int index = i++;
                    const auto src = v[te::IDs::source].toString();
                    if (src.isEmpty()) continue;
                    fn (te::SourceFileReference::findFileFromString (e, src), [sp, v, index] (const File& to) mutable
                    {
                        v.setProperty (te::IDs::source, to.getFullPathName(), nullptr);
                        sp->setSoundMedia (index, to.getFullPathName());       // (the same path: only loads it)
                        if (index == 0) syncRackSample (*sp, to);
                    });
                }
            }
        }
    }
    // (2026-12-26, c5-3) a Step Rack channel keeps its sample's path a second time, on the track (its name and the arrows use it)
    static void syncRackSample (te::SamplerPlugin& sp, const File& f)
    {
        if (auto* t = sp.getOwnerTrack(); t != nullptr && t->state.hasProperty (IDs::sample) && t->pluginList.findFirstPluginOfType<te::SamplerPlugin>() == &sp)
            t->state.setProperty (IDs::sample, f.getFullPathName(), nullptr);
    }
    // a sampler's file that is gone, but was collected: the copy of that name in this project's Audio folder (the folder was moved, or
    // it is another Mac: the samplers keep whole paths)
    void relinkSamplerMedia() { if (edit != nullptr && hasFile()) relinkSamplerMedia (*edit, file); }
    static void relinkSamplerMedia (te::Edit& e, const File& projectFile)
    {
        const auto audio = projectFile.getParentDirectory().getChildFile ("Audio");
        const bool wasClean = ! e.hasChangedSinceSaved();
        eachSamplerFile (e, [&] (const File& f, const std::function<void (const File&)>& to)
        {
            if (f.existsAsFile() || f.getFileName().isEmpty()) return;
            if (auto here = audio.getChildFile (f.getFileName()); here.existsAsFile()) to (here);
        });
        // (c5-3) saved before that: the sampler has its file, the track still names the old place
        for (auto* t : te::getAudioTracks (e))
            if (const auto s = t->state[IDs::sample].toString(); s.isNotEmpty() && ! File (s).existsAsFile())
                if (auto* sp = t->pluginList.findFirstPluginOfType<te::SamplerPlugin>(); sp != nullptr && sp->getNumSounds() > 0)
                    if (const auto f = te::SourceFileReference::findFileFromString (e, sp->state.getChildWithName (te::IDs::SOUND)[te::IDs::source].toString()); f.existsAsFile())
                        syncRackSample (*sp, f);
        if (wasClean) e.resetChangedStatus();
    }

    // audio files the project uses that are not where it expects them (moved, renamed, a drive not plugged in):
    // said once when it opens, with the first few names - the clips stay (silent) and play again once the files are back
    StringArray missingMedia() const
    {
        return edit != nullptr ? missingAudioFiles (*edit) : StringArray();       // (2026-12-26, session-32: takes, sampler and Step Rack sounds too)
    }
    std::function<void()> onFindMissing;
    void warnMissingMedia()
    {
        relinkSamplerMedia();
        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isNotEmpty()) return;     // (test runs)
        auto miss = missingMedia();
        if (miss.isEmpty()) return;
        String list;
        for (int i = 0; i < jmin (8, miss.size()); ++i) list << "\n" << miss[i];
        if (miss.size() > 8) list << "\n... and " << (miss.size() - 8) << " more";
        AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Missing audio files",
            String (miss.size()) + (miss.size() == 1 ? " audio file this project uses was" : " audio files this project uses were")
            + " not found:" + list + "\n\nTheir clips stay in place, silent. Plug in their drive and open the project again, or look for them now"
              " (also later: File > Find Missing Audio).",
            "Find them", "Later", nullptr,
            ModalCallbackFunction::create ([this, serial = editSerial, alive = aliveFlag] (int r) { if (r == 1 && *alive && serial == editSerial && onFindMissing) onFindMissing(); }));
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

    int openProjectSafe (const File& f, File keepAs)
    {
        if (edit != nullptr && edit->isRendering()) return -1;
        if (! f.existsAsFile() || f.getSize() == 0) return -1;
        waitForWrites();
        auto state = te::loadEditFromFile (engine, f, storedID (f));
        if (! state.isValid()) return -1;
        dropLeftovers (state);
        TempoEdit::keepOldOffsets (state);
        auto removed = stripExternalPlugins (state);
        wakePlugins (state);
        auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);
        if (! id.isValid()) { id = te::ProjectItemID::createNewID (te::ProjectID{}); state.setProperty (te::IDs::projectID, id.toString(), nullptr); }
        // (a recovery copy or a backup: its audio paths are relative to the project it came from)
        const auto base = isCopy (f) && baseOfCopy (f, state) != File() ? baseOfCopy (f, state) : f;
        // (2026-12-26, session-27) Cmd+S saves over the project the copy was made from, never into Backups
        if (isCopy (f) && keepAs == f) keepAs = base == f || isNoProject (base) || ! base.getParentDirectory().isDirectory() ? File() : base;
        const bool hadMaster = state.getChildWithName (te::IDs::MASTERVOLUME).isValid();
        auto newEdit = te::Edit::createEdit (te::Edit::Options { engine, state, id, liveRole, nullptr,
                                                                  te::Edit::getDefaultNumUndoLevels(), retrieverFor (base), resolverForNext() });
        if (newEdit == nullptr) return -1;
        if (! hadMaster) if (auto mv = newEdit->getMasterVolumePlugin()) mv->setVolumeDb (0.0f);   // a new master: 0 dB, not the engine's -3
        setEdit (std::move (newEdit), keepAs);
        edit->markAsChanged(); changed.sinceSave = true;
        sendChangeMessage();
        warnMissingMedia();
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
        um.beginNewTransaction ("Restore plug-ins");
        for (auto store : stores)
        {
            auto parent = store.getParent();
            Array<ValueTree> items;
            for (auto c : store) items.add (c.createCopy());
            std::sort (items.begin(), items.end(), [] (const ValueTree& a, const ValueTree& b)
                       { return (int) a["maxSafeIndex"] < (int) b["maxSafeIndex"]; });
            parent.removeChild (store, &um);       // (2026-11-14, review C4: undoable too - Cmd+Z took the plug-ins away for good)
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
    bool restoreBackup (const File& backup, File original = {})
    {
        if (edit != nullptr && edit->isRendering()) return false;
        if (! backup.existsAsFile() || backup.getSize() == 0) return false;
        if (original == File()) original = file;
        waitForWrites();
        auto state = te::loadEditFromFile (engine, backup, storedID (backup));
        // its audio paths are relative to the project it was made from (not to the Backups folder it sits in)
        // (2026-12-26, session-5: only its folder's name is needed, it need not be there now)
        const auto base = original != File() ? original : (baseFileOf (state) != File() ? baseFileOf (state) : backup);
        auto newEdit = makeEdit (state, base);
        if (newEdit == nullptr) return false;
        setEdit (std::move (newEdit), original);
        edit->markAsChanged(); changed.sinceSave = true;
        sendChangeMessage();
        warnMissingMedia();
        return true;
    }

    //==============================================================================
    // Background writing: the state is flushed and copied on the message thread (fast), turned into XML and
    // written on one writer thread (the slow part). Writes happen in order. Quitting and opening wait for them.
    bool writeInBackground (const File& f, bool markAsSaved, std::function<void (bool)> done = {}, Preview preview = {},
                            const char* what = "save", const File& alsoTo = {})
    {
        if (edit == nullptr) return false;
        PerfLog::Activity act (what);
        const auto t0 = Time::getMillisecondCounterHiRes();
        flushTimed (what);
        const auto t1 = Time::getMillisecondCounterHiRes();
        auto copy = edit->state.createCopy();
        if (editRef != nullptr) copy.setProperty (baseFileID, editRef->getFullPathName(), nullptr);
        wholeOldPaths (copy);
        if (markAsSaved) markSaved();
        lastMessageThreadSaveMs = Time::getMillisecondCounterHiRes() - t0;
        PerfLog::write (String ("SAVE ") + what + ": the screen held " + String (roundToInt (lastMessageThreadSaveMs)) + " ms (plug-in states "
                        + String (roundToInt (t1 - t0)) + " ms)" + (edit->getTransport().isPlaying() ? ", while playing" : ""));
        ++writesPending;
        if (f == recoveryFile() || alsoTo == recoveryFile()) recoveryIsOurs = true;
        auto alive = aliveFlag;
        const auto recoveryAfterSave = recoveryFile();
        // (2026-11-14, review D7) a save keeps the file it replaces as Backups/<title>_previous.maxs: a bad state that
        // was saved can be undone by one step (only the user's saves of the project itself, not backups / copies)
        const File previous = markAsSaved && f == file ? previousOf (f) : File();
        if (markAsSaved) savedSinceBackup = true;
        writer.addJob ([copy, f, alsoTo, done, alive, preview, markAsSaved, recoveryAfterSave, previous, this]
        {
            bool ok = false;
            auto tree = copy;
            keepPrevious (f, previous);
            putPreview (tree, preview);
            if (auto xml = tree.createXml()) { ok = xml->writeTo (f); if (alsoTo != File()) xml->writeTo (alsoTo); }
            if (markAsSaved) lastSaveFailed = ! ok;      // (2026-11-14: a quit keeps the lock + recovery copy if so)
            if (markAsSaved && ok) recoveryAfterSave.deleteFile();   // (review D3: it is older than what was just saved)
            --writesPending;
            if (done) MessageManager::callAsync ([done, ok, alive] { if (*alive) done (ok); });
        });
        return true;
    }

    // (2026-12-26, code-17) where the file a save replaces is kept (Save As over a file and the save before closing too); File(): nothing to keep
    static File previousOf (const File& f)
    {
        if (! f.existsAsFile() || f.getSize() == 0) return {};
        const auto dir = f.getParentDirectory().getChildFile ("Backups");
        dir.createDirectory();
        return dir.getChildFile (f.getFileNameWithoutExtension() + "_previous.maxs");
    }

    // (2026-12-26, app-13) written beside it and then put in its place: on a full drive the older copy was overwritten with half a file
    static void keepPrevious (const File& f, const File& previous)
    {
        if (previous == File()) return;
        const auto part = previous.getSiblingFile (previous.getFileName() + ".part");
        part.deleteFile();
        if (f.copyFileTo (part) && part.getSize() == f.getSize() && part.replaceFileIn (previous)) return;
        part.deleteFile();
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
    // thread, so a big project doesn't stop the screen or the playback.
    // the waveform caches of files that are gone (deleted, or no longer used by this project) are removed, in the
    // background (after every save and when a project opens)
    void tidyPeaks()
    {
        if (edit == nullptr) return;
        StringArray used;
        for (auto t : te::getAudioTracks (*edit))
            for (auto c : t->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    used.addIfNotAlreadyThere (w->getOriginalFile().getFullPathName());
                    for (auto take : w->state.getChildWithName (te::IDs::TAKES))     // (review D5: takes are used too)
                        if (take.hasProperty (te::IDs::source))
                            if (auto tf = te::SourceFileReference (*edit, take, te::IDs::source).getFile(); tf != File()) used.addIfNotAlreadyThere (tf.getFullPathName());
                }
        for (auto& f : used) audioSeen.insert (f);
        eachSamplerFile (*edit, [this] (const File& f, const std::function<void (const File&)>&) { audioSeen.insert (f.getFullPathName()); });
        Peaks::Cache::get().tidy (hasFile() ? file.getParentDirectory() : File(), used);
    }

    // (2026-12-26, c5-8) every audio file the song used when it was opened or saved in this session: Undo can still bring its clip back
    std::set<String> audioSeen;

    // (2026-11-14, review W3 / D2) Save from "Save changes?" when quitting or switching: written NOW and checked. A failed
    // save returns false (the caller keeps the project open); before, the write was queued, the quit went on and the
    // failure message was never shown - the work was gone.
    bool saveBlocking()
    {
        if (! hasFile() || edit == nullptr) return false;
        waitForWrites();                                  // an older queued write of the same file goes first
        tidyPeaks();
        const bool ok = writeTo (file, true, takePreview (true, true));
        if (ok) recoveryFile().deleteFile();              // (2026-12-24: older than what was just saved)
        lastSaveFailed = ! ok;
        if (! ok) { edit->markAsChanged(); changed.sinceSave = true; sendChangeMessage(); }
        return ok;
    }
    std::atomic<bool> lastSaveFailed { false };

    // (2026-12-26, c5-6) Cmd+S and at once Quit / Open: the song was marked saved while its file was still being written, and a write
    // that failed was noticed too late. Waited for here; failed (or not done in time) = not saved, so "Save changes?" comes
    void settleWrites()
    {
        waitForWrites();
        if (edit != nullptr && hasFile() && (lastSaveFailed.load() || writesPending.load() > 0)) edit->markAsChanged();
    }
    // (2026-12-26, c5-10) save() is true as soon as the write is queued: here true = the file is on the disk (a failed one is said by save)
    bool saveAndWait()
    {
        const bool queued = save();
        waitForWrites();
        return queued && writesPending.load() == 0 && ! lastSaveFailed.load();
    }

    // quitting: the picture taken during the work is used (none is taken now - user 2026-11-13 23:03: on Quit the
    // arrangement was zoomed to the whole song for the picture and stayed like that on the screen until the app closed)
    std::function<void()> onSaved;          // (2026-12-26, app7-10) the user's save is on the disk
    bool save (bool quitting = false)
    {
        if (! hasFile()) return false;
        auto target = file;
        tidyPeaks();
        // (2026-11-14, review W11) Cmd+S no longer stops to draw the picture: the one taken during the work (with each
        // backup, while nothing plays) is used; a new one only when there is none yet
        auto preview = takePreview (true, quitting || lastPicture.isValid());
        return writeInBackground (target, true, [this, target] (bool ok)
        {
            if (! ok)
            {
                // the state was marked saved when it was copied; the write failed, so it is unsaved again
                // (else quitting would not ask, and the work would be lost)
                if (edit != nullptr && target == file) { edit->markAsChanged(); sendChangeMessage(); }
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save failed",
                                                   "The project could not be written to\n" + target.getFullPathName() + "\n\nCheck the drive, then save again (or Save As).");
            }
            else if (onSaved) onSaved();
        }, preview);
    }

    //==============================================================================
    // The facts at the end of the file. Quick Look (a picture of the arrangement and 30 s of the mix rendered through
    // every plug-in after each save) was taken out (user, 2026-11-11: the DAW felt heavy); a save now writes only
    // the project and these few bytes. An older project's picture and sound are dropped at its next save.
    Preview takePreview (bool withPicture = false, bool usePictureTakenBefore = false)
    {
        Preview p;
        if (edit == nullptr) return p;
        if (withPicture && usePictureTakenBefore)
        {
            p.picture = lastPicture;
            withPicture = false;
        }
        // (user 2026-11-12 23:49-23:50) the Startup window's cards: a small picture of the tracks again - made on a save
        // the user makes (not on the backups), no Quick Look, no sound; turned into JPEG on the writer thread
        if (withPicture && snapshotForPreview)
        {
            const auto t0 = Time::getMillisecondCounterHiRes();
            const bool wasClean = ! edit->hasChangedSinceSaved();
            p.picture = snapshotForPreview();
            lastPicture = p.picture;
            if (wasClean) edit->resetChangedStatus();
            PerfLog::write ("SAVE picture: " + String (roundToInt (Time::getMillisecondCounterHiRes() - t0)) + " ms");
        }
        auto& ts = edit->tempoSequence;
        {
            auto bpm = ts.getTempoAt (te::TimePosition()).getBpm();
            p.info.set ("tempo", std::abs (bpm - std::round (bpm)) < 0.05 ? String ((int) std::round (bpm)) : String (bpm, 1));
        }
        auto& sig = ts.getTimeSigAt (te::TimePosition());
        p.info.set ("sig", String (sig.numerator.get()) + "/" + String (sig.denominator.get()));
        p.info.set ("key", edit->state.getProperty ("maxKey").toString());
        int tracks = 0;
        for (auto t : te::getAllTracks (*edit))
            if (! t->isMasterTrack() && ! t->isTempoTrack() && ! t->isMarkerTrack() && ! t->isChordTrack() && ! t->isArrangerTrack()) ++tracks;
        p.info.set ("tracks", tracks);
        p.info.set ("length", edit->getLength().inSeconds());
        p.info.set ("saved", String (Time::currentTimeMillis()));   // ms since 1970
        return p;
    }

    // (any thread) the facts, put at the end of the project's tree (an older element - with its picture and sound - goes)
    static void putPreview (ValueTree& root, const Preview& p)
    {
        root.removeChild (root.getChildWithName (previewID), nullptr);
        if (p.info.isEmpty()) return;
        ValueTree v (previewID);
        for (auto& nv : p.info) v.setProperty (nv.name, nv.value, nullptr);
        if (p.picture.isValid())                           // at most 900 px wide, JPEG: a few tens of KB
        {
            auto pic = p.picture;
            if (pic.getWidth() > 900) pic = pic.rescaled (900, jmax (1, pic.getHeight() * 900 / pic.getWidth()), Graphics::highResamplingQuality);
            MemoryOutputStream jpg; JPEGImageFormat fmt; fmt.setQuality (0.85f);
            if (fmt.writeImageToStream (pic, jpg)) v.setProperty ("image", Base64::toBase64 (jpg.getData(), jpg.getDataSize()), nullptr);
        }
        root.appendChild (v, nullptr);
    }

    bool saveAs (const File& f)
    {
        auto target = f.withFileExtension ("maxs");
        target.getParentDirectory().createDirectory();
        waitForWrites();          // (2026-11-14, review D10: a queued older write never lands on top of this one)
        // (2026-11-14, review D1) the file must exist before the relative paths are made from it: JUCE treats a path that
        // does not exist as a folder, so "Song/Audio/x.wav" was written as "../Audio/x.wav" and was missing on reopen
        const bool madeTarget = ! target.existsAsFile() && target.create().wasOk();
        // the clips' audio paths: found from the old place, written again from the new one (relative inside the
        // project folder, absolute outside it); then recordings and collected audio go to the new folder too
        const auto oldBase = editRef != nullptr ? *editRef : file;
        // (2026-12-26, session-1) another file = another project: an ID of its own. Frozen tracks are kept by it, so two songs
        // with the same ID played each other's frozen vocal. The frozen files made so far come along
        const auto oldID = edit->getProjectItemRef();
        const auto oldTemp = edit->getTempDirectory (false);
        if (target != file)
        {
            edit->setProjectItemRef (te::ProjectItemRef (te::ProjectItemID::createNewID (te::ProjectID {})));
            edit->setTempDirectory (File());
            for (auto& fz : oldTemp.findChildFiles (File::findFiles, false, "*.freeze"))
                if (! fz.copyFileTo (edit->getTempDirectory (true).getChildFile (fz.getFileName())))
                {
                    // (no room for them: it stays as it was, else the frozen tracks would be silent)
                    const auto newTemp = edit->getTempDirectory (false);
                    if (newTemp != oldTemp && newTemp.getFileName().startsWith ("edit_")) newTemp.deleteRecursively();
                    edit->setProjectItemRef (oldID);
                    edit->setTempDirectory (oldTemp);
                    break;
                }
        }
        // (2026-11-14, review D5) the takes too (comp lanes, take 1 of Match to Reference): their paths stayed relative to the
        // old place, so after Save As into another folder they went missing
        std::vector<std::pair<ValueTree, File>> sources;
        for (auto t : te::getAudioTracks (*edit))
            for (auto c : t->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    if (auto af = w->getSourceFileReference().getFile(); af != File()) sources.push_back ({ w->state, af });
                    for (auto take : w->state.getChildWithName (te::IDs::TAKES))
                        if (take.hasProperty (te::IDs::source))
                            if (auto tf = te::SourceFileReference (*edit, take, te::IDs::source).getFile(); tf != File()) sources.push_back ({ take, tf });
                }
        if (editRef != nullptr) *editRef = target;
        for (auto& [tree, af] : sources)
            tree.setProperty (te::IDs::source, te::SourceFileReference::findPathFromFile (*edit, af, af.isAChildOf (target.getParentDirectory())), nullptr);
        if (! writeTo (target, true, takePreview (true)))
        {
            if (editRef != nullptr) *editRef = oldBase;
            edit->setProjectItemRef (oldID);
            edit->setTempDirectory (oldTemp);
            for (auto& [tree, af] : sources)
                tree.setProperty (te::IDs::source, te::SourceFileReference::findPathFromFile (*edit, af, af.isAChildOf (oldBase.getParentDirectory())), nullptr);
            if (madeTarget && target.getSize() == 0) target.deleteFile();     // (the empty file made above)
            return false;
        }
        if (editOldBases != nullptr && oldBase != File() && oldBase != target) editOldBases->add (oldBase);      // (session-12)
        if (edit->getProjectItemRef() != oldID && edit->getTempDirectory (false).isDirectory()) edit->restartPlayback();   // (the frozen tracks play from their new place)
        file = target;
        lastSaveFailed = false;
        recoveryFile().deleteFile();      // (2026-12-24) it belonged to the old name: after a crash it was offered over this newer file
        takeProjectLock();
        tidyPeaks();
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
        if (name.contains ("-v") && m.containsOnly ("0123456789") && m.isNotEmpty())
        {
            n = m.getIntValue();
            base = name.upToLastOccurrenceOf ("-v", false, false);
        }
        File f;
        do { f = file.getSiblingFile (base + "-v" + String (++n).paddedLeft ('0', 2) + ".maxs"); } while (f.exists());
        return saveAs (f);
    }

    // (2026-12-26, session-19) the file of a template; File() for a name that is empty
    static File templateFile (const String& name)
    {
        const auto n = File::createLegalFileName (name.trim()).trim();
        return n.isEmpty() || n.startsWithChar ('.') ? File() : Settings::templatesDir().getChildFile (n + ".maxs");
    }
    // (2026-12-26, app7-6) how many audio files (clips, takes, samplers) a template of this song would need where they are now
    int audioFilesInUse()
    {
        if (edit == nullptr) return 0;
        std::set<String> files;
        auto note = [&files] (const File& f) { if (f.existsAsFile() && ! f.isAChildOf (Settings::appDataDir())) files.insert (f.getFullPathName()); };
        for (auto t : te::getAudioTracks (*edit))
            for (auto c : t->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    note (w->getOriginalFile());
                    for (auto take : w->state.getChildWithName (te::IDs::TAKES))
                        if (take.hasProperty (te::IDs::source)) note (te::SourceFileReference (*edit, take, te::IDs::source).getFile());
                }
        eachSamplerFile (*edit, [&note] (const File& f, const std::function<void (const File&)>&) { note (f); });
        return (int) files.size();
    }

    bool saveAsTemplate (const String& name)
    {
        auto f = templateFile (name);
        if (f == File()) return false;
        waitForWrites();
        // (2026-12-24) the audio's paths whole: they were relative to this song and not found from the Templates folder
        flushTimed ("template");
        auto tree = edit->state.createCopy();
        if (editRef != nullptr) absoluteSources (tree, *editRef);
        tree.setProperty (baseFileID, f.getFullPathName(), nullptr);
        putPreview (tree, takePreview (true, lastPicture.isValid()));       // (2026-12-26, c5-12) its card: the song as it is now
        if (auto xml = tree.createXml()) return xml->writeTo (f);
        return false;
    }

    bool newFromTemplate (const File& tmpl)
    {
        if (edit != nullptr && edit->isRendering()) return false;
        if (! tmpl.existsAsFile()) return false;
        // (2026-12-23) the same way as openProject: the progress panel, the old project's plug-ins go first, the load is
        // written to the log, and what did not load gets its second try
        PerfLog::Activity act ("new from template");
        const auto t0 = Time::getMillisecondCounterHiRes();
        PerfLog::PluginLoads::get().begin();
        struct Loads { const File& f; double t0; ~Loads() { if (auto pl = PerfLog::PluginLoads::get().end(); pl.isNotEmpty()) PerfLog::write ("OPEN " + pl);
                                                            PerfLog::write ("OPEN template " + f.getFileName() + ": " + String (roundToInt (Time::getMillisecondCounterHiRes() - t0)) + " ms"); } } loads { tmpl, t0 };
        if (beginWait) beginWait ("New from " + tmpl.getFileNameWithoutExtension(), "Reading the template, loading its plug-ins");
        struct End { std::function<void()>& f; ~End() { if (f) f(); } } end { endWait };
        if (tmpl.getSize() == 0) return false;
        leaveHeavyProject();
        waitForWrites();
        // (2026-12-26, session-1) an ID of its own, not the template's: songs from one template shared their frozen tracks
        auto newEdit = makeEdit (te::loadEditFromFile (engine, tmpl, te::ProjectItemID::createNewID (te::ProjectID {})), tmpl);
        if (newEdit == nullptr) return false;
        setEdit (std::move (newEdit), {});
        recoveryFile().deleteFile();
        markSaved();
        warnMissingMedia();
        retryUnloadedPlugins();
        return true;
    }

    bool hasChanged() const
    {
        return edit != nullptr && (changed.sinceSave || edit->hasChangedSinceSaved());
    }

    StringArray getRecent() const
    {
        StringArray a; a.addTokens (Settings::get().getValue ("recent"), "\n", {}); a.removeEmptyStrings();
        const int most = jmax (0, Prefs::choice ("recent.count"));      // (2026-12-26, render-settings-33: a smaller number acts at once)
        if (a.size() > most) a.removeRange (most, a.size() - most);
        return a;
    }

    //==============================================================================
    // Backups
    int backupMinutes() const           { return Settings::get().getIntValue ("backupMinutes", 5); }
    void setBackupMinutes (int m)       { Settings::get().setValue ("backupMinutes", m); }

    File backupDirForProject() const
    {
        // (2026-12-26, app7-2) not when the song's folder was moved or renamed: the old one was made again, and Cmd+S then saved into it
        if (hasFile() && file.getParentDirectory().isDirectory()) { auto d = file.getParentDirectory().getChildFile ("Backups"); d.createDirectory(); return d; }
        return Settings::unsavedBackupDir();
    }

    // (2026-12-26, session-17) done: whether it is on the disk
    void backupNow (std::function<void (bool)> done = {})
    {
        if (edit == nullptr) { if (done) done (false); return; }
        // the Startup card's picture kept fresh during the work (a quit uses it), only when nothing plays (about 30 ms)
        if (snapshotForPreview && ! edit->getTransport().isPlaying() && ! edit->getTransport().isRecording()
             && ! ModifierKeys::currentModifiers.isAnyMouseButtonDown())          // (not in the middle of a drag)
        {
            const bool wasClean = ! edit->hasChangedSinceSaved();
            if (auto img = snapshotForPreview(); img.isValid()) lastPicture = img;
            if (wasClean) edit->resetChangedStatus();
        }
        auto stamp = Time::getCurrentTime().formatted ("%d.%m.%Y_%H-%M-%S");
        auto f = backupDirForProject().getChildFile (getTitle() + "_" + stamp + ".maxs");
        // one copy of the state for both files (288: it was asked for twice - every plug-in's state, on the screen's thread)
        writeInBackground (f, false, std::move (done), {}, "backup", recoveryFile());
        lastRecovery = Time::getCurrentTime();
        pruneBackups (backupDirForProject(), jlimit (1, 500, Settings::get().getIntValue ("backups.keep", 50)), getTitle() + "_");
    }

    // (2026-12-26, session-18) a backup of the open song, not of another one in the same folder ("Song" / "Song_2" / "Song-v02")
    bool isBackupOfThis (const File& f) const
    {
        const auto n = f.getFileNameWithoutExtension(), prefix = getTitle() + "_";
        if (! n.startsWith (prefix)) return false;
        const auto rest = n.substring (prefix.length());
        return rest == "previous" || (rest.length() == 19 && rest.containsOnly ("0123456789._-"));
    }

    // Restore after a crash: the recovery copy opened against the folder it was made from, saved back to its own
    // project (an untitled session stays untitled) - never to the hidden recovery file itself
    File recoveryProject() const
    {
        auto st = te::loadEditFromFile (const_cast<te::Engine&> (engine), recoveryFile(), te::ProjectItemID {});
        auto b = baseFileOf (st);
        // (2026-12-24: a song started from a template is still untitled - saving it must not write over the template)
        // (2026-12-26, session-5: also while its drive is not plugged in - it had lost its name)
        return b != File() && ! isNoProject (b) ? b : File();
    }
    // the folder of the crashed song when it is not there now (its drive is not plugged in); File() when all is well
    File recoveryFolderMissing() const
    {
        const auto b = recoveryProject();
        return b != File() && ! b.getParentDirectory().isDirectory() ? b.getParentDirectory() : File();
    }
    bool openRecovery()
    {
        const auto rf = recoveryFile();
        if (! rf.existsAsFile()) return false;
        waitForWrites();
        auto state = te::loadEditFromFile (engine, rf, storedID (rf));
        if (! state.isValid()) return false;
        // (2026-12-26, session-5) the place it was made from, also when it is not there now: the recovery file itself was taken,
        // and the next save wrote that wrong place into every clip
        const auto base = baseFileOf (state) != File() ? baseFileOf (state) : rf;
        const auto keepAs = recoveryProject();
        auto newEdit = makeEdit (state, base);
        if (newEdit == nullptr) return false;
        setEdit (std::move (newEdit), keepAs);
        edit->markAsChanged(); changed.sinceSave = true;
        sendChangeMessage();
        warnMissingMedia();
        return true;
    }

    // (2026-12-22) what changed since the last save / recovery copy / backup, each on its own: the engine has one mark, taken off only
    // by a save, so an untouched project was written again every 2 minutes, every plug-in asked for its state each time
    struct Changed { bool sinceSave = false, sinceRecovery = false, sinceBackup = false; } changed;
    void noteChanges()
    {
        if (edit == nullptr || ! edit->hasChangedSinceSaved()) return;
        edit->resetChangedStatus();
        changed = { true, true, true };
    }
    void writeRecoveryNow()
    {
        noteChanges();
        writeInBackground (recoveryFile(), false, {}, {}, "recovery copy");
        if (edit != nullptr) edit->resetChangedStatus();        // (collecting the plug-ins' states is not a change)
        changed.sinceRecovery = false;
        lastRecovery = Time::getCurrentTime();
    }

    // the plug-ins' states into the edit (what a save asks every plug-in for); the first time in a run each plug-in is
    // timed on its own, so the log shows which one holds the screen
    std::function<void()> onBeforeWrite;        // (2026-12-26, arrange-14) the arrange puts its view (heights, closed folders, zoom) into the edit
    void flushTimed (const char* what)
    {
        if (onBeforeWrite) onBeforeWrite();
        const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);      // (2026-12-24: a copy emptied Redo)
        if (! timedPluginsOnce)
        {
            timedPluginsOnce = true;
            StringArray slow;
            for (auto p : te::getAllPlugins (*edit, false))
            {
                const auto a = Time::getMillisecondCounterHiRes();
                p->flushPluginStateToValueTree();
                const auto ms = Time::getMillisecondCounterHiRes() - a;
                if (ms >= 5.0) slow.add (p->getName() + " " + String (roundToInt (ms)) + " ms");
            }
            PerfLog::write (String ("SAVE ") + what + ": plug-in states over 5 ms: " + (slow.isEmpty() ? String ("none") : slow.joinIntoString (", ")));
        }
        edit->flushState();
    }
    bool timedPluginsOnce = false;
    Time lastRecovery = Time::getCurrentTime();

    // Recovery: a lock file that survives only when the app crashed
    File recoveryFile() const           { return Settings::appDataDir().getChildFile ("recovery" + sessionTag() + ".maxs"); }
    // (2026-11-14, review D3 / W5) what to offer after a crash: the recovery copy only when it is newer than the project it
    // belongs to (a project saved after the copy was made is the newer state); else the project, else the last recent one
    File bestRecoverySource (const StringArray& recent) const
    {
        const auto rf = recoveryFile();
        if (rf.existsAsFile())
        {
            const auto rp = recoveryProject();
            if (rp.existsAsFile() && rp.getLastModificationTime() >= rf.getLastModificationTime()) return rp;
            return rf;
        }
        return ! recent.isEmpty() && File (recent[0]).existsAsFile() ? File (recent[0]) : File();
    }
    // a crashed session's recovery copy is kept aside first (Recovered/), so nothing done after the start can overwrite it
    void keepCrashRecovery() const
    {
        const auto rf = recoveryFile();
        if (! previousSessionCrashed || ! rf.existsAsFile()) return;
        auto dir = Settings::appDataDir().getChildFile ("Recovered");
        dir.createDirectory();
        rf.copyFileTo (dir.getChildFile ("recovery_" + rf.getLastModificationTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".maxs"));
        auto old = dir.findChildFiles (File::findFiles, false, "recovery_*.maxs");
        std::sort (old.begin(), old.end(), [] (const File& a, const File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = 20; i < old.size(); ++i) old.getReference (i).deleteFile();
    }
    bool crashedLastTime() const        { return previousSessionCrashed; }
    // (2026-12-26, session-4) this run has written its own recovery copy: it is not the crashed song's any more (that one is in Recovered)
    bool recoveryIsOurs = false;

    // (2026-11-14, review D11) after a crash: audio files written in the project folder (or the unsaved project's
    // recording folder) after `since` that the open project does not use - takes recorded after the last copy
    Array<File> orphanedRecordings (Time since) const
    {
        Array<File> out;
        if (edit == nullptr) return out;
        String refs;
        std::function<void (const ValueTree&)> walk = [&] (const ValueTree& v)
        {
            for (int i = 0; i < v.getNumProperties(); ++i) if (v[v.getPropertyName (i)].isString()) refs << v[v.getPropertyName (i)].toString().toLowerCase() << "\n";
            for (const auto& c : v) walk (c);
        };
        walk (edit->state);
        Array<File> dirs;
        if (hasFile()) dirs.add (file.getParentDirectory());
        dirs.add (engine.getTemporaryFileManager().getTempDirectory());
        static const StringArray exts { ".wav", ".aif", ".aiff", ".flac", ".caf", ".w64" };
        for (auto& d : dirs)
            for (auto& f : d.findChildFiles (File::findFiles, true))
                if (exts.contains (f.getFileExtension().toLowerCase()) && f.getLastModificationTime() > since - RelativeTime::seconds (5.0)
                     && f.getSize() > 4096 && ! refs.contains (f.getFileName().toLowerCase())
                     && ! f.getFullPathName().contains ("/Bounced") && ! f.getFullPathName().contains ("/_to_delete"))
                    out.add (f);
        return out;
    }

    //==============================================================================
    // Audio / MIDI devices: everything plug-and-play
    // (2026-12-26, c5-9) switched off in Settings > MIDI inputs: stays off (every device change and start put it on again)
    static StringArray midiInputsOff() { return StringArray::fromLines (Settings::get().getValue ("midi.off")); }
    static void setMidiInputOff (const String& name, bool isOff)
    {
        auto a = midiInputsOff(); a.removeEmptyStrings(); a.removeString (name);
        if (isOff) a.add (name);
        Settings::get().setValue ("midi.off", a.joinIntoString ("\n"));
    }
    void enableAllMidiInputs()
    {
        const auto off = midiInputsOff();
        auto& dm = engine.getDeviceManager();
        for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
            if (auto mi = dm.getMidiInDevice (i))
            {
                if (mi->getName() == chordPadsInput() && ! chordPadsOpen()) continue;       // (2026-12-26, midi-22: only while its window is open)
                mi->setEnabled (! off.contains (mi->getName()));
                mi->setMonitorMode (te::InputDevice::MonitorMode::on);   // keyboard is always heard on the selected instrument
            }
        applyMidiRecordMode();
    }
    // (2026-12-26, midi-22) the Chord Pads window as a MIDI input of its own: what is played there is recorded like a keyboard
    static String chordPadsInput() { return "Max Chord Pads"; }
    static bool& chordPadsOpen()   { static bool b = false; return b; }

    // (2026-12-26, midi-44) MIDI recorded in a cycle or over a clip: merged (as before), a take of its own for every pass, or in its place
    void applyMidiRecordMode()
    {
        const int mode = Prefs::choice ("rec.midiOver");
        auto& dm = engine.getDeviceManager();
        for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
            if (auto mi = dm.getMidiInDevice (i)) { mi->mergeRecordings = mode == 0; mi->replaceExistingClips = mode == 2; }
    }

    // Route all MIDI inputs to the given track (so playing the keyboard plays the selected instrument)
    void routeMidiTo (te::AudioTrack* t)
    {
        if (edit == nullptr || t == nullptr) return;
        // (2026-12-26, session-21) the inputs cannot move during a recording: the keyboard follows when it has ended
        // (followSelectionWithMidi). It was noted as moved, so it stayed on the old instrument for good
        if (edit->getTransport().isRecording()) return;
        midiTarget = t->itemID;
        edit->getTransport().ensureContextAllocated();
        // (2026-12-22, the user: "selecting was slow") a selection is not an edit: the routing is not put on the undo
        // list (Undo after a click took back the routing instead of the last edit), and the playback graph is built
        // again only when a MIDI input really changed its target - with no keyboard connected a click on an
        // instrument track rebuilt the whole graph for nothing
        bool changed = false;
        for (auto instance : edit->getAllInputDevices())
        {
            if (instance->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice || (chordPadsOpen() && instance->getInputDevice().getName() == chordPadsInput()))
            {
                const auto targets = instance->getTargets();
                if ((surfacePort().isNotEmpty() && instance->getInputDevice().getName() == surfacePort())
                    || surfacePorts().contains (instance->getInputDevice().getName()))
                {
                    for (auto id : targets) { [[maybe_unused]] auto r = instance->removeTarget (id, nullptr); changed = true; }
                    continue;
                }
                if (targets.size() == 1 && targets.getFirst() == t->itemID) continue;       // already there
                // (session-21) a track armed by the user is armed again when the keyboard comes back to it
                for (auto id : targets) if (id != t->itemID && instance->isRecordingEnabled (id)) midiArmed.insert (id.getRawID());
                [[maybe_unused]] auto res = instance->setTarget (t->itemID, true, nullptr, 0);
                if (midiArmed.count (t->itemID.getRawID()) > 0) instance->setRecordingEnabled (t->itemID, true);
                changed = true;
            }
        }
        if (changed) midiArmed.erase (t->itemID.getRawID());
        if (changed) edit->restartPlayback();
    }
    std::set<uint64> midiArmed;
    // (session-21) after a recording: the keyboard goes to the instrument selected meanwhile
    void followSelectionWithMidi()
    {
        if (auto* at = selectedAudioTrack(); at != nullptr && midiTarget != at->itemID && TrackHelpers::findInstrument (at) != nullptr) routeMidiTo (at);
    }

    std::function<void (const File& dir)> onBackupFailed;
    bool backupsFailing = false;
    std::function<void (const String&)> onDevicesChanged;
    // called synchronously before the current Edit is destroyed: every view must drop
    // its track / clip / plugin / parameter references, or they would dangle (crash)
    std::function<void()> onEditAboutToChange;

    // (2026-11-14, review D9) a lock beside the project (.<name>.maxs.lock: host, pid, since): a second Max Studio - on
    // this Mac or another one using the same drive - opening it is warned that saving there overwrites the other's work
    std::function<void (const String& who)> onProjectInUse;
    File projectLock;
    static String lockHost() { return SystemStats::getComputerName(); }
    void releaseProjectLock()
    {
        if (projectLock != File())
        {
            StringArray a; a.addLines (projectLock.loadFileAsString());
            if (a[0] == lockHost() && a[1].getIntValue() == (int) ::getpid()) projectLock.deleteFile();
            projectLock = File();
        }
    }
    void takeProjectLock()
    {
        releaseProjectLock();
        if (! hasFile()) return;
        auto lock = file.getSiblingFile ("." + file.getFileName() + ".lock");
        if (lock.existsAsFile())
        {
            StringArray a; a.addLines (lock.loadFileAsString());
            const bool sameHost = a[0] == lockHost();
            const int pid = a[1].getIntValue();
            const bool otherAlive = sameHost ? (pid > 0 && pid != (int) ::getpid() && ::kill (pid, 0) == 0) : a[0].isNotEmpty();
            // another host's lock older than 2 days is taken as left over from a crash
            const auto since = Time::fromISO8601 (a[2]);
            const bool stale = ! sameHost && Time::getCurrentTime() - since > RelativeTime::days (2.0);
            if (otherAlive && ! stale && onProjectInUse)
            {
                auto who = (sameHost ? String ("another Max Studio on this Mac") : "Max Studio on \"" + a[0] + "\"") + " (since " + since.toString (true, true, false) + ")";
                MessageManager::callAsync ([this, who, serial = editSerial] { if (serial == editSerial && onProjectInUse) onProjectInUse (who); });
            }
        }
        lock.replaceWithText (lockHost() + "\n" + String ((int) ::getpid()) + "\n" + Time::getCurrentTime().toISO8601 (true) + "\n");
        projectLock = lock;
    }
    te::EditItemID midiTarget;

private:
    std::unique_ptr<te::Edit> edit;
public:
    // goes up with every project opened / made: a background job compares it, not the Edit's address (a new Edit
    // can be made at the old one's address)
    uint64 editSerial = 0;
private:
    std::unique_ptr<te::SelectionManager> selection;
    std::unique_ptr<PatternModel> patterns;
    File file;
    Time lastBackup = Time::getCurrentTime();
    bool savedSinceBackup = false;
    // (2026-12-26, app7-4) a second copy of the app beside a running one: no word of a crash, and the first one's lock and recovery copy are left
    // alone (it uses names of its own). The system lets go of this lock by itself when the app ends, also in a crash
    struct OneSession
    {
        InterProcessLock lock { "MaxStudioSession" };
        const bool first = lock.enter (0);
        ~OneSession() { if (first) lock.exit(); }
    };
    static bool firstSession() { static OneSession one; return one.first; }
    static String sessionTag() { return firstSession() ? String() : "-" + String ((int) ::getpid()); }
    File lockFile { Settings::appDataDir().getChildFile ("session" + sessionTag() + ".lock") };
    bool previousSessionCrashed = lockFile.existsAsFile();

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

    String setEditSplit;       // (291) where setEdit's time went, for perf.log's OPEN line
    // (review A2) tracks and clips of the project that is going which some window or job still holds: when that let go later, the
    // object died after its project (the crash of 0.1.138 - 0.1.143). They are named in perf.log and never freed: a few kB
    // lost instead of a crash, and the holder is known. Everything that holds one lets go in onEditAboutToChange.
public:
    StringArray lastHeld;
private:
    void guardHolders()
    {
        lastHeld.clear();
        if (edit == nullptr) return;
        edit->getTransport().freePlaybackContext();         // (the playback graph holds clips and tracks too: it goes first)
        auto& names = lastHeld;
        auto check = [&] (auto* o, int own, const String& what)
        {
            if (o->getReferenceCount() <= own) return;
            names.add (what + " (" + String (o->getReferenceCount() - own) + ")");
            o->incReferenceCount();
        };
        for (auto t : te::getAllTracks (*edit))
        {
            if (auto ct = dynamic_cast<te::ClipTrack*> (t)) for (auto c : ct->getClips()) check (c, clipOwn, "clip " + c->getName());
            check (t, trackOwn, "track " + t->getName());
        }
        if (! names.isEmpty())
            PerfLog::write ("HELD after the project was closed (" + String (names.size()) + "): " + names.joinIntoString (", ", 0, 12));
    }
    static constexpr int trackOwn = 1, clipOwn = 1;       // (the edit's own list; measured by the test "holders")

    void setEdit (std::unique_ptr<te::Edit> newEdit, const File& f)
    {
        SplitHold::end();
        editRef = nextRef;
        editOldBases = nextOldBases;
        midiArmed.clear();
        if (newEdit != nullptr) useSincResampling (*newEdit);
        if (edit != nullptr)
        {
            edit->getTransport().stop (false, true);
            if (onEditAboutToChange) onEditAboutToChange();
            lastSaveFailed = false;      // (2026-12-26, session-29) the song that could not be saved was given up: the next clean quit is clean
            engine.getExternalControllerManager().detachFromEdit (edit.get());
            if (selection) engine.getExternalControllerManager().detachFromSelectionManager (selection.get());
        }

        soloSends = nullptr;
        idleTracks = nullptr;
        autoFades = nullptr;
        selectedTrack = nullptr;
        midiTarget = {};
        patterns = nullptr;
        if (selection) selection->removeChangeListener (&selectionForward);
        selection = nullptr;
        MaxUIBehaviour::focusedEdit = nullptr; LiveEdit::current = nullptr;
        const auto tClose = Time::getMillisecondCounterHiRes();
        guardHolders();
        changed = {};
        edit = std::move (newEdit);                       // (the old project, its plug-ins, go here)
        setEditSplit = "closing the old project " + String (roundToInt (Time::getMillisecondCounterHiRes() - tClose)) + " ms";
        ++editSerial; ++LiveEdit::serial;
        MaxUIBehaviour::focusedEdit = edit.get(); LiveEdit::current = edit.get();
        Prefs::S().setProjectState (edit->state);         // this project's own settings (pan law, metronome...)
        UiPulse::get().follow (edit->state);              // every panel follows a change in the same frame
        edit->getTransport().addChangeListener (&UiPulse::get());
        file = f;
        audioSeen.clear();
        lastPicture = {};                                 // (the Startup card's picture was the other project's)
        takeProjectLock();
        selection = std::make_unique<te::SelectionManager> (engine);
        selection->addChangeListener (&selectionForward);       // (290) clip / track / note selections reach selectionChanged's listeners
        selection->editViewID = 1;
        patterns = std::make_unique<PatternModel> (*edit);
        if (f.existsAsFile()) MessageManager::callAsync ([this, serial = editSerial] { if (serial == editSerial) tidyPeaks(); });

        // tracks still in an older palette colour take its new version (the project stays "unchanged")
        {
            const bool wasClean = ! edit->hasChangedSinceSaved();
            for (auto t : te::getAllTracks (*edit))
                if (auto c = t->getColour(); ! c.isTransparent())
                    if (auto nc = TrackPalette::updatedColour (c); nc != c) t->setColour (nc);
            for (auto t : te::getAudioTracks (*edit))                   // (clips given a colour of their own)
                for (auto cl : t->getClips())
                    if (cl->state.hasProperty (te::IDs::colour))
                        if (auto c = cl->getColour(); ! c.isTransparent())
                            if (auto nc = TrackPalette::updatedColour (c); nc != c) cl->setColour (nc);
            if (wasClean) edit->resetChangedStatus();
        }

        // master metering / monitoring utility always sits at the very end of the master chain
        {
            auto& ml = edit->getMasterPluginList();
            if (ml.findFirstPluginOfType<MonitorPlugin>() == nullptr)
                if (auto mp = edit->getPluginCache().createNewPlugin (MonitorPlugin::xmlTypeName, {}))
                    ml.insertPlugin (mp, -1, nullptr);
        }
        TrackHelpers::fixReturnOrder (*edit);     // bus effects after the bus's return
        // (user 2026-11-13: Play started somewhere else) a marquee is not kept between sessions: its start was saved in
        // the project and "Play from marquee" kept using it with no marquee on screen
        edit->state.removeProperty ("maxMarqueeStart", nullptr); edit->state.removeProperty ("maxMarqueeEnd", nullptr);
        LoudnessMeter::get().reset();
        engine.getExternalControllerManager().setCurrentEdit (edit.get(), selection.get());   // FaderPort / MCU follow this project
        edit->playInStopEnabled = true;
        {
            const auto tCtx = Time::getMillisecondCounterHiRes();
            edit->getTransport().ensureContextAllocated();     // the playback graph: every plug-in is prepared here
            setEditSplit << ", playback graph " << roundToInt (Time::getMillisecondCounterHiRes() - tCtx) << " ms";
        }
        soloSends = std::make_unique<SoloSends> (*edit);
        idleTracks = std::make_unique<IdleTracks> (*edit);
        autoFades = std::make_unique<AutoFades> (*edit);

        // make every track hear the inputs it is armed to
        sendChangeMessage();

        auto tracks = te::getAudioTracks (*edit);
        const auto tSel = Time::getMillisecondCounterHiRes();
        selectTrack (tracks.isEmpty() ? nullptr : tracks.getFirst());
        setEditSplit << ", first track selected (the views follow) " << roundToInt (Time::getMillisecondCounterHiRes() - tSel) << " ms";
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
                // a cut is not a new edge: the two halves of a clip that was split play on without a break, so the
                // cut point gets no fade (a fade out + in there was a short dip at every cut - heard as a tiny pause)
                bool joinedBefore = false, joinedAfter = false;
                {
                    auto parent = clip.getParent();
                    for (int i = 0; i < parent.getNumChildren(); ++i)
                    {
                        auto o = parent.getChild (i);
                        if (o == clip) continue;
                        if (EdgeFades::playsOn (o, clip)) joinedBefore = true;
                        if (EdgeFades::playsOn (clip, o)) joinedAfter = true;
                    }
                }
                // a one-shot (a drum hit, under 1.5 s) keeps its attack: no fade in (user 2026-12-14 05:53: a kick softened by the 5 ms)
                // (2026-12-26, render-settings-21) nor does a bounced or glued clip: its first sample is the first hit. (the mark is used once: later cuts get their fades)
                const bool oneShot = (double) clip.getProperty (te::IDs::length, 0.0) < 1.5 || clip.hasProperty ("maxNoFadeIn");
                const_cast<ValueTree&> (clip).removeProperty ("maxNoFadeIn", nullptr);
                // (2026-12-26, found by the monkey test) in the undo step that made the clip: written past it, a fade was lost by Undo + Redo when the
                // step itself had touched the fade (Insert Silence). Not when something is waiting for Redo: a new action would throw that away
                auto& undo = self->edit.getUndoManager();
                auto* um = undo.canRedo() || ! undo.canUndo() ? nullptr : &undo;
                if (! joinedBefore && ! oneShot && (double) clip.getProperty (te::IDs::fadeIn, 0.0) <= 0.0)  const_cast<ValueTree&> (clip).setProperty (te::IDs::fadeIn, Prefs::number ("edit.fadeMs") / 1000.0, um);
                if (! joinedAfter && (double) clip.getProperty (te::IDs::fadeOut, 0.0) <= 0.0) const_cast<ValueTree&> (clip).setProperty (te::IDs::fadeOut, Prefs::number ("edit.fadeMs") / 1000.0, um);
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

        void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
        {
            if (i == te::IDs::solo || i == te::IDs::mute || i == te::IDs::busNum || i == te::IDs::enabled) triggerAsyncUpdate();
            // Settings > Mixing > Exclusive solo: a newly soloed track un-solos the others (Cmd held = add)
            if (i == te::IDs::solo && (bool) v.getProperty (i) && Prefs::flag ("mix.soloExclusive") && ! adding
                && ! edit.getUndoManager().isPerformingUndoRedo() && ! edit.isLoading()
                && ! ModifierKeys::getCurrentModifiersRealtime().isCommandDown())
            {
                const int group = (int) v.getProperty ("maxGroup", 0);      // (2026-12-26, mixer-12) its own group is soloed with it
                for (auto* t : te::getAllTracks (edit))
                    if (t->state != v && t->isSolo (false) && (group == 0 || (int) t->state.getProperty ("maxGroup", 0) != group)) TrackSwitch::set (*t, te::IDs::solo, false);     // (2026-12-26, control-29: in the same undo step - Undo left the others silent)
            }
        }
        // (2026-12-26, mixer-17 / 26) several tracks soloed in one go: the later ones do not un-solo the first
        static inline bool adding = false;
        void valueTreeChildAdded (ValueTree&, ValueTree&) override { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { triggerAsyncUpdate(); }

        static void setIsolate (te::Track& t, bool on)
        {
            const bool mine = t.state.getProperty (autoID);
            if (on && ! t.isSoloIsolate (false)) { t.state.setProperty (te::IDs::soloIsolate, true, nullptr); t.state.setProperty (autoID, true, nullptr); }
            else if (! on && mine && ! SoloSafe::is (t)) { t.state.setProperty (te::IDs::soloIsolate, false, nullptr); t.state.removeProperty (autoID, nullptr); }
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
                for (auto* f : te::getTracksOfType<te::FolderTrack> (edit, true)) if (f->isSolo (true)) addSendsOf (*f);     // (2026-12-26, mixer-6) a folder bus has sends of its own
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
                                // (2026-12-26, app4-10) the folders above it only pass it on: made solo-safe they let all their tracks be heard
                                for (auto f = t->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack()) addSendsOf (*f);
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
            feedSoloedBuses (any);
        }

        // (2026-12-26, mixer-23) a soloed reverb / delay bus is heard with what feeds it: the tracks that its solo silences
        // keep running for their sends (te::Track::soloFeed); a muted track stays silent
        void feedSoloedBuses (bool any)
        {
            auto all = te::getAllTracks (edit);
            std::set<int> buses;
            auto addReturnsOf = [&buses] (te::Track& t)
            {
                bool added = false;
                for (auto* p : t.pluginList) if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p)) added = buses.insert (r->busNumber.get()).second || added;
                return added;
            };
            if (any) for (auto* t : te::getAudioTracks (edit)) if (t->isSolo (true)) addReturnsOf (*t);
            auto silenced = [] (te::Track& t) { return ! t.shouldBePlayed() && ! t.isMuted (true); };
            std::map<te::Track*, int> feed;
            for (bool grew = ! buses.empty(); grew;)
            {
                grew = false;
                for (auto* t : all)
                {
                    auto* folder = dynamic_cast<te::FolderTrack*> (t);
                    if ((folder == nullptr && dynamic_cast<te::AudioTrack*> (t) == nullptr) || ! silenced (*t)) continue;
                    if (feed[t] == 0)
                        for (auto* p : t->pluginList)
                            if (auto s = dynamic_cast<te::AuxSendPlugin*> (p); s != nullptr && s->isEnabled() && buses.count (s->getBusNumber()) > 0) { feed[t] = 1; grew = true; break; }
                    if (feed[t] == 0) continue;
                    if (addReturnsOf (*t)) grew = true;                 // (a bus in between: what is sent to it counts too)
                    for (auto* in : folder != nullptr ? folder->getAllSubTracks (true) : t->getInputTracks())
                        if (silenced (*in) && feed[in] < 2) { feed[in] = 2; grew = true; }
                }
            }
            for (auto* t : all) { auto it = feed.find (t); t->soloFeed = it != feed.end() ? it->second : 0; }
        }
    };
    std::unique_ptr<SoloSends> soloSends;

    //==============================================================================
    // Smart CPU: a track that cannot make a sound - no clips (arrange or clip slots), no input / record target, no
    // automation, and no send coming in from a track that is awake - leaves the audio engine (its plugins use no CPU).
    // It wakes as soon as it gets any of these (at once, also while playing); it only goes to sleep while the transport
    // is stopped, so playback never changes under you. Tracks the user switched off, folders and the master are left
    // alone. Marked "maxIdleSleep" (no undo step) so only our own are woken. Settings > Performance > "Idle tracks sleep".
    struct IdleTracks : private ValueTree::Listener, private AsyncUpdater, private Timer
    {
        explicit IdleTracks (te::Edit& e) : edit (e) { wakeRested(); edit.state.addListener (this); triggerAsyncUpdate(); startTimer (1000); }
        ~IdleTracks() override { edit.state.removeListener (this); }

        te::Edit& edit;
        static inline const Identifier sleepID { "maxIdleSleep" };
        // (302) first version: a track "resting" while stopped left the engine (te::IDs::process off) and Play woke it.
        // Measured: stopped load 12.7 % -> 1.3 %, but the graph rebuild at Play took 238 ms and dropped 2 buffers.
        // Replaced by the engine's silence gate (te::PluginSilenceGate, Settings > Performance "Rest tracks
        // while stopped"): nothing leaves the graph. Kept only to wake tracks a project was saved with.
        static inline const Identifier restID { "maxStopRest" };
        int changes = 0;                                       // (tests)

        void valueTreePropertyChanged (ValueTree&, const Identifier& i) override
        {
            if (i == te::IDs::busNum || i == te::IDs::enabled || i == Identifier ("maxTrackOff"))
                triggerAsyncUpdate();
        }
        void valueTreeChildAdded (ValueTree&, ValueTree&) override { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { triggerAsyncUpdate(); }
        void timerCallback() override
        {
            if (edit.isRendering()) return;        // (2026-11-14, review R4: nothing changes the engine while a render runs)
            handleAsyncUpdate();
            // (302) fewer audio threads while stopped and resting (Settings > Performance > Rest plug-ins while stopped)
            const bool stopped = ! edit.getTransport().isPlaying() && ! edit.getTransport().isRecording();
            const double now = Time::getMillisecondCounterHiRes();
            if (! stopped || stoppedSince < 0) stoppedSince = stopped ? now : -1.0;
            const bool light = stopped && te::PluginSilenceGate::enabled.load() && ! edit.isRendering()
                               && now - stoppedSince >= 1000.0 * (te::PluginSilenceGate::holdSeconds.load() + 1.0);
            setLight (edit.engine, light);
        }
        double stoppedSince = -1.0;

        static void setLight (te::Engine& engine, bool light)
        {
            // (2026-11-14, review P2) the audio thread count no longer changes with Play / Stop: changing it joined and
            // spawned the worker threads under the audio callback lock right when Play was pressed (a glitch at the
            // start). The pool is now made once; only the flag is kept (shown in the perf log).
            ignoreUnused (engine);
            MaxEngineBehaviour::stoppedLight = light;
        }

        // wake every rested track; true when one changed (the caller rebuilds the graph)
        bool wakeRested()
        {
            bool changed = false;
            for (auto* t : te::getAudioTracks (edit))
                if ((bool) t->state.getProperty (restID, false))
                {
                    t->state.removeProperty (restID, nullptr);
                    if (! (bool) t->state.getProperty ("maxTrackOff", false) && ! (bool) t->state.getProperty (sleepID, false))
                        t->state.setProperty (te::IDs::process, true, nullptr);
                    changed = true;
                }
            return changed;
        }
        int resting() const { int n = 0; for (auto* t : te::getAudioTracks (edit)) if ((bool) t->state.getProperty (restID, false)) ++n; return n; }

        static bool hasContent (te::AudioTrack& t)
        {
            if (! t.getClips().isEmpty()) return true;
            for (auto* slot : t.getClipSlotList().getClipSlots()) if (slot->getClip() != nullptr) return true;
            for (auto* p : t.pluginList)
                if (p->isAutomationNeeded()) return true;      // (an automated generator / filter sweep may sound)
            return false;
        }

        void handleAsyncUpdate() override
        {
            if (edit.isLoading()) return;
            if (edit.isRendering()) return;                 // (2026-12-26, code-16) the timer asks again after the render
            PerfLog::Activity act ("idle-track check");
            const bool on = Prefs::flag ("perf.sleepIdle");
            auto tracks = te::getAudioTracks (edit);
            std::set<te::AudioTrack*> awake;
            if (on)
            {
                for (auto* t : tracks) if (hasContent (*t)) awake.insert (t);
                for (auto* in : edit.getAllInputDevices())
                    for (auto id : in->getTargets())
                        for (auto* t : tracks) if (t->itemID == id) awake.insert (t);
                // (2026-12-26, mixer-3) the sends of the folder buses too: a reverb only a folder bus sends to went to sleep
                std::set<int> folderBuses;
                for (auto* f : te::getTracksOfType<te::FolderTrack> (edit, true))
                    for (auto* p : f->pluginList)
                        if (auto snd = dynamic_cast<te::AuxSendPlugin*> (p); snd != nullptr && snd->isEnabled()) folderBuses.insert (snd->getBusNumber());
                // a bus is awake when an awake track sends to it (and so on down a chain of buses)
                for (bool grew = true; grew;)
                {
                    grew = false;
                    std::set<int> buses = folderBuses;
                    for (auto* t : awake)
                        for (auto* p : t->pluginList)
                            if (auto snd = dynamic_cast<te::AuxSendPlugin*> (p); snd != nullptr && snd->isEnabled()) buses.insert (snd->getBusNumber());
                    for (auto* t : tracks)
                    {
                        if (awake.count (t) > 0) continue;
                        for (auto* p : t->pluginList)
                            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && buses.count (r->busNumber.get()) > 0) { awake.insert (t); grew = true; break; }
                    }
                    // (2026-11-14, review W4) a track whose output goes into another audio track keeps that one awake too
                    // (a bus fed by direct outputs went silent: it had no clips, input or return of its own)
                    std::vector<te::AudioTrack*> outs;
                    for (auto* t : awake)
                        if (auto* dst = t->getOutput().getDestinationTrack(); dst != nullptr && awake.count (dst) == 0) outs.push_back (dst);
                    for (auto* d : outs) { awake.insert (d); grew = true; }
                }
            }
            const bool stopped = ! edit.getTransport().isPlaying() && ! edit.getTransport().isRecording();
            bool changed = false;

            for (auto* t : tracks)
            {
                if ((bool) t->state.getProperty (restID, false)) continue;   // resting: woken by Play, not here
                const bool mine = (bool) t->state.getProperty (sleepID, false);
                const bool userOff = (bool) t->state.getProperty ("maxTrackOff", false);
                const bool shouldSleep = on && ! userOff && awake.count (t) == 0;
                if (shouldSleep && ! mine && stopped && t->isProcessing (false))
                {
                    t->state.setProperty (sleepID, true, nullptr);
                    t->state.setProperty (te::IDs::process, false, nullptr);
                    changed = true;
                }
                else if (! shouldSleep && mine)
                {
                    t->state.removeProperty (sleepID, nullptr);
                    if (! userOff) t->state.setProperty (te::IDs::process, true, nullptr);
                    changed = true;
                }
            }
            if (changed) { ++changes; edit.restartPlayback(); }
            placeMeters();
        }

        // (302) Settings > Mixing > Meters > "Track meters before the fader": each track's meter sits just before its
        // fader (shows what goes in, whatever the fader does) or just after it (what comes out, the default)
        void placeMeters()
        {
            if (edit.isLoading() || edit.isRendering()) return;
            const bool pre = Prefs::flag ("meter.preFader");
            for (auto* t : te::getAudioTracks (edit))
            {
                auto& list = t->pluginList;
                auto* vp = t->getVolumePlugin();
                auto* lm = t->getLevelMeterPlugin();
                if (vp == nullptr || lm == nullptr) continue;
                // the meter's reading: peak (default) or RMS, per track (right-click the meter)
                const auto want = (int) t->state.getProperty ("maxMeterMode", 0) == 1 ? te::LevelMeasurer::RMSMode : te::LevelMeasurer::peakMode;
                if (lm->measurer.getMode() != want) lm->measurer.setMode (want);
                const int vi = list.indexOf (vp), mi = list.indexOf (lm);
                if (vi < 0 || mi < 0 || (pre ? mi == vi - 1 : mi == vi + 1)) continue;
                te::Plugin::Ptr keep (lm);
                lm->removeFromParent();
                const int v2 = list.indexOf (vp);
                list.insertPlugin (keep, pre ? v2 : v2 + 1, nullptr);
            }
        }

        int sleeping() const { int n = 0; for (auto* t : te::getAudioTracks (edit)) if ((bool) t->state.getProperty (sleepID, false)) ++n; return n; }
    };
public:
    int sleepingTracks() const { return idleTracks != nullptr ? idleTracks->sleeping() : -1; }
    int restingTracks() const  { return idleTracks != nullptr ? idleTracks->resting() : -1; }
    void placeMetersNow()      { if (idleTracks != nullptr) idleTracks->placeMeters(); }

    // (302) before starting the transport. With the engine's silence gate nothing has to wake (Play is instant);
    // only tracks an older build saved while "resting" are brought back here.
    void wakeForPlay()
    {
        if (edit == nullptr || idleTracks == nullptr) return;
        if (idleTracks->wakeRested()) edit->getTransport().ensureContextAllocated (true);
        idleTracks->stoppedSince = -1.0;
        IdleTracks::setLight (engine, false);            // every audio thread back before the transport starts
    }
    static int pluginsGatedSoFar() { return te::PluginSilenceGate::gatedNow.load(); }
private:
    std::unique_ptr<IdleTracks> idleTracks;

    bool writeTo (const File& f, bool markAsSaved, const Preview& preview = {})
    {
        if (edit == nullptr) return false;
        if (onBeforeWrite) onBeforeWrite();
        { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true); edit->flushState(); }
        if (editRef != nullptr) edit->state.setProperty (baseFileID, editRef->getFullPathName(), nullptr);
        if (markAsSaved) keepPrevious (f, previousOf (f));      // (code-17)
        bool ok = false;
        if (! preview.info.isEmpty())
        {
            auto tree = edit->state.createCopy();
            wholeOldPaths (tree);
            putPreview (tree, preview);
            if (auto xml = tree.createXml()) ok = xml->writeTo (f);
        }
        else
        {
            te::EditFileOperations ops (*edit);
            ok = ops.writeToFile (f, false);
        }
        if (ok && markAsSaved) markSaved();
        return ok;
    }


public:
    void markSaved()
    {
        changed.sinceSave = changed.sinceRecovery = false;      // (the next backup still has something new)
        if (edit != nullptr) edit->resetChangedStatus();
        // (2026-12-26, app7-7) no change message: every view built itself again after each save, though only the "edited" mark is another one.
        // The window's title reads the mark on its own clock; who opens another project or file name sends the message itself
        UiPulse::poke();
    }
private:

    void addRecent (const File& f)
    {
        auto a = getRecent();
        a.removeString (f.getFullPathName());
        a.insert (0, f.getFullPathName());
        while (a.size() > jmax (0, Prefs::choice ("recent.count"))) a.remove (a.size() - 1);
        Settings::get().setValue ("recent", a.joinIntoString ("\n"));
        Settings::get().saveIfNeeded();
    }

    // only this project's own backups (title_date.maxs): several projects may share one folder (and its Backups)
    static void pruneBackups (const File& dir, int keep, const String& prefix)
    {
        auto files = dir.findChildFiles (File::findFiles, false, "*.maxs");
        // (2026-11-14, review W6 / D8) exactly <title>_dd.mm.yyyy_HH-MM-SS: "Song_" also matched "Song_2_14.11.2026_..."
        // so projects "Song" and "Song_2" in one folder deleted each other's backups
        auto isStamp = [] (const String& r)
        {
            if (r.length() != 19) return false;
            for (int i = 0; i < 19; ++i)
            {
                const auto ch = r[i];
                const bool sep = (i == 2 || i == 5) ? ch == '.' : i == 10 ? ch == '_' : (i == 13 || i == 16) ? ch == '-' : CharacterFunctions::isDigit (ch);
                if (! sep) return false;
            }
            return true;
        };
        files.removeIf ([&] (const File& f) { auto n = f.getFileNameWithoutExtension();
                                              return ! n.startsWith (prefix) || ! isStamp (n.substring (prefix.length())); });
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });
        // (2026-11-14, review D7) tiered: the newest `keep`, then one an hour for the last day, one a day for 30 days
        // (50 copies 5 minutes apart were only about 4 hours of history)
        const auto now = Time::getCurrentTime();
        std::set<int64> hours, days;
        for (int i = 0; i < files.size(); ++i)
        {
            if (i < keep) continue;
            const auto t = files.getReference (i).getLastModificationTime();
            const auto age = now - t;
            bool kept = false;
            if (age < RelativeTime::days (1.0))       kept = hours.insert (t.toMilliseconds() / 3600000).second;
            else if (age < RelativeTime::days (30.0)) kept = days.insert (t.toMilliseconds() / 86400000).second;
            if (! kept) files.getReference (i).deleteFile();
        }
    }

    void timerCallback() override
    {
        if (edit == nullptr) return;
        // (2026-11-13) never while a render runs: a backup / recovery copy asks every plug-in for its state while the
        // render is processing those plug-ins (renders made at 23:21 had copies at +19, +49, +79, +109 s)
        if (edit->isRendering()) return;
        // (288) backups and the recovery copy ask every plug-in for its state on the screen's thread: not while playing
        // or recording (they wait for the stop), unless the copy is 3 minutes old
        auto& tr = edit->getTransport();
        const bool busy = tr.isPlaying() || tr.isRecording();
        noteChanges();
        if (Time::getCurrentTime() - lastBackup >= RelativeTime::minutes (backupMinutes()))
        {
            if (busy && Time::getCurrentTime() - lastRecovery < RelativeTime::minutes (3)) return;
            lastBackup = Time::getCurrentTime();
            // (review D7) also when the project was saved since the last backup: who saves often got no backups at all
            if (changed.sinceBackup || savedSinceBackup)
            {
                savedSinceBackup = false;
                // (2026-12-26, session-17) one that could not be written is made again next time, and said once per outage
                backupNow ([this, serial = editSerial, dir = backupDirForProject()] (bool ok)
                {
                    if (serial != editSerial) return;
                    if (! ok)
                    {
                        savedSinceBackup = true;
                        if (! backupsFailing && onBackupFailed) onBackupFailed (dir);
                    }
                    backupsFailing = ! ok;
                });
                edit->resetChangedStatus();
                changed.sinceBackup = false;
            }
        }
        else
        {
            // (user 2026-11-13 23:39) the recovery copy every 2 minutes (it was every 30 s - every plug-in asked for its
            // state each time); still waits for a stop while playing unless it is 3 minutes old
            const auto sinceCopy = Time::getCurrentTime() - lastRecovery;
            if (changed.sinceRecovery && sinceCopy >= RelativeTime::minutes (2)
                 && (! busy || sinceCopy >= RelativeTime::minutes (3)))
                writeRecoveryNow();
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

        const double k = pm.beatScaleAt (te::TimePosition());                 // (2026-12-26, app3: written in quarter notes; 6/8 counts eighths)
        auto barLen = e.tempoSequence.toTime (te::BeatPosition::fromBeats (pm.patternLengthBeats (beatA)));
        pm.placePattern (beatA, te::TimePosition());
        pm.placePattern (beatA, barLen);
        pm.select (beatA[IDs::patternId].toString());

        // 808 instrument track
        auto bass = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        bass->setName ("808");
        bass->setColour (TrackPalette::instrument());
        bass->state.setProperty (IDs::trackIcon, "bass", nullptr);
        if (auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get()))
        {
            bass->pluginList.insertPlugin (*s, 0, nullptr);
            s->addSound (Factory::writeSample ("Bass808_wav", "808.wav").getFullPathName(), "808", 0.0, 0.0, 1.0f);
            s->setSoundParams (0, 29, 0, 127);
        }

        // (2026-12-26, app3-25) the starter was over full scale as delivered: the drums and the chords 6 dB down, their balance as it was
        TrackHelpers::setFolderLevelDb (*drums, -6.0f);

        // Synth track
        auto synth = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        synth->setName ("Synth");
        synth->setColour (TrackPalette::instrument());
        if (auto p = e.getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
            synth->pluginList.insertPlugin (p, 0, nullptr);
        if (auto v = synth->getVolumePlugin()) v->setVolumeDb (-6.0f);

        // a starter chord progression (Cm - Ab - Eb - Bb), editable in the piano roll (F7)
        {
            auto& ts = e.tempoSequence;
            auto clipRange = te::TimeRange (ts.toTime (tracktion::core::BeatPosition::fromBeats (0.0)),
                                            ts.toTime (tracktion::core::BeatPosition::fromBeats (16.0 * k)));
            if (auto mc = synth->insertMIDIClip (clipRange, nullptr))
            {
                mc->setName ("Chords");
                const int chords[4][3] = { { 60, 63, 67 }, { 56, 60, 63 }, { 63, 67, 70 }, { 58, 62, 65 } };
                for (int c = 0; c < 4; ++c)
                    for (auto n : chords[c])
                        mc->getSequence().addNote (n, tracktion::core::BeatPosition::fromBeats (c * 4.0 * k),
                                                   tracktion::core::BeatDuration::fromBeats (3.5 * k), 92, 0, nullptr);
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
        tr.setLoopRange ({ te::TimePosition(), e.tempoSequence.toTime (te::BeatPosition::fromBeats (16.0 * k)) });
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
            sampler->setSoundOpenEnded (0, true);
        }
        else if (auto was = sampler->state.getChildWithName (te::IDs::SOUND); was[te::IDs::source].toString() != sampleFile.getFullPathName())
        {
            sampler->setSoundMedia (0, sampleFile.getFullPathName());
            sampler->setSoundName (0, sampleFile.getFileNameWithoutExtension());
            sampler->setSoundExcerpt (0, 0.0, 0.0);                      // (2026-12-26, app3-4: a slice's place in the file before; the new sample was cut there)
            if (! t.state.hasProperty ("maxOnlyStep")) sampler->setSoundOpenEnded (0, true);
        }
        t.state.setProperty (IDs::sample, sampleFile.getFullPathName(), &e.getUndoManager());        // (app3-15: Undo brings the name back too)
    }

    // (2026-12-26, app3-1) a Step Rack channel plays the whole sample, however short the step is (it was cut after 0.9 of a 16th). Channels of a
    // project made before keep the short sound until he chooses it, or gives the channel another sample. "maxOnlyStep": he chose the short one himself
    static te::SamplerPlugin* rackSampler (te::AudioTrack& t) { auto* s = t.pluginList.findFirstPluginOfType<te::SamplerPlugin>(); return s != nullptr && s->getNumSounds() > 0 ? s : nullptr; }
    static bool playsWhole (te::AudioTrack& t) { auto* s = rackSampler (t); return s != nullptr && s->isSoundOpenEnded (0); }
    static void setPlaysWhole (te::AudioTrack& t, bool whole)            // (inside the caller's undo step)
    {
        auto* s = rackSampler (t);
        if (s == nullptr) return;
        auto* um = &t.edit.getUndoManager();
        for (int i = 0; i < s->getNumSounds(); ++i) s->setSoundOpenEnded (i, whole);
        if (whole) t.state.removeProperty ("maxOnlyStep", um); else t.state.setProperty ("maxOnlyStep", true, um);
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
        // (2026-12-26, app3-15) the channel's name goes with the sample while it is the sample's name; one he wrote himself stays
        auto plain = [] (const String& s) { return s.toLowerCase().removeCharacters (" _-"); };
        const bool named = plain (t.getName()) == plain (current.getFileNameWithoutExtension());
        setRackSample (t, files[idx]);
        if (named) t.setName (files[idx].getFileNameWithoutExtension());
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
